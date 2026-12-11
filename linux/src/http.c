/*
 * Servidor HTTP de envmond con CivetWeb (ver http.h y interfaces.md §2bis).
 *
 * Reglas: los manejadores corren en hilos de CivetWeb; leen la vista del
 * puente, validan y calculan el hash fuera del mutex y piden al lazo que
 * aplique la configuracion. No tocan la UART ni escriben archivos.
 */
#define _GNU_SOURCE

#include "http.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "civetweb.h"
#include "logger.h"
#include "web.h"

/* Cabeceras de seguridad en todas las respuestas (archivos y API). */
#define CABECERAS_SEGURIDAD                                                 \
    "X-Content-Type-Options: nosniff\r\n"                                   \
    "X-Frame-Options: DENY\r\n"                                             \
    "Referrer-Policy: no-referrer\r\n"                                      \
    "Content-Security-Policy: default-src 'self'; frame-ancestors 'none'\r\n"

struct http {
    struct mg_context *ctx;
    puente_t *p;
    char dir_datos[256];
    void (*log)(void *ctx, const char *mensaje);
    void *log_ctx;
};

static void registrar(const http_t *h, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void registrar(const http_t *h, const char *fmt, ...) {
    if (h->log == NULL) return;
    char m[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof(m), fmt, ap);
    va_end(ap);
    h->log(h->log_ctx, m);
}

/* ---------- respuestas ---------- */

static int responder(struct mg_connection *c, int codigo, const web_buf_t *cuerpo,
                     const char *extra) {
    const char *texto = cuerpo->error ? "{\"error\":\"interno\"}" : (cuerpo->p ? cuerpo->p : "");
    if (cuerpo->error) codigo = 500;
    const size_t n = strlen(texto);
    mg_printf(c,
              "HTTP/1.1 %d %s\r\n"
              "Content-Type: application/json; charset=utf-8\r\n"
              "Cache-Control: no-store\r\n" CABECERAS_SEGURIDAD
              "%s"
              "Content-Length: %zu\r\n"
              "Connection: close\r\n\r\n",
              codigo, mg_get_response_code_text(c, codigo), extra != NULL ? extra : "", n);
    mg_write(c, texto, n);
    return codigo;
}

static int responder_error(struct mg_connection *c, int codigo, const char *error, const char *extra) {
    web_buf_t b;
    web_buf_init(&b);
    web_json_error(&b, error);
    const int r = responder(c, codigo, &b, extra);
    web_buf_liberar(&b);
    return r;
}

static int responder_ok(struct mg_connection *c) {
    web_buf_t b;
    web_buf_init(&b);
    web_buf_add(&b, "{\"ok\":true}");
    const int r = responder(c, 200, &b, NULL);
    web_buf_liberar(&b);
    return r;
}

/* ---------- lectura del cuerpo del POST ---------- */

/* Devuelve 0 y deja el formulario decodificado, o el codigo HTTP del error
 * ya respondido. */
static int leer_formulario(struct mg_connection *c, web_form_t *f) {
    const struct mg_request_info *ri = mg_get_request_info(c);
    /* Solo cuerpos con Content-Length. CivetWeb acepta "chunked" (e ignora
     * Content-Length si vienen las dos), asi que cualquier Transfer-Encoding,
     * incluso "identity", se rechaza antes de leer: un unico encuadre posible
     * y el limite de 4 KiB se comprueba antes de recibir el cuerpo. */
    if (mg_get_header(c, "Transfer-Encoding") != NULL)
        return responder_error(c, 400, "transfer_encoding", NULL);
    if (ri->content_length < 0) return responder_error(c, 411, "sin_longitud", NULL);
    if (!web_origen_valido(mg_get_header(c, "Origin"), mg_get_header(c, "Host")))
        return responder_error(c, 403, "origen", NULL);
    const char *tipo = mg_get_header(c, "Content-Type");
    if (tipo == NULL || strncmp(tipo, "application/x-www-form-urlencoded", 33) != 0)
        return responder_error(c, 415, "tipo", NULL);
    if (ri->content_length > (long long)WEB_CUERPO_MAX)
        return responder_error(c, 413, "demasiado_grande", NULL);
    static _Thread_local char cuerpo[WEB_CUERPO_MAX + 1u];
    size_t n = 0;
    for (;;) {
        int r = mg_read(c, cuerpo + n, sizeof(cuerpo) - n);
        if (r <= 0) break;
        n += (size_t)r;
        if (n > WEB_CUERPO_MAX) {
            explicit_bzero(cuerpo, sizeof(cuerpo));
            return responder_error(c, 413, "demasiado_grande", NULL);
        }
    }
    const int r = web_form_parse(f, cuerpo, n);
    explicit_bzero(cuerpo, sizeof(cuerpo));
    if (r != 0) return responder_error(c, 400, "mal_formado", NULL);
    return 0;
}

/* hora_navegador opcional: 0 si no viene, 1 si es valida, -1 si es invalida. */
static int leer_hora(const web_form_t *f, time_t *hora) {
    const char *s = web_form_get(f, "hora_navegador");
    if (s == NULL || s[0] == '\0') return 0;
    char *fin;
    long long v = strtoll(s, &fin, 10);
    if (*fin != '\0' || v <= 0) return -1;
    *hora = (time_t)v;
    return 1;
}

static int responder_pedido(http_t *h, struct mg_connection *c, int r, const char *que) {
    switch (r) {
    case 0:
        registrar(h, "http: %s aplicado", que);
        return responder_ok(c);
    case PUENTE_ERR_MODO:
    case -3:
        return responder_error(c, 409, "modo", NULL);
    case PUENTE_ERR_PLAZO:
        return responder_error(c, 503, "ocupado", NULL);
    case -1:
        return responder_error(c, 422, "validacion", NULL);
    default:
        return responder_error(c, 500, "guardado", NULL);
    }
}

static int validar_y_pedir(http_t *h, struct mg_connection *c, const config_form_t *cf,
                           const web_form_t *f, servicio_modo_t modo, const char *que) {
    time_t hora = 0;
    const int hh = leer_hora(f, &hora);
    if (hh < 0) return responder_error(c, 400, "mal_formado", NULL);
    config_motivo_t m[CONFIG_N_CAMPOS];
    static _Thread_local config_t nueva;
    const int e = config_desde_formulario(cf, &nueva, m);  /* hash fuera del mutex */
    int r;
    if (e < 0) {
        r = responder_error(c, 500, "interno", NULL);
    } else if (e > 0) {
        web_buf_t b;
        web_buf_init(&b);
        web_json_errores(&b, m);
        r = responder(c, 422, &b, NULL);
        web_buf_liberar(&b);
    } else {
        r = responder_pedido(h, c, puente_pedir_config(h->p, &nueva, modo, hh == 1, hora,
                                                       PUENTE_ESPERA_MS), que);
    }
    explicit_bzero(&nueva, sizeof(nueva));
    return r;
}

/* ---------- POST /api/bringup y /api/ajustes ---------- */

static int post_bringup(http_t *h, struct mg_connection *c) {
    if (puente_modo(h->p) != SERVICIO_BRINGUP) return responder_error(c, 409, "modo", NULL);
    static _Thread_local web_form_t f;
    int r = leer_formulario(c, &f);
    if (r != 0) { web_form_borrar(&f); return r; }
    static const char *const campos[] = { "nombre", "password", "ntp", "intervalo_registro_s",
                                          "temp_min", "temp_max", "hr_min", "hr_max",
                                          "retencion_dias", "hora_navegador" };
    if (!web_form_solo(&f, campos, sizeof(campos) / sizeof(campos[0]))) {
        web_form_borrar(&f);
        return responder_error(c, 400, "mal_formado", NULL);
    }
    const config_form_t cf = {
        web_form_get(&f, "nombre"), web_form_get(&f, "password"), web_form_get(&f, "ntp"),
        web_form_get(&f, "intervalo_registro_s"), web_form_get(&f, "temp_min"),
        web_form_get(&f, "temp_max"), web_form_get(&f, "hr_min"), web_form_get(&f, "hr_max"),
        web_form_get(&f, "retencion_dias"),
    };
    r = validar_y_pedir(h, c, &cf, &f, SERVICIO_BRINGUP, "bring-up");
    web_form_borrar(&f);
    return r;
}

static int post_ajustes(http_t *h, struct mg_connection *c) {
    static _Thread_local puente_vista_t v;
    puente_leer_vista(h->p, &v);
    if (v.modo != SERVICIO_NORMAL || !v.hay_config) {
        explicit_bzero(&v, sizeof(v));
        return responder_error(c, 409, "modo", NULL);
    }
    const int64_t ahora = puente_ahora_ms();
    const int64_t restante = puente_limite_restante_ms(h->p, ahora);
    if (restante > 0) {
        explicit_bzero(&v, sizeof(v));
        const long s = (long)((restante + 999) / 1000);
        char extra[48], cuerpo[96];
        snprintf(extra, sizeof(extra), "Retry-After: %ld\r\n", s);
        snprintf(cuerpo, sizeof(cuerpo), "{\"error\":\"bloqueado\",\"reintentar_en_s\":%ld}", s);
        web_buf_t b;
        web_buf_init(&b);
        web_buf_add(&b, cuerpo);
        const int r = responder(c, 429, &b, extra);
        web_buf_liberar(&b);
        return r;
    }
    static _Thread_local web_form_t f;
    int r = leer_formulario(c, &f);
    if (r != 0) { web_form_borrar(&f); explicit_bzero(&v, sizeof(v)); return r; }
    static const char *const campos[] = { "password", "nombre", "temp_min", "temp_max",
                                          "hr_min", "hr_max", "hora_navegador" };
    if (!web_form_solo(&f, campos, sizeof(campos) / sizeof(campos[0]))) {
        web_form_borrar(&f);
        explicit_bzero(&v, sizeof(v));
        return responder_error(c, 400, "mal_formado", NULL);
    }
    const char *pw = web_form_get(&f, "password");
    const bool acierto = pw != NULL && pw[0] != '\0' && config_verificar_password(pw, v.cfg.admin_hash);
    puente_limite_resultado(h->p, acierto, ahora);
    if (!acierto) {
        registrar(h, "http: contrasena incorrecta en ajustes desde %s",
                  mg_get_request_info(c)->remote_addr);
        web_form_borrar(&f);
        explicit_bzero(&v, sizeof(v));
        return responder_error(c, 401, "password", NULL);
    }
    /* RF-32: solo nombre y umbrales; lo demas se conserva. */
    char intervalo[16], retencion[16];
    snprintf(intervalo, sizeof(intervalo), "%u", (unsigned)v.cfg.intervalo_registro_s);
    snprintf(retencion, sizeof(retencion), "%u", (unsigned)v.cfg.retencion_dias);
    const config_form_t cf = {
        web_form_get(&f, "nombre"), pw, v.cfg.ntp, intervalo, web_form_get(&f, "temp_min"),
        web_form_get(&f, "temp_max"), web_form_get(&f, "hr_min"), web_form_get(&f, "hr_max"),
        retencion,
    };
    r = validar_y_pedir(h, c, &cf, &f, SERVICIO_NORMAL, "ajustes");
    web_form_borrar(&f);
    explicit_bzero(&v, sizeof(v));
    return r;
}

/* ---------- GET ---------- */

static int get_estado(http_t *h, struct mg_connection *c) {
    static _Thread_local puente_vista_t v;
    puente_leer_vista(h->p, &v);
    web_buf_t b;
    web_buf_init(&b);
    web_json_estado(&b, &v.inst);
    explicit_bzero(&v.cfg, sizeof(v.cfg));
    const int r = responder(c, 200, &b, NULL);
    web_buf_liberar(&b);
    return r;
}

static int get_config(http_t *h, struct mg_connection *c) {
    static _Thread_local puente_vista_t v;
    puente_leer_vista(h->p, &v);
    web_buf_t b;
    web_buf_init(&b);
    web_json_config(&b, v.modo, v.hay_config && v.modo == SERVICIO_NORMAL ? &v.cfg : NULL);
    explicit_bzero(&v.cfg, sizeof(v.cfg));
    const int r = responder(c, 200, &b, NULL);
    web_buf_liberar(&b);
    return r;
}

static int get_historial(http_t *h, struct mg_connection *c) {
    unsigned horas = WEB_HISTORIAL_HORAS_DEF;
    const char *q = mg_get_request_info(c)->query_string;
    if (q != NULL) {
        char val[16];
        const int n = mg_get_var(q, strlen(q), "horas", val, sizeof(val));
        if (n >= 0) {
            char *fin;
            long v = strtol(val, &fin, 10);
            if (n == 0 || *fin != '\0' || v < 1 || v > (long)WEB_HISTORIAL_HORAS_MAX)
                return responder_error(c, 400, "mal_formado", NULL);
            horas = (unsigned)v;
        } else if (n != -1) {
            return responder_error(c, 400, "mal_formado", NULL);
        }
    }
    static _Thread_local puente_vista_t v;
    puente_leer_vista(h->p, &v);
    const bool normal = v.modo == SERVICIO_NORMAL && v.hay_config;
    web_buf_t b;
    web_buf_init(&b);
    web_json_historial(&b, normal ? h->dir_datos : NULL, v.inst.ts, horas,
                       normal ? v.cfg.intervalo_registro_s : 60u);
    explicit_bzero(&v.cfg, sizeof(v.cfg));
    const int r = responder(c, 200, &b, NULL);
    web_buf_liberar(&b);
    return r;
}

static int get_diagnostico(http_t *h, struct mg_connection *c) {
    static _Thread_local web_diag_t d;
    puente_diagnostico(h->p, puente_ahora_ms(), 1000, &d);
    web_buf_t b;
    web_buf_init(&b);
    web_json_diagnostico(&b, &d);
    const int r = responder(c, 200, &b, NULL);
    web_buf_liberar(&b);
    return r;
}

/* ---------- despacho ---------- */

static int api(struct mg_connection *c, void *cbdata) {
    http_t *h = cbdata;
    const struct mg_request_info *ri = mg_get_request_info(c);
    const char *u = ri->local_uri;
    const bool get = strcmp(ri->request_method, "GET") == 0;
    const bool post = strcmp(ri->request_method, "POST") == 0;
    static const struct { const char *uri; bool es_post; int (*f)(http_t *, struct mg_connection *); } R[] = {
        { "/api/estado", false, get_estado },
        { "/api/historial", false, get_historial },
        { "/api/diagnostico", false, get_diagnostico },
        { "/api/config", false, get_config },
        { "/api/bringup", true, post_bringup },
        { "/api/ajustes", true, post_ajustes },
    };
    for (size_t i = 0; i < sizeof(R) / sizeof(R[0]); i++) {
        if (strcmp(u, R[i].uri) != 0) continue;
        if (R[i].es_post ? !post : !get)
            return responder_error(c, 405, "metodo", R[i].es_post ? "Allow: POST\r\n" : "Allow: GET\r\n");
        return R[i].f(h, c);
    }
    return responder_error(c, 404, "no_encontrado", NULL);
}

/* RF-41: en bring-up (o durante un reset) todo lo que no sea el formulario,
 * sus recursos o la API redirige a /bringup.html; en normal, /bringup.html
 * redirige a /. */
static int antes_de_cada_peticion(struct mg_connection *c) {
    http_t *h = mg_get_user_data(mg_get_context(c));
    const char *u = mg_get_request_info(c)->local_uri;
    if (u == NULL || strncmp(u, "/api/", 5) == 0 || strcmp(u, "/api") == 0) return 0;
    const servicio_modo_t m = puente_modo(h->p);
    if (m != SERVICIO_NORMAL) {
        static const char *const permitidas[] = { "/bringup.html", "/estilo.css", "/comun.js",
                                                  "/bringup.js" };
        for (size_t i = 0; i < sizeof(permitidas) / sizeof(permitidas[0]); i++)
            if (strcmp(u, permitidas[i]) == 0) return 0;
        mg_send_http_redirect(c, "/bringup.html", 302);
        return 302;
    }
    if (strcmp(u, "/bringup.html") == 0) {
        mg_send_http_redirect(c, "/", 302);
        return 302;
    }
    return 0;
}

static int log_civetweb(const struct mg_connection *c, const char *mensaje) {
    const http_t *h = mg_get_user_data(mg_get_context(c));
    if (h != NULL) registrar(h, "http: %s", mensaje);
    return 1;  /* ya se registro: CivetWeb no lo imprime */
}

http_t *http_iniciar(puente_t *p, const char *puerto, const char *dir_www, const char *dir_datos,
                     void (*log)(void *ctx, const char *mensaje), void *ctx) {
    http_t *h = calloc(1, sizeof(*h));
    if (h == NULL) return NULL;
    h->p = p;
    h->log = log;
    h->log_ctx = ctx;
    snprintf(h->dir_datos, sizeof(h->dir_datos), "%s", dir_datos);
    mg_init_library(0);
    const char *opciones[] = {
        "listening_ports", puerto,
        "document_root", dir_www,
        "num_threads", HTTP_HILOS,
        "enable_directory_listing", "no",
        "enable_keep_alive", "no",
        "request_timeout_ms", "10000",
        "max_request_size", "8192",
        "connection_queue", "8",
        "listen_backlog", "16",
        "additional_header", CABECERAS_SEGURIDAD,
        "static_file_cache_control", "no-cache",
        /* CORS desactivado: los valores por defecto de CivetWeb son "*". */
        "access_control_allow_origin", "",
        "access_control_allow_methods", "",
        "access_control_allow_headers", "",
        "ssi_pattern", "",
        NULL,
    };
    struct mg_callbacks cb;
    memset(&cb, 0, sizeof(cb));
    cb.begin_request = antes_de_cada_peticion;
    cb.log_message = log_civetweb;
    h->ctx = mg_start(&cb, h, opciones);
    if (h->ctx == NULL) {
        registrar(h, "http: no se pudo escuchar en el puerto %s", puerto);
        mg_exit_library();
        free(h);
        return NULL;
    }
    mg_set_request_handler(h->ctx, "/api", api, h);
    registrar(h, "http: escuchando en el puerto %s, archivos en %s, %s hilos", puerto, dir_www,
              HTTP_HILOS);
    return h;
}

void http_detener(http_t *h) {
    if (h == NULL) return;
    mg_stop(h->ctx);  /* espera a que terminen los hilos */
    mg_exit_library();
    free(h);
}

/*
 * Funciones puras de la API HTTP de envmond (ver web.h).
 */
#define _GNU_SOURCE

#include "web.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


/* ---------- bufer ---------- */

void web_buf_init(web_buf_t *b) { memset(b, 0, sizeof(*b)); }

void web_buf_liberar(web_buf_t *b) {
    free(b->p);
    memset(b, 0, sizeof(*b));
}

static bool reservar(web_buf_t *b, size_t extra) {
    if (b->error) return false;
    if (b->len + extra + 1u <= b->cap) return true;
    size_t cap = b->cap == 0u ? 256u : b->cap;
    while (cap < b->len + extra + 1u) cap *= 2u;
    char *p = realloc(b->p, cap);
    if (p == NULL) { b->error = true; return false; }
    b->p = p;
    b->cap = cap;
    return true;
}

static void add_n(web_buf_t *b, const char *s, size_t n) {
    if (!reservar(b, n)) return;
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = '\0';
}

void web_buf_add(web_buf_t *b, const char *s) { add_n(b, s, strlen(s)); }

void web_buf_printf(web_buf_t *b, const char *fmt, ...) {
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) { b->error = true; return; }
    if ((size_t)n < sizeof(tmp)) { add_n(b, tmp, (size_t)n); return; }
    if (!reservar(b, (size_t)n)) return;
    va_start(ap, fmt);
    vsnprintf(b->p + b->len, (size_t)n + 1u, fmt, ap);
    va_end(ap);
    b->len += (size_t)n;
}

void web_json_texto(web_buf_t *b, const char *s) {
    add_n(b, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        char e[8];
        switch (*p) {
        case '"': add_n(b, "\\\"", 2); break;
        case '\\': add_n(b, "\\\\", 2); break;
        case '<': case '>': case '&':
            snprintf(e, sizeof(e), "\\u%04x", (unsigned)*p);
            add_n(b, e, 6);
            break;
        default:
            if (*p < 0x20u || *p == 0x7Fu) {
                snprintf(e, sizeof(e), "\\u%04x", (unsigned)*p);
                add_n(b, e, 6);
            } else {
                add_n(b, (const char *)p, 1);
            }
        }
    }
    add_n(b, "\"", 1);
}

void web_json_centi(web_buf_t *b, int32_t v) {
    const int64_t a = v < 0 ? -(int64_t)v : (int64_t)v;
    web_buf_printf(b, "%s%lld.%02lld", v < 0 ? "-" : "", (long long)(a / 100), (long long)(a % 100));
}

/* ---------- formulario ---------- */

static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Decodifica s[0..n) en dst (cabe: la salida nunca es mas larga). */
static int decodificar(const char *s, size_t n, char *dst) {
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            if (i + 2u >= n) return -1;  /* faltan los dos digitos */
            const int h = hex(s[i + 1u]), l = hex(s[i + 2u]);
            if (h < 0 || l < 0) return -1;
            c = (char)(h * 16 + l);
            i += 2u;
        }
        if (c == '\0') return -1;
        dst[j++] = c;
    }
    dst[j] = '\0';
    return (int)j;
}

int web_form_parse(web_form_t *f, const char *cuerpo, size_t n) {
    memset(f, 0, sizeof(*f));
    if (n > WEB_CUERPO_MAX) return -1;
    if (memchr(cuerpo, '\0', n) != NULL) return -1;
    size_t salida = 0;
    size_t i = 0;
    while (i < n) {
        const char *seg = cuerpo + i;
        const char *amp = memchr(seg, '&', n - i);
        const size_t largo = amp != NULL ? (size_t)(amp - seg) : n - i;
        i += largo + 1u;
        if (largo == 0u) continue;  /* "a=1&&b=2" */
        if (f->n >= WEB_FORM_CAMPOS) return -1;
        const char *igual = memchr(seg, '=', largo);
        const size_t lk = igual != NULL ? (size_t)(igual - seg) : largo;
        if (lk == 0u) return -1;
        char *k = f->datos + salida;
        int r = decodificar(seg, lk, k);
        if (r < 0) return -1;
        salida += (size_t)r + 1u;
        const char *v = "";
        if (igual != NULL) {
            char *dv = f->datos + salida;
            r = decodificar(igual + 1, largo - lk - 1u, dv);
            if (r < 0) return -1;
            salida += (size_t)r + 1u;
            v = dv;
        }
        if (web_form_get(f, k) != NULL) return -1;  /* clave repetida */
        f->clave[f->n] = k;
        f->valor[f->n] = v;
        f->n++;
    }
    return 0;
}

const char *web_form_get(const web_form_t *f, const char *clave) {
    for (size_t i = 0; i < f->n; i++)
        if (strcmp(f->clave[i], clave) == 0) return f->valor[i];
    return NULL;
}

bool web_form_solo(const web_form_t *f, const char *const *permitidas, size_t n) {
    for (size_t i = 0; i < f->n; i++) {
        bool ok = false;
        for (size_t j = 0; j < n && !ok; j++) ok = strcmp(f->clave[i], permitidas[j]) == 0;
        if (!ok) return false;
    }
    return true;
}

void web_form_borrar(web_form_t *f) { explicit_bzero(f, sizeof(*f)); }

/* ---------- seguridad ---------- */

bool web_origen_valido(const char *origen, const char *host) {
    if (origen == NULL) return true;
    if (host == NULL || strncmp(origen, "http://", 7) != 0) return false;
    return strcmp(origen + 7, host) == 0;
}

int64_t web_limite_restante_ms(const web_limite_t *l, int64_t ahora_ms) {
    return l->bloqueado_hasta_ms > ahora_ms ? l->bloqueado_hasta_ms - ahora_ms : 0;
}

void web_limite_fallo(web_limite_t *l, int64_t ahora_ms) {
    if (web_limite_restante_ms(l, ahora_ms) > 0) return;
    if (++l->fallos >= WEB_MAX_FALLOS) {
        l->fallos = 0;
        l->bloqueado_hasta_ms = ahora_ms + WEB_BLOQUEO_MS;
    }
}

void web_limite_exito(web_limite_t *l) { l->fallos = 0; }

/* ---------- nombres ---------- */

const char *web_nombre_campo(config_campo_t c) {
    static const char *const N[CONFIG_N_CAMPOS] = {
        "nombre", "password", "ntp", "intervalo_registro_s", "temp_min",
        "temp_max", "hr_min", "hr_max", "retencion_dias"
    };
    return (size_t)c < CONFIG_N_CAMPOS ? N[c] : "?";
}

const char *web_nombre_motivo(config_motivo_t m) {
    switch (m) {
    case CONFIG_MOTIVO_OK: return "ok";
    case CONFIG_MOTIVO_VACIO: return "vacio";
    case CONFIG_MOTIVO_FORMATO: return "formato";
    case CONFIG_MOTIVO_RANGO: return "rango";
    case CONFIG_MOTIVO_ORDEN: return "orden";
    case CONFIG_MOTIVO_ESTRECHO: return "estrecho";
    case CONFIG_MOTIVO_LONGITUD: return "longitud";
    case CONFIG_MOTIVO_CARACTER: return "caracter";
    }
    return "?";
}

const char *web_nombre_modo(servicio_modo_t m) {
    switch (m) {
    case SERVICIO_BRINGUP: return "bringup";
    case SERVICIO_NORMAL: return "normal";
    case SERVICIO_RESET: return "reset";
    }
    return "?";
}

/* ---------- JSON ---------- */

static void json_sta(web_buf_t *b, bool hay, const parser_sta_t *s) {
    if (!hay) { web_buf_add(b, "null"); return; }
    web_buf_printf(b, "{\"uptime_s\":%u,\"err_i2c\":%u,\"causa_reset\":%u,\"fw\":",
                   (unsigned)s->uptime_s, (unsigned)s->err_i2c, (unsigned)s->causa_reset);
    web_json_texto(b, s->fw);
    web_buf_printf(b, ",\"lazo_max_us\":%u,\"pila_libre_b\":%u}", (unsigned)s->lazo_max_us,
                   (unsigned)s->pila_libre_b);
}

static void json_seg(web_buf_t *b, int64_t seg) {
    if (seg < 0) web_buf_add(b, "null");
    else web_buf_printf(b, "%lld", (long long)seg);
}

void web_json_estado(web_buf_t *b, const servicio_instantanea_t *e) {
    web_buf_printf(b, "{\"ts\":%lld,\"estado_sistema\":%u,\"nombre\":", (long long)e->ts,
                   (unsigned)e->estado_sistema);
    if (e->hay_config) web_json_texto(b, e->nombre);
    else web_buf_add(b, "null");
    web_buf_add(b, ",\"medicion\":");
    if (!e->hay_env) {
        web_buf_add(b, "{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":null,\"seq\":null}");
    } else {
        web_buf_printf(b, "{\"valida\":%s,\"temp_c\":", e->valida ? "true" : "false");
        if (e->valida) web_json_centi(b, e->medicion.temp_centi);
        else web_buf_add(b, "null");
        web_buf_add(b, ",\"hr\":");
        if (e->valida) web_json_centi(b, (int32_t)e->medicion.hr_centi);
        else web_buf_add(b, "null");
        web_buf_printf(b, ",\"estado_sensor\":%u,\"seq\":%u}", (unsigned)e->medicion.estado,
                       (unsigned)e->medicion.seq);
    }
    web_buf_printf(b, ",\"uart\":{\"tramas_ok\":%u,\"err_checksum\":%u,\"err_trama\":%u,"
                      "\"desconocidas\":%u,\"perdidas\":%u,\"seg_desde_ultima\":",
                   (unsigned)e->uart.tramas_ok, (unsigned)e->uart.err_checksum,
                   (unsigned)e->uart.err_trama, (unsigned)e->uart.desconocidas,
                   (unsigned)e->uart.perdidas);
    json_seg(b, e->seg_desde_ultima);
    web_buf_add(b, "},\"stm32\":");
    json_sta(b, e->hay_sta, &e->stm32);
    /* Fase 6: nodos Thread y ventilador (por la FIFO del puente IoT). */
    web_buf_add(b, ",\"nodos\":[");
    for (size_t i = 0; i < e->n_nodos && i < SERVICIO_NODOS_MAX; i++) {
        const parser_nod_t *d = &e->nodos[i].nod;
        web_buf_printf(b, "%s{\"nodo\":%u,\"estado\":%u,\"temp_c\":", i == 0u ? "" : ",",
                       (unsigned)d->nodo, (unsigned)d->estado);
        if (d->hay_temp) web_json_centi(b, d->temp_centi);
        else web_buf_add(b, "null");
        web_buf_add(b, ",\"hr\":");
        if (d->hay_hr) web_json_centi(b, (int32_t)d->hr_centi);
        else web_buf_add(b, "null");
        web_buf_printf(b, ",\"seq\":%u,\"seg_desde_ultima\":", (unsigned)d->seq);
        json_seg(b, e->nodos[i].seg_desde_ultima);
        web_buf_add(b, "}");
    }
    web_buf_add(b, "],\"ventilador\":");
    if (!e->hay_ventilador) {
        web_buf_add(b, "null");
    } else {
        web_buf_printf(b, "{\"nodo\":%u,\"encendido\":%s,\"err\":%s,\"seg_desde_ultima\":",
                       (unsigned)e->ventilador.nodo, e->ventilador.encendido ? "true" : "false",
                       e->ventilador.err ? "true" : "false");
        json_seg(b, e->seg_ventilador);
        web_buf_add(b, "}");
    }
    web_buf_add(b, "}");
}

static void json_valores_config(web_buf_t *b, const config_t *c) {
    web_buf_add(b, "{\"nombre\":");
    web_json_texto(b, c->nombre);
    web_buf_add(b, ",\"ntp\":");
    web_json_texto(b, c->ntp);
    web_buf_printf(b, ",\"intervalo_registro_s\":%u,\"temp_min\":", (unsigned)c->intervalo_registro_s);
    web_json_centi(b, c->temp_min_centi);
    web_buf_add(b, ",\"temp_max\":");
    web_json_centi(b, c->temp_max_centi);
    web_buf_add(b, ",\"hr_min\":");
    web_json_centi(b, c->hr_min_centi);
    web_buf_add(b, ",\"hr_max\":");
    web_json_centi(b, c->hr_max_centi);
    web_buf_printf(b, ",\"retencion_dias\":%u}", (unsigned)c->retencion_dias);
}

void web_json_config(web_buf_t *b, servicio_modo_t modo, const config_t *config) {
    web_buf_add(b, "{\"modo\":");
    web_json_texto(b, web_nombre_modo(modo));
    web_buf_add(b, ",\"config\":");
    if (config != NULL) json_valores_config(b, config);  /* sin admin_hash */
    else web_buf_add(b, "null");
    config_t s;
    config_sugerida(&s);
    web_buf_add(b, ",\"sugerida\":");
    json_valores_config(b, &s);
    web_buf_add(b, "}");
}

void web_json_errores(web_buf_t *b, const config_motivo_t m[CONFIG_N_CAMPOS]) {
    web_buf_add(b, "{\"error\":\"validacion\",\"errores\":{");
    bool primero = true;
    for (size_t i = 0; i < CONFIG_N_CAMPOS; i++) {
        if (m[i] == CONFIG_MOTIVO_OK) continue;
        if (!primero) web_buf_add(b, ",");
        primero = false;
        web_json_texto(b, web_nombre_campo((config_campo_t)i));
        web_buf_add(b, ":");
        web_json_texto(b, web_nombre_motivo(m[i]));
    }
    web_buf_add(b, "}}");
}

void web_json_error(web_buf_t *b, const char *codigo) {
    web_buf_add(b, "{\"error\":");
    web_json_texto(b, codigo);
    web_buf_add(b, "}");
}

/* ---------- historial ---------- */

/* Fecha civil a partir de dias desde 1970-01-01 (H. Hinnant). */
static void civil(int64_t z, int *y, int *m, int *d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

static int64_t dias(int y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static bool dia_local(time_t t, int64_t *dia) {
    struct tm tm;
    if (localtime_r(&t, &tm) == NULL) return false;
    *dia = dias(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return true;
}

static bool parse_i64(const char *s, int64_t *out) {
    if (*s == '\0') return false;
    char *fin;
    long long v = strtoll(s, &fin, 10);
    if (*fin != '\0') return false;
    *out = v;
    return true;
}

/* Una fila del CSV de logger.h; devuelve false si esta mal formada. */
static bool fila_json(web_buf_t *b, char *linea, int64_t desde, int64_t hasta, bool *primera) {
    char *campo[9];
    size_t n = 0;
    for (char *p = linea, *tok; n < 9 && (tok = strsep(&p, ",")) != NULL;) campo[n++] = tok;
    if (n != 9) return false;
    int64_t inicio, hora_ok, validas;
    if (!parse_i64(campo[0], &inicio) || !parse_i64(campo[1], &hora_ok) ||
        !parse_i64(campo[2], &validas) || validas < 0)
        return false;
    if (hora_ok != 1 || inicio < desde || inicio > hasta) return true;  /* fuera de ventana */
    int32_t v[6] = { 0 };
    if (validas > 0)
        for (size_t i = 0; i < 6; i++)
            if (!config_parse_centi(campo[3 + i], &v[i])) return false;
    if (!*primera) web_buf_add(b, ",");
    *primera = false;
    web_buf_printf(b, "{\"inicio\":%lld,\"hora_ok\":true,\"n_validas\":%lld,\"temp_c\":",
                   (long long)inicio, (long long)validas);
    if (validas == 0) {
        web_buf_add(b, "null,\"hr\":null}");
        return true;
    }
    web_buf_add(b, "{\"prom\":"); web_json_centi(b, v[0]);
    web_buf_add(b, ",\"min\":");  web_json_centi(b, v[1]);
    web_buf_add(b, ",\"max\":");  web_json_centi(b, v[2]);
    web_buf_add(b, "},\"hr\":{\"prom\":"); web_json_centi(b, v[3]);
    web_buf_add(b, ",\"min\":");  web_json_centi(b, v[4]);
    web_buf_add(b, ",\"max\":");  web_json_centi(b, v[5]);
    web_buf_add(b, "}}");
    return true;
}

void web_json_historial(web_buf_t *b, const char *dir, time_t ahora, unsigned horas,
                        uint32_t intervalo_s) {
    web_buf_printf(b, "{\"intervalo_s\":%u,\"filas\":[", (unsigned)intervalo_s);
    const int64_t desde = (int64_t)ahora - (int64_t)horas * 3600;
    int64_t d0, d1;
    bool primera = true;
    if (dir != NULL && dia_local((time_t)desde, &d0) && dia_local(ahora, &d1)) {
        for (int64_t d = d0; d <= d1; d++) {
            int y, m, dd;
            civil(d, &y, &m, &dd);
            char ruta[512];
            snprintf(ruta, sizeof(ruta), "%s/%04d-%02d-%02d.csv", dir, y, m, dd);
            FILE *f = fopen(ruta, "re");
            if (f == NULL) continue;
            char linea[256];
            while (fgets(linea, sizeof(linea), f) != NULL) {
                size_t l = strlen(linea);
                if (l == 0u || linea[l - 1u] != '\n') continue;  /* fila cortada */
                linea[l - 1u] = '\0';
                if (linea[0] < '0' || linea[0] > '9') continue;   /* cabecera */
                (void)fila_json(b, linea, desde, (int64_t)ahora, &primera);
            }
            fclose(f);
        }
    }
    web_buf_add(b, "]}");
}

/* ---------- diagnostico ---------- */

void web_json_diagnostico(web_buf_t *b, const web_diag_t *d) {
    web_buf_printf(b, "{\"ts\":%lld,\"sistema\":", (long long)d->ts);
    if (d->hay_metricas) {
        const sys_metrics_t *m = &d->m;
        web_buf_printf(b, "{\"cpu_pct\":%.1f,\"mem_total_kb\":%llu,\"mem_disponible_kb\":%llu,"
                          "\"disco_total_kb\":%llu,\"disco_libre_kb\":%llu}",
                       m->cpu_usage_pct, (unsigned long long)m->mem_total_kb,
                       (unsigned long long)m->mem_available_kb,
                       (unsigned long long)m->disk_total_kb, (unsigned long long)m->disk_free_kb);
        web_buf_add(b, ",\"red\":{\"interfaces\":[");
        for (size_t i = 0; i < m->iface_count && i < METRICS_MAX_IFACES; i++) {
            if (i > 0) web_buf_add(b, ",");
            web_buf_add(b, "{\"nombre\":");
            web_json_texto(b, m->ifaces[i].name);
            web_buf_printf(b, ",\"rx_bytes\":%llu,\"tx_bytes\":%llu}",
                           (unsigned long long)m->ifaces[i].rx_bytes,
                           (unsigned long long)m->ifaces[i].tx_bytes);
        }
        web_buf_add(b, "],\"puertos\":[");
        for (size_t i = 0; i < m->port_count && i < METRICS_MAX_PORTS; i++) {
            if (i > 0) web_buf_add(b, ",");
            web_buf_add(b, "{\"proto\":");
            web_json_texto(b, m->ports[i].proto);
            web_buf_printf(b, ",\"puerto\":%u,\"proceso\":\"%s\"}", (unsigned)m->ports[i].port,
                           d->propio[i] ? "envmond" : "desconocido");
        }
        web_buf_add(b, "]}");
    } else {
        web_buf_add(b, "null,\"red\":null");
    }
    web_buf_printf(b, ",\"uart\":{\"bytes_rx\":%u,\"bytes_tx\":%u,\"tramas_rx_ok\":%u,\"tramas_tx\":%u,"
                      "\"err_checksum\":%u,\"err_trama\":%u,\"desconocidas\":%u,\"perdidas\":%u,"
                      "\"seg_desde_ultima\":",
                   (unsigned)d->bytes_rx, (unsigned)d->bytes_tx, (unsigned)d->uart.tramas_ok,
                   (unsigned)d->tramas_tx, (unsigned)d->uart.err_checksum,
                   (unsigned)d->uart.err_trama, (unsigned)d->uart.desconocidas,
                   (unsigned)d->uart.perdidas);
    json_seg(b, d->seg_desde_ultima);
    web_buf_add(b, "},\"stm32\":");
    json_sta(b, d->hay_sta, &d->sta);
    web_buf_add(b, ",\"envmond\":");
    if (d->hay_metricas)
        web_buf_printf(b, "{\"rss_kb\":%llu,\"cpu_pct\":%.1f,\"fds\":%d}",
                       (unsigned long long)d->m.proc_rss_kb, d->m.proc_cpu_pct, d->m.proc_open_fds);
    else
        web_buf_add(b, "null");
    web_buf_add(b, "}");
}

size_t web_inodos_propios(const char *fd_dir, uint32_t *inodos, size_t max) {
    DIR *d = opendir(fd_dir);
    if (d == NULL) return 0;
    size_t n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max) {
        if (e->d_name[0] == '.') continue;
        char destino[64];
        ssize_t r = readlinkat(dirfd(d), e->d_name, destino, sizeof(destino) - 1u);
        if (r <= 0) continue;
        destino[r] = '\0';
        unsigned inodo;
        char fin;
        if (sscanf(destino, "socket:[%u%c", &inodo, &fin) == 2 && fin == ']') inodos[n++] = inodo;
    }
    closedir(d);
    return n;
}

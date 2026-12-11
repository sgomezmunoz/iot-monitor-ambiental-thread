#ifndef ENVMOND_WEB_H
#define ENVMOND_WEB_H

/*
 * Funciones puras de la API HTTP de envmond (docs/interfaces.md §2bis):
 * JSON, formularios urlencoded, comprobacion de Origin, limite de intentos
 * de contrasena y lectura del historial CSV. No dependen de CivetWeb ni de
 * hilos, asi que se prueban con CMocka (linux/tests/test_web.c).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "config.h"
#include "metrics.h"
#include "parser.h"
#include "servicio.h"

#define WEB_CUERPO_MAX     4096u   /* 413 por encima */
#define WEB_FORM_CAMPOS    16u
#define WEB_MAX_FALLOS     5u      /* contrasenas incorrectas seguidas */
#define WEB_BLOQUEO_MS     30000   /* bloqueo tras WEB_MAX_FALLOS (429) */
#define WEB_HISTORIAL_HORAS_DEF 24u
#define WEB_HISTORIAL_HORAS_MAX 168u

/* ---------- bufer de texto que crece ---------- */

typedef struct {
    char *p;
    size_t len, cap;
    bool error;  /* sin memoria: el contenido ya no es fiable */
} web_buf_t;

void web_buf_init(web_buf_t *b);
void web_buf_liberar(web_buf_t *b);
void web_buf_add(web_buf_t *b, const char *s);
void web_buf_printf(web_buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* Cadena JSON entre comillas; escapa ", \, control y < > & (<...). */
void web_json_texto(web_buf_t *b, const char *s);
/* Centesimas como numero JSON: 2455 -> 24.55, -520 -> -5.20. */
void web_json_centi(web_buf_t *b, int32_t v);

/* ---------- formulario application/x-www-form-urlencoded ---------- */

typedef struct {
    char datos[WEB_CUERPO_MAX + 1u];
    const char *clave[WEB_FORM_CAMPOS];
    const char *valor[WEB_FORM_CAMPOS];
    size_t n;
} web_form_t;

/* Decodifica el cuerpo (no tiene que terminar en '\0'). Devuelve 0, o -1 si
 * es demasiado largo, tiene un %xx invalido, un byte nulo, demasiados campos
 * o una clave repetida. */
int web_form_parse(web_form_t *f, const char *cuerpo, size_t n);
const char *web_form_get(const web_form_t *f, const char *clave);
/* true si todas las claves estan en permitidas[0..n). */
bool web_form_solo(const web_form_t *f, const char *const *permitidas, size_t n);
/* Borra el contenido (contrasenas) con explicit_bzero. */
void web_form_borrar(web_form_t *f);

/* ---------- seguridad ---------- */

/* Sin cabecera Origin (curl, formulario antiguo) se acepta; con ella debe
 * ser exactamente "http://<Host>". */
bool web_origen_valido(const char *origen, const char *host);

typedef struct {
    unsigned fallos;
    int64_t bloqueado_hasta_ms;
} web_limite_t;

/* Ms que faltan de bloqueo (0 si no esta bloqueado). */
int64_t web_limite_restante_ms(const web_limite_t *l, int64_t ahora_ms);
void web_limite_fallo(web_limite_t *l, int64_t ahora_ms);
void web_limite_exito(web_limite_t *l);

/* ---------- respuestas JSON ---------- */

const char *web_nombre_campo(config_campo_t c);
const char *web_nombre_motivo(config_motivo_t m);
const char *web_nombre_modo(servicio_modo_t m);

void web_json_estado(web_buf_t *b, const servicio_instantanea_t *e);
/* config == NULL en bring-up. */
void web_json_config(web_buf_t *b, servicio_modo_t modo, const config_t *config);
void web_json_errores(web_buf_t *b, const config_motivo_t m[CONFIG_N_CAMPOS]);
void web_json_error(web_buf_t *b, const char *codigo);

/* Filas de <dir>/AAAA-MM-DD.csv con inicio en [ahora - horas*3600, ahora]
 * y hora_ok = 1, en el orden de los archivos. Ignora filas mal formadas. */
void web_json_historial(web_buf_t *b, const char *dir, time_t ahora, unsigned horas,
                        uint32_t intervalo_s);

typedef struct {
    time_t ts;
    bool hay_metricas;
    sys_metrics_t m;
    bool propio[METRICS_MAX_PORTS];   /* el socket es de envmond */
    parser_contadores_t uart;
    uint32_t bytes_rx, bytes_tx, tramas_tx;
    int64_t seg_desde_ultima;         /* -1: nunca */
    bool hay_sta;
    parser_sta_t sta;
} web_diag_t;

void web_json_diagnostico(web_buf_t *b, const web_diag_t *d);

/* Inodos de los sockets abiertos por este proceso, leyendo los enlaces
 * "socket:[N]" de fd_dir (/proc/self/fd). Devuelve cuantos encontro. */
size_t web_inodos_propios(const char *fd_dir, uint32_t *inodos, size_t max);

#endif

#ifndef ENVMOND_PUENTE_H
#define ENVMOND_PUENTE_H

/*
 * Puente entre el hilo del lazo (dueno unico del estado) y los hilos HTTP de
 * CivetWeb (docs/arquitectura.md §5, D4; decision de Mateo).
 *
 *  - El lazo publica una vista (instantanea, modo, configuracion, contadores
 *    UART) bajo un mutex corto; los manejadores HTTP la copian.
 *  - Un manejador que quiere aplicar una configuracion deja un pedido en un
 *    buzon de una posicion, despierta al lazo con un eventfd (que esta en su
 *    poll) y espera la respuesta con una variable de condicion y un plazo.
 *  - Igual para las metricas del diagnostico: metrics.c guarda estado
 *    estatico y solo lo llama el lazo.
 *  - El limite de intentos de contrasena tambien vive aqui, bajo el mutex.
 *
 * Ningun manejador HTTP toca la UART, los archivos ni el servicio.
 */

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "config.h"
#include "metrics.h"
#include "servicio.h"
#include "web.h"

#define PUENTE_ESPERA_MS 2000          /* plazo de un pedido (503 si vence) */
#define PUENTE_METRICAS_VIGENCIA_MS 2000

/* Resultados de puente_pedir_config ademas de los de servicio_aplicar_config. */
#define PUENTE_ERR_MODO   (-9)         /* el equipo no esta en el modo pedido */
#define PUENTE_ERR_PLAZO  (-10)        /* el lazo no respondio a tiempo */

typedef struct {
    servicio_instantanea_t inst;
    servicio_modo_t modo;
    bool hay_config;
    config_t cfg;                      /* incluye admin_hash: no se serializa */
    uint32_t bytes_rx, bytes_tx, tramas_tx;
} puente_vista_t;

typedef struct {
    config_t cfg;
    servicio_modo_t modo_requerido;
    bool hay_hora;
    time_t hora;
    uint64_t turno;
} puente_pedido_t;

typedef struct {
    pthread_mutex_t m;
    pthread_cond_t c;
    int efd;

    puente_vista_t vista;

    bool hay_metricas;
    sys_metrics_t metricas;
    bool propio[METRICS_MAX_PORTS];
    int64_t ts_metricas_ms;
    bool metricas_pedidas;

    bool hay_pedido;
    puente_pedido_t pedido;
    uint64_t turno;
    uint64_t turno_respondido;
    int respuesta;

    web_limite_t limite;
} puente_t;

int puente_init(puente_t *p);
void puente_destruir(puente_t *p);
int puente_fd(const puente_t *p);      /* para el poll del lazo */

/* ---- hilo del lazo ---- */
void puente_publicar(puente_t *p, const puente_vista_t *v);
/* Tras POLLIN en puente_fd. Devuelve true y llena *out si hay un pedido;
 * *metricas queda en true si un manejador espera metricas nuevas. */
bool puente_atender(puente_t *p, puente_pedido_t *out, bool *metricas);
void puente_responder(puente_t *p, uint64_t turno, int resultado);
void puente_poner_metricas(puente_t *p, const sys_metrics_t *m, const bool propio[METRICS_MAX_PORTS],
                           int64_t ahora_ms);

/* ---- hilos HTTP ---- */
void puente_leer_vista(puente_t *p, puente_vista_t *out);
servicio_modo_t puente_modo(puente_t *p);
/* Devuelve 0 o un codigo de servicio_aplicar_config, PUENTE_ERR_MODO o
 * PUENTE_ERR_PLAZO. */
int puente_pedir_config(puente_t *p, const config_t *c, servicio_modo_t modo_requerido,
                        bool hay_hora, time_t hora, int plazo_ms);
/* Llena el diagnostico con la vista y las metricas (pide unas nuevas si las
 * que hay tienen mas de PUENTE_METRICAS_VIGENCIA_MS y espera hasta plazo_ms). */
void puente_diagnostico(puente_t *p, int64_t ahora_ms, int plazo_ms, web_diag_t *out);

int64_t puente_limite_restante_ms(puente_t *p, int64_t ahora_ms);
void puente_limite_resultado(puente_t *p, bool acierto, int64_t ahora_ms);

/* Reloj monotonico en ms (el mismo que usa el lazo). */
int64_t puente_ahora_ms(void);

#endif

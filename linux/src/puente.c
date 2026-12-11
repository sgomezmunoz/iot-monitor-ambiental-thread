/*
 * Puente entre el lazo y los hilos HTTP (ver puente.h).
 */
#define _GNU_SOURCE

#include "puente.h"

#include <errno.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

int64_t puente_ahora_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int puente_init(puente_t *p) {
    memset(p, 0, sizeof(*p));
    p->efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (p->efd < 0) return -1;
    pthread_condattr_t a;
    if (pthread_mutex_init(&p->m, NULL) != 0 || pthread_condattr_init(&a) != 0 ||
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC) != 0 || pthread_cond_init(&p->c, &a) != 0) {
        close(p->efd);
        return -1;
    }
    pthread_condattr_destroy(&a);
    return 0;
}

void puente_destruir(puente_t *p) {
    pthread_cond_destroy(&p->c);
    pthread_mutex_destroy(&p->m);
    if (p->efd >= 0) close(p->efd);
    explicit_bzero(&p->vista.cfg, sizeof(p->vista.cfg));
    p->efd = -1;
}

int puente_fd(const puente_t *p) { return p->efd; }

static void despertar_lazo(puente_t *p) {
    const uint64_t uno = 1;
    ssize_t r;
    do { r = write(p->efd, &uno, sizeof(uno)); } while (r < 0 && errno == EINTR);
}

/* Espera en la variable de condicion hasta `limite_ms` (monotonico). */
static int esperar_hasta(puente_t *p, int64_t limite_ms) {
    struct timespec ts = { (time_t)(limite_ms / 1000), (long)(limite_ms % 1000) * 1000000L };
    return pthread_cond_timedwait(&p->c, &p->m, &ts);
}

/* ---------- lazo ---------- */

void puente_publicar(puente_t *p, const puente_vista_t *v) {
    pthread_mutex_lock(&p->m);
    p->vista = *v;
    pthread_mutex_unlock(&p->m);
}

bool puente_atender(puente_t *p, puente_pedido_t *out, bool *metricas) {
    uint64_t n;
    while (read(p->efd, &n, sizeof(n)) > 0) {}
    pthread_mutex_lock(&p->m);
    const bool hay = p->hay_pedido;
    if (hay) {
        *out = p->pedido;
        explicit_bzero(&p->pedido, sizeof(p->pedido));
        p->hay_pedido = false;
        pthread_cond_broadcast(&p->c);  /* el buzon quedo libre */
    }
    *metricas = p->metricas_pedidas;
    pthread_mutex_unlock(&p->m);
    return hay;
}

void puente_responder(puente_t *p, uint64_t turno, int resultado) {
    pthread_mutex_lock(&p->m);
    p->turno_respondido = turno;
    p->respuesta = resultado;
    pthread_cond_broadcast(&p->c);
    pthread_mutex_unlock(&p->m);
}

void puente_poner_metricas(puente_t *p, const sys_metrics_t *m, const bool propio[METRICS_MAX_PORTS],
                           int64_t ahora_ms) {
    pthread_mutex_lock(&p->m);
    p->metricas = *m;
    memcpy(p->propio, propio, sizeof(p->propio));
    p->hay_metricas = true;
    p->ts_metricas_ms = ahora_ms;
    p->metricas_pedidas = false;
    pthread_cond_broadcast(&p->c);
    pthread_mutex_unlock(&p->m);
}

/* ---------- hilos HTTP ---------- */

void puente_leer_vista(puente_t *p, puente_vista_t *out) {
    pthread_mutex_lock(&p->m);
    *out = p->vista;
    pthread_mutex_unlock(&p->m);
}

servicio_modo_t puente_modo(puente_t *p) {
    pthread_mutex_lock(&p->m);
    const servicio_modo_t m = p->vista.modo;
    pthread_mutex_unlock(&p->m);
    return m;
}

int puente_pedir_config(puente_t *p, const config_t *c, servicio_modo_t modo_requerido,
                        bool hay_hora, time_t hora, int plazo_ms) {
    const int64_t limite = puente_ahora_ms() + plazo_ms;
    pthread_mutex_lock(&p->m);
    while (p->hay_pedido) {  /* otro manejador ocupa el buzon */
        if (esperar_hasta(p, limite) == ETIMEDOUT) {
            pthread_mutex_unlock(&p->m);
            return PUENTE_ERR_PLAZO;
        }
    }
    const uint64_t turno = ++p->turno;
    p->pedido.cfg = *c;
    p->pedido.modo_requerido = modo_requerido;
    p->pedido.hay_hora = hay_hora;
    p->pedido.hora = hora;
    p->pedido.turno = turno;
    p->hay_pedido = true;
    despertar_lazo(p);
    int r = PUENTE_ERR_PLAZO;
    for (;;) {
        if (p->turno_respondido >= turno) {
            r = p->turno_respondido == turno ? p->respuesta : PUENTE_ERR_PLAZO;
            break;
        }
        if (esperar_hasta(p, limite) == ETIMEDOUT) {
            /* Si el lazo aun no lo tomo, se retira; si ya lo tomo, se aplica
             * igual y la respuesta se descarta. */
            if (p->hay_pedido && p->pedido.turno == turno) {
                explicit_bzero(&p->pedido, sizeof(p->pedido));
                p->hay_pedido = false;
                pthread_cond_broadcast(&p->c);
            }
            break;
        }
    }
    pthread_mutex_unlock(&p->m);
    return r;
}

void puente_diagnostico(puente_t *p, int64_t ahora_ms, int plazo_ms, web_diag_t *out) {
    memset(out, 0, sizeof(*out));
    const int64_t limite = ahora_ms + plazo_ms;
    pthread_mutex_lock(&p->m);
    if (!p->hay_metricas || ahora_ms - p->ts_metricas_ms > PUENTE_METRICAS_VIGENCIA_MS) {
        p->metricas_pedidas = true;
        despertar_lazo(p);
        while (p->metricas_pedidas && esperar_hasta(p, limite) != ETIMEDOUT) {}
    }
    const puente_vista_t *v = &p->vista;
    out->ts = v->inst.ts;
    out->hay_metricas = p->hay_metricas;
    out->m = p->metricas;
    memcpy(out->propio, p->propio, sizeof(out->propio));
    out->uart = v->inst.uart;
    out->bytes_rx = v->bytes_rx;
    out->bytes_tx = v->bytes_tx;
    out->tramas_tx = v->tramas_tx;
    out->seg_desde_ultima = v->inst.seg_desde_ultima;
    out->hay_sta = v->inst.hay_sta;
    out->sta = v->inst.stm32;
    pthread_mutex_unlock(&p->m);
}

int64_t puente_limite_restante_ms(puente_t *p, int64_t ahora_ms) {
    pthread_mutex_lock(&p->m);
    const int64_t r = web_limite_restante_ms(&p->limite, ahora_ms);
    pthread_mutex_unlock(&p->m);
    return r;
}

void puente_limite_resultado(puente_t *p, bool acierto, int64_t ahora_ms) {
    pthread_mutex_lock(&p->m);
    if (acierto) web_limite_exito(&p->limite);
    else web_limite_fallo(&p->limite, ahora_ms);
    pthread_mutex_unlock(&p->m);
}

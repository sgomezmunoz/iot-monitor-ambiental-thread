/*
 * Pruebas de desarrollo del puente lazo <-> hilos HTTP (puente.c): vista
 * copiada bajo mutex, buzon de configuracion con eventfd y plazo, metricas
 * a pedido, limite de intentos y pedidos concurrentes.
 */
#define _GNU_SOURCE

#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <poll.h>
#include <pthread.h>
#include <unistd.h>

#include <cmocka.h>
#include "puente.h"

/* Hilo que hace de lazo: atiende pedidos y metricas hasta que se le pide parar. */
typedef struct {
    puente_t *p;
    volatile bool parar;
    servicio_modo_t modo;      /* modo actual simulado */
    int resultado;             /* lo que devuelve "servicio_aplicar_config" */
    int pedidos, metricas;
    puente_pedido_t ultimo;
} lazo_t;

static void *lazo(void *arg) {
    lazo_t *l = arg;
    while (!l->parar) {
        struct pollfd pfd = { .fd = puente_fd(l->p), .events = POLLIN };
        if (poll(&pfd, 1, 20) <= 0) continue;
        puente_pedido_t ped;
        bool met = false;
        if (puente_atender(l->p, &ped, &met)) {
            l->pedidos++;
            l->ultimo = ped;
            usleep(5000);
            puente_responder(l->p, ped.turno,
                             ped.modo_requerido == l->modo ? l->resultado : PUENTE_ERR_MODO);
        }
        if (met) {
            sys_metrics_t m;
            memset(&m, 0, sizeof(m));
            m.cpu_usage_pct = 12.5;
            m.port_count = 1;
            m.ports[0].port = 80;
            bool propio[METRICS_MAX_PORTS] = { true };
            l->metricas++;
            puente_poner_metricas(l->p, &m, propio, puente_ahora_ms());
        }
    }
    return NULL;
}

static config_t una_config(int temp_max) {
    config_t c;
    config_sugerida(&c);
    c.temp_max_centi = temp_max;
    return c;
}

static void vista_se_copia(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    static puente_vista_t v, w;
    memset(&v, 0, sizeof(v));
    v.modo = SERVICIO_NORMAL;
    v.inst.estado_sistema = 2;
    v.bytes_rx = 99;
    puente_publicar(&p, &v);
    puente_leer_vista(&p, &w);
    assert_int_equal(w.modo, SERVICIO_NORMAL);
    assert_int_equal(w.inst.estado_sistema, 2);
    assert_int_equal(w.bytes_rx, 99);
    assert_int_equal(puente_modo(&p), SERVICIO_NORMAL);
    puente_destruir(&p);
}

static void pedido_llega_al_lazo_y_vuelve(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    lazo_t l = { .p = &p, .modo = SERVICIO_BRINGUP, .resultado = 0 };
    pthread_t h;
    assert_int_equal(pthread_create(&h, NULL, lazo, &l), 0);
    config_t c = una_config(2500);
    assert_int_equal(puente_pedir_config(&p, &c, SERVICIO_BRINGUP, true, 1795770000, 2000), 0);
    assert_int_equal(l.pedidos, 1);
    assert_int_equal(l.ultimo.cfg.temp_max_centi, 2500);
    assert_true(l.ultimo.hay_hora);
    assert_int_equal(l.ultimo.hora, 1795770000);
    /* Modo distinto del pedido: el lazo lo rechaza. */
    assert_int_equal(puente_pedir_config(&p, &c, SERVICIO_NORMAL, false, 0, 2000), PUENTE_ERR_MODO);
    /* Error del guardado. */
    l.resultado = -2;
    assert_int_equal(puente_pedir_config(&p, &c, SERVICIO_BRINGUP, false, 0, 2000), -2);
    l.parar = true;
    pthread_join(h, NULL);
    puente_destruir(&p);
}

static void sin_lazo_vence_el_plazo_y_libera_el_buzon(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    config_t c = una_config(2200);
    const int64_t t0 = puente_ahora_ms();
    assert_int_equal(puente_pedir_config(&p, &c, SERVICIO_BRINGUP, false, 0, 100), PUENTE_ERR_PLAZO);
    const int64_t dt = puente_ahora_ms() - t0;
    assert_true(dt >= 100 && dt < 1000);
    assert_false(p.hay_pedido);
    /* Un lazo que llega tarde ya no encuentra el pedido vencido. */
    puente_pedido_t ped;
    bool met;
    assert_false(puente_atender(&p, &ped, &met));
    puente_destruir(&p);
}

static void *pedir(void *arg) {
    puente_t *p = arg;
    config_t c = una_config(2300);
    return (void *)(intptr_t)puente_pedir_config(p, &c, SERVICIO_NORMAL, false, 0, 2000);
}

static void pedidos_concurrentes_se_serializan(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    lazo_t l = { .p = &p, .modo = SERVICIO_NORMAL, .resultado = 0 };
    pthread_t h, a[4];
    assert_int_equal(pthread_create(&h, NULL, lazo, &l), 0);
    for (int i = 0; i < 4; i++) assert_int_equal(pthread_create(&a[i], NULL, pedir, &p), 0);
    for (int i = 0; i < 4; i++) {
        void *r;
        pthread_join(a[i], &r);
        assert_int_equal((int)(intptr_t)r, 0);
    }
    assert_int_equal(l.pedidos, 4);
    l.parar = true;
    pthread_join(h, NULL);
    puente_destruir(&p);
}

static void metricas_a_pedido(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    static puente_vista_t v;
    memset(&v, 0, sizeof(v));
    v.inst.ts = 1795770000;
    v.inst.seg_desde_ultima = 4;
    v.tramas_tx = 7;
    puente_publicar(&p, &v);
    lazo_t l = { .p = &p };
    pthread_t h;
    assert_int_equal(pthread_create(&h, NULL, lazo, &l), 0);
    static web_diag_t d;
    puente_diagnostico(&p, puente_ahora_ms(), 1000, &d);
    assert_true(d.hay_metricas);
    assert_true(d.m.cpu_usage_pct > 12.0);
    assert_true(d.propio[0]);
    assert_int_equal(d.tramas_tx, 7);
    assert_int_equal(d.seg_desde_ultima, 4);
    assert_int_equal(l.metricas, 1);
    puente_diagnostico(&p, puente_ahora_ms(), 1000, &d);  /* vigentes: no se piden */
    assert_int_equal(l.metricas, 1);
    puente_diagnostico(&p, puente_ahora_ms() + 3000, 1000, &d);  /* viejas: se piden */
    assert_int_equal(l.metricas, 2);
    l.parar = true;
    pthread_join(h, NULL);
    puente_destruir(&p);
}

static void limite_compartido(void **state) {
    (void)state;
    static puente_t p;
    assert_int_equal(puente_init(&p), 0);
    for (int i = 0; i < 5; i++) puente_limite_resultado(&p, false, 1000);
    assert_int_equal(puente_limite_restante_ms(&p, 1000), WEB_BLOQUEO_MS);
    assert_int_equal(puente_limite_restante_ms(&p, 1000 + WEB_BLOQUEO_MS), 0);
    puente_destruir(&p);
}

int main(void) {
    const struct CMUnitTest pruebas[] = {
        cmocka_unit_test(vista_se_copia),
        cmocka_unit_test(pedido_llega_al_lazo_y_vuelve),
        cmocka_unit_test(sin_lazo_vence_el_plazo_y_libera_el_buzon),
        cmocka_unit_test(pedidos_concurrentes_se_serializan),
        cmocka_unit_test(metricas_a_pedido),
        cmocka_unit_test(limite_compartido),
    };
    return cmocka_run_group_tests_name("puente", pruebas, NULL, NULL);
}

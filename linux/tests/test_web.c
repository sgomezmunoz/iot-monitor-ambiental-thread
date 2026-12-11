/*
 * Pruebas de desarrollo de las funciones puras de la API HTTP (web.c):
 * JSON y su escape, formularios urlencoded, Origin, limite de intentos de
 * contrasena (RF-32), historial CSV -> JSON (RF-30) y diagnostico (RF-61).
 */
#define _GNU_SOURCE

#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cmocka.h>
#include "logger.h"
#include "web.h"

#define T0 ((time_t)1795770000)  /* 2026-11-27 09:00:00 UTC */

static char g_dir[256];

static int preparar(void **state) {
    (void)state;
    const char *t = getenv("TMPDIR");
    snprintf(g_dir, sizeof(g_dir), "%s/envmond-web-XXXXXX", t != NULL ? t : "/tmp");
    setenv("TZ", "UTC", 1);
    tzset();
    return mkdtemp(g_dir) != NULL ? 0 : -1;
}

static void borrar(const char *a) {
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", g_dir, a);
    unlink(p);
}

static int terminar(void **state) {
    (void)state;
    borrar("2026-11-26.csv");
    borrar("2026-11-27.csv");
    borrar("fd-socket");
    borrar("fd-archivo");
    borrar("fd-otro");
    return rmdir(g_dir);
}

static void escribir(const char *a, const char *txt) {
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", g_dir, a);
    FILE *f = fopen(p, "wb");
    assert_non_null(f);
    fputs(txt, f);
    fclose(f);
}

/* ---------- JSON ---------- */

static void json_escapa_texto(void **state) {
    (void)state;
    web_buf_t b;
    web_buf_init(&b);
    web_json_texto(&b, "a\"b\\c\n<script>&\x01 ñ");
    assert_string_equal(b.p, "\"a\\\"b\\\\c\\u000a\\u003cscript\\u003e\\u0026\\u0001 ñ\"");
    web_buf_liberar(&b);
}

static void json_centesimas(void **state) {
    (void)state;
    web_buf_t b;
    web_buf_init(&b);
    web_json_centi(&b, 2455); web_buf_add(&b, " ");
    web_json_centi(&b, -520); web_buf_add(&b, " ");
    web_json_centi(&b, -5);   web_buf_add(&b, " ");
    web_json_centi(&b, 0);
    assert_string_equal(b.p, "24.55 -5.20 -0.05 0.00");
    web_buf_liberar(&b);
}

static void buf_crece(void **state) {
    (void)state;
    web_buf_t b;
    web_buf_init(&b);
    for (int i = 0; i < 2000; i++) web_buf_printf(&b, "%04d", i);
    assert_false(b.error);
    assert_int_equal(b.len, 8000);
    assert_memory_equal(b.p + 7996, "1999", 4);
    char largo[600];
    memset(largo, 'x', sizeof(largo) - 1u);
    largo[sizeof(largo) - 1u] = '\0';
    web_buf_printf(&b, "%s", largo);  /* mas de 256 bytes en un printf */
    assert_int_equal(b.len, 8599);
    web_buf_liberar(&b);
}

static void json_estado_sin_datos_y_con_datos(void **state) {
    (void)state;
    servicio_instantanea_t e;
    memset(&e, 0, sizeof(e));
    e.ts = T0;
    e.seg_desde_ultima = -1;
    web_buf_t b;
    web_buf_init(&b);
    web_json_estado(&b, &e);
    assert_string_equal(b.p,
        "{\"ts\":1795770000,\"estado_sistema\":0,\"nombre\":null,"
        "\"medicion\":{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":null,\"seq\":null},"
        "\"uart\":{\"tramas_ok\":0,\"err_checksum\":0,\"err_trama\":0,\"desconocidas\":0,\"perdidas\":0,"
        "\"seg_desde_ultima\":null},\"stm32\":null,\"nodos\":[],\"ventilador\":null}");
    web_buf_liberar(&b);

    /* Ejemplo de interfaces.md §2, con "nombre". */
    e.estado_sistema = 1;
    e.hay_config = true;
    snprintf(e.nombre, sizeof(e.nombre), "Gabinete <A>");
    e.hay_env = true;
    e.valida = true;
    e.medicion.seq = 42;
    e.medicion.temp_centi = 2450;
    e.medicion.hr_centi = 5310;
    e.uart.tramas_ok = 1200;
    e.seg_desde_ultima = 0;
    e.hay_sta = true;
    e.stm32.uptime_s = 3600;
    snprintf(e.stm32.fw, sizeof(e.stm32.fw), "0.1.0");
    e.stm32.lazo_max_us = 850;
    e.stm32.pila_libre_b = 2048;
    web_buf_init(&b);
    web_json_estado(&b, &e);
    assert_string_equal(b.p,
        "{\"ts\":1795770000,\"estado_sistema\":1,\"nombre\":\"Gabinete \\u003cA\\u003e\","
        "\"medicion\":{\"valida\":true,\"temp_c\":24.50,\"hr\":53.10,\"estado_sensor\":0,\"seq\":42},"
        "\"uart\":{\"tramas_ok\":1200,\"err_checksum\":0,\"err_trama\":0,\"desconocidas\":0,\"perdidas\":0,"
        "\"seg_desde_ultima\":0},\"stm32\":{\"uptime_s\":3600,\"err_i2c\":0,\"causa_reset\":0,"
        "\"fw\":\"0.1.0\",\"lazo_max_us\":850,\"pila_libre_b\":2048},"
        "\"nodos\":[],\"ventilador\":null}");
    web_buf_liberar(&b);

    /* ENV invalida: temp_c y hr en null, estado y seq presentes. */
    e.valida = false;
    e.medicion.estado = 1;
    web_buf_init(&b);
    web_json_estado(&b, &e);
    assert_non_null(strstr(b.p, "\"medicion\":{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":1,\"seq\":42}"));
    web_buf_liberar(&b);
}

/* Fase 6: nodos Thread y ventilador (interfaces.md §2). */
static void json_estado_nodos_y_ventilador(void **state) {
    (void)state;
    servicio_instantanea_t e;
    memset(&e, 0, sizeof(e));
    e.ts = T0;
    e.seg_desde_ultima = -1;
    e.n_nodos = 3;
    e.nodos[0].nod = (parser_nod_t){ .nodo = 2, .seq = 42, .estado = 0, .hay_temp = true,
                                     .temp_centi = 2450, .hay_hr = true, .hr_centi = 5310 };
    e.nodos[0].seg_desde_ultima = 1;
    e.nodos[1].nod = (parser_nod_t){ .nodo = 4, .seq = 7, .estado = 3, .hay_temp = true,
                                     .temp_centi = -520 };
    e.nodos[1].seg_desde_ultima = 0;
    e.nodos[2].nod = (parser_nod_t){ .nodo = 5, .seq = 99999999, .estado = 5 };
    e.nodos[2].seg_desde_ultima = 61;
    e.hay_ventilador = true;
    e.ventilador = (parser_act_t){ .nodo = 3, .encendido = true, .err = false };
    e.seg_ventilador = 4;
    web_buf_t b;
    web_buf_init(&b);
    web_json_estado(&b, &e);
    assert_string_equal(b.p,
        "{\"ts\":1795770000,\"estado_sistema\":0,\"nombre\":null,"
        "\"medicion\":{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":null,\"seq\":null},"
        "\"uart\":{\"tramas_ok\":0,\"err_checksum\":0,\"err_trama\":0,\"desconocidas\":0,\"perdidas\":0,"
        "\"seg_desde_ultima\":null},\"stm32\":null,"
        "\"nodos\":[{\"nodo\":2,\"estado\":0,\"temp_c\":24.50,\"hr\":53.10,\"seq\":42,\"seg_desde_ultima\":1},"
        "{\"nodo\":4,\"estado\":3,\"temp_c\":-5.20,\"hr\":null,\"seq\":7,\"seg_desde_ultima\":0},"
        "{\"nodo\":5,\"estado\":5,\"temp_c\":null,\"hr\":null,\"seq\":99999999,\"seg_desde_ultima\":61}],"
        "\"ventilador\":{\"nodo\":3,\"encendido\":true,\"err\":false,\"seg_desde_ultima\":4}}");
    web_buf_liberar(&b);

    e.ventilador = (parser_act_t){ .nodo = 3, .encendido = false, .err = true };
    web_buf_init(&b);
    web_json_estado(&b, &e);
    assert_non_null(strstr(b.p,
        ",\"ventilador\":{\"nodo\":3,\"encendido\":false,\"err\":true,\"seg_desde_ultima\":4}}"));
    web_buf_liberar(&b);
}

static void json_config_sin_hash(void **state) {
    (void)state;
    config_t c;
    config_sugerida(&c);
    snprintf(c.admin_hash, sizeof(c.admin_hash), "$6$secreto$xxxx");
    web_buf_t b;
    web_buf_init(&b);
    web_json_config(&b, SERVICIO_NORMAL, &c);
    assert_null(strstr(b.p, "admin_hash"));
    assert_null(strstr(b.p, "secreto"));
    assert_non_null(strstr(b.p, "\"modo\":\"normal\",\"config\":{\"nombre\":\"Gabinete documental\","
                                "\"ntp\":\"pool.ntp.org\",\"intervalo_registro_s\":60,\"temp_min\":18.00,"
                                "\"temp_max\":22.00,\"hr_min\":35.00,\"hr_max\":50.00,\"retencion_dias\":7}"));
    web_buf_liberar(&b);
    web_buf_init(&b);
    web_json_config(&b, SERVICIO_BRINGUP, NULL);
    assert_non_null(strstr(b.p, "{\"modo\":\"bringup\",\"config\":null,\"sugerida\":{"));
    web_buf_liberar(&b);
}

static void json_errores_por_campo(void **state) {
    (void)state;
    config_motivo_t m[CONFIG_N_CAMPOS] = { CONFIG_MOTIVO_OK };
    m[CONFIG_CAMPO_PASSWORD] = CONFIG_MOTIVO_LONGITUD;
    m[CONFIG_CAMPO_HR_MAX] = CONFIG_MOTIVO_ESTRECHO;
    web_buf_t b;
    web_buf_init(&b);
    web_json_errores(&b, m);
    assert_string_equal(b.p, "{\"error\":\"validacion\",\"errores\":{\"password\":\"longitud\",\"hr_max\":\"estrecho\"}}");
    web_buf_liberar(&b);
}

/* ---------- formulario ---------- */

static void form_decodifica(void **state) {
    (void)state;
    static web_form_t f;
    const char *c = "nombre=Archivo+Hist%C3%B3rico+%28sala+2%29&password=a%26b%3Dc&ntp=&vacio";
    assert_int_equal(web_form_parse(&f, c, strlen(c)), 0);
    assert_int_equal(f.n, 4);
    assert_string_equal(web_form_get(&f, "nombre"), "Archivo Histórico (sala 2)");
    assert_string_equal(web_form_get(&f, "password"), "a&b=c");
    assert_string_equal(web_form_get(&f, "ntp"), "");
    assert_string_equal(web_form_get(&f, "vacio"), "");
    assert_null(web_form_get(&f, "otro"));
    static const char *const ok[] = { "nombre", "password", "ntp", "vacio" };
    assert_true(web_form_solo(&f, ok, 4));
    assert_false(web_form_solo(&f, ok, 3));
    web_form_borrar(&f);
    assert_int_equal(f.n, 0);
    assert_null(memmem(f.datos, sizeof(f.datos), "a&b=c", 5));  /* contrasena borrada */
}

static void form_rechaza_mal_formados(void **state) {
    (void)state;
    static web_form_t f;
    static const char *const malos[] = { "a=%zz", "a=%4", "a=%", "a=%00", "=1", "a=1&a=2" };
    for (size_t i = 0; i < sizeof(malos) / sizeof(malos[0]); i++)
        assert_int_equal(web_form_parse(&f, malos[i], strlen(malos[i])), -1);
    const char nulo[] = { 'a', '=', '1', '\0', 'b' };
    assert_int_equal(web_form_parse(&f, nulo, sizeof(nulo)), -1);
    char muchos[256] = "";
    for (int i = 0; i < 17; i++) {
        char k[16];
        snprintf(k, sizeof(k), "%sk%d=1", i ? "&" : "", i);
        strcat(muchos, k);
    }
    assert_int_equal(web_form_parse(&f, muchos, strlen(muchos)), -1);
    static char grande[WEB_CUERPO_MAX + 2u];
    memset(grande, 'a', sizeof(grande) - 1u);
    assert_int_equal(web_form_parse(&f, grande, WEB_CUERPO_MAX + 1u), -1);
    assert_int_equal(web_form_parse(&f, grande, WEB_CUERPO_MAX), 0);  /* justo el limite */
    assert_int_equal(web_form_parse(&f, "a=1&&b=2&", 9), 0);
    assert_int_equal(f.n, 2);
}

/* ---------- seguridad ---------- */

static void origen(void **state) {
    (void)state;
    assert_true(web_origen_valido(NULL, "192.168.4.1"));
    assert_true(web_origen_valido("http://192.168.4.1", "192.168.4.1"));
    assert_true(web_origen_valido("http://127.0.0.1:18080", "127.0.0.1:18080"));
    assert_false(web_origen_valido("http://evil.example", "192.168.4.1"));
    assert_false(web_origen_valido("https://192.168.4.1", "192.168.4.1"));
    assert_false(web_origen_valido("null", "192.168.4.1"));
    assert_false(web_origen_valido("http://192.168.4.1", NULL));
}

static void limite_de_intentos(void **state) {
    (void)state;
    web_limite_t l = { 0, 0 };
    for (int i = 0; i < 4; i++) web_limite_fallo(&l, 1000);
    assert_int_equal(web_limite_restante_ms(&l, 1000), 0);
    web_limite_fallo(&l, 1000);  /* quinto */
    assert_int_equal(web_limite_restante_ms(&l, 1000), WEB_BLOQUEO_MS);
    assert_int_equal(web_limite_restante_ms(&l, 1000 + WEB_BLOQUEO_MS - 1), 1);
    web_limite_fallo(&l, 5000);  /* durante el bloqueo no lo alarga */
    assert_int_equal(web_limite_restante_ms(&l, 1000 + WEB_BLOQUEO_MS), 0);
    /* Un acierto reinicia la cuenta. */
    for (int i = 0; i < 4; i++) web_limite_fallo(&l, 40000);
    web_limite_exito(&l);
    for (int i = 0; i < 4; i++) web_limite_fallo(&l, 40000);
    assert_int_equal(web_limite_restante_ms(&l, 40000), 0);
}

/* ---------- historial ---------- */

static void historial_ventana_y_formato(void **state) {
    (void)state;
    escribir("2026-11-26.csv", LOGGER_CABECERA
             "1795737540,1,20,20.00,19.50,20.50,40.00,39.00,41.00\n");   /* 26/11 23:59 */
    escribir("2026-11-27.csv", LOGGER_CABECERA
             "120,0,1,20.00,20.00,20.00,40.00,40.00,40.00\n"              /* sin hora */
             "1795737600,1,4,24.55,24.41,24.70,53.15,53.00,53.30\n"
             "basura,1,2\n"
             "1795737660,1,0,,,,,,\n"
             "1795766400,1,3,-5.20,-5.25,-5.00,95.00,94.99,95.00\n"       /* 08:00 */
             "1795766460,1,3,20.0");                                       /* cortada */
    web_buf_t b;
    web_buf_init(&b);
    web_json_historial(&b, g_dir, T0, 10, 60);  /* desde 23:00 del 26/11 */
    assert_string_equal(b.p,
        "{\"intervalo_s\":60,\"filas\":["
        "{\"inicio\":1795737540,\"hora_ok\":true,\"n_validas\":20,\"temp_c\":{\"prom\":20.00,\"min\":19.50,\"max\":20.50},"
        "\"hr\":{\"prom\":40.00,\"min\":39.00,\"max\":41.00}},"
        "{\"inicio\":1795737600,\"hora_ok\":true,\"n_validas\":4,\"temp_c\":{\"prom\":24.55,\"min\":24.41,\"max\":24.70},"
        "\"hr\":{\"prom\":53.15,\"min\":53.00,\"max\":53.30}},"
        "{\"inicio\":1795737660,\"hora_ok\":true,\"n_validas\":0,\"temp_c\":null,\"hr\":null},"
        "{\"inicio\":1795766400,\"hora_ok\":true,\"n_validas\":3,\"temp_c\":{\"prom\":-5.20,\"min\":-5.25,\"max\":-5.00},"
        "\"hr\":{\"prom\":95.00,\"min\":94.99,\"max\":95.00}}]}");
    web_buf_liberar(&b);

    web_buf_init(&b);
    web_json_historial(&b, g_dir, T0, 1, 60);  /* solo la ultima hora: 08:00 entra */
    assert_non_null(strstr(b.p, "1795766400"));
    assert_null(strstr(b.p, "1795737600"));
    web_buf_liberar(&b);

    web_buf_init(&b);
    web_json_historial(&b, NULL, T0, 24, 60);  /* bring-up */
    assert_string_equal(b.p, "{\"intervalo_s\":60,\"filas\":[]}");
    web_buf_liberar(&b);
}

/* ---------- diagnostico ---------- */

static void diagnostico_puertos_propios(void **state) {
    (void)state;
    static web_diag_t d;
    memset(&d, 0, sizeof(d));
    d.ts = T0;
    d.seg_desde_ultima = 3;
    web_buf_t b;
    web_buf_init(&b);
    web_json_diagnostico(&b, &d);
    assert_non_null(strstr(b.p, "\"sistema\":null,\"red\":null"));
    assert_non_null(strstr(b.p, "\"seg_desde_ultima\":3},\"stm32\":null,\"envmond\":null}"));
    web_buf_liberar(&b);

    d.hay_metricas = true;
    d.m.cpu_usage_pct = 7.46;
    d.m.port_count = 2;
    snprintf(d.m.ports[0].proto, sizeof(d.m.ports[0].proto), "tcp");
    d.m.ports[0].port = 80;
    snprintf(d.m.ports[1].proto, sizeof(d.m.ports[1].proto), "udp");
    d.m.ports[1].port = 68;
    d.propio[0] = true;
    d.m.iface_count = 1;
    snprintf(d.m.ifaces[0].name, sizeof(d.m.ifaces[0].name), "wlan0");
    d.m.ifaces[0].rx_bytes = 1200;
    d.bytes_rx = 36000;
    d.tramas_tx = 1210;
    web_buf_init(&b);
    web_json_diagnostico(&b, &d);
    assert_non_null(strstr(b.p, "\"cpu_pct\":7.5,"));
    assert_non_null(strstr(b.p, "{\"nombre\":\"wlan0\",\"rx_bytes\":1200,\"tx_bytes\":0}"));
    assert_non_null(strstr(b.p, "{\"proto\":\"tcp\",\"puerto\":80,\"proceso\":\"envmond\"},"
                                "{\"proto\":\"udp\",\"puerto\":68,\"proceso\":\"desconocido\"}"));
    assert_non_null(strstr(b.p, "\"bytes_rx\":36000,"));
    assert_non_null(strstr(b.p, "\"tramas_tx\":1210,"));
    web_buf_liberar(&b);
}

static void inodos_de_sockets(void **state) {
    (void)state;
    char p[512];
    snprintf(p, sizeof(p), "%s/fd-socket", g_dir);
    assert_int_equal(symlink("socket:[4242]", p), 0);
    snprintf(p, sizeof(p), "%s/fd-archivo", g_dir);
    assert_int_equal(symlink("/etc/envmon/config", p), 0);
    snprintf(p, sizeof(p), "%s/fd-otro", g_dir);
    assert_int_equal(symlink("socket:[77", p), 0);  /* mal formado */
    uint32_t in[8];
    assert_int_equal(web_inodos_propios(g_dir, in, 8), 1);
    assert_int_equal(in[0], 4242);
    borrar("fd-socket");
    borrar("fd-archivo");
    borrar("fd-otro");
    /* El propio proceso: /proc/self/fd existe siempre. */
    assert_true(web_inodos_propios("/proc/self/fd", in, 8) <= 8);
}

int main(void) {
    const struct CMUnitTest pruebas[] = {
        cmocka_unit_test(json_escapa_texto),
        cmocka_unit_test(json_centesimas),
        cmocka_unit_test(buf_crece),
        cmocka_unit_test(json_estado_sin_datos_y_con_datos),
        cmocka_unit_test(json_estado_nodos_y_ventilador),
        cmocka_unit_test(json_config_sin_hash),
        cmocka_unit_test(json_errores_por_campo),
        cmocka_unit_test(form_decodifica),
        cmocka_unit_test(form_rechaza_mal_formados),
        cmocka_unit_test(origen),
        cmocka_unit_test(limite_de_intentos),
        cmocka_unit_test(historial_ventana_y_formato),
        cmocka_unit_test(diagnostico_puertos_propios),
        cmocka_unit_test(inodos_de_sockets),
    };
    return cmocka_run_group_tests_name("web", pruebas, preparar, terminar);
}

/*
 * envmond: servicio Linux del monitor ambiental (docs/arquitectura.md §5).
 *
 * Un hilo de servicio + hilos HTTP de CivetWeb con mutex (decision de
 * Mateo). Este hilo ejecuta el lazo poll(): UART no bloqueante, signalfd
 * para SIGTERM/SIGINT, el eventfd del puente (pedidos de la web) y un plazo
 * hasta el siguiente latido SYS. Es el unico dueno del estado: toda la
 * logica vive en servicio.c; los hilos HTTP solo leen la vista publicada y
 * dejan pedidos en el puente.
 */
#define _GNU_SOURCE

#include <errno.h>
#include <getopt.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <time.h>
#include <unistd.h>

#include "http.h"
#include "logger.h"
#include "metrics.h"
#include "puente.h"
#include "servicio.h"
#include "uart.h"
#include "web.h"

#define ENVMOND_VERSION "0.3.0"
#define REABRIR_UART_MS 5000
#define REINTENTAR_HTTP_MS 10000

/* Raspberry Pi Zero W: enlace a la UART principal (PL011 con dtoverlay=disable-bt). */
static const char *const UART_DEFECTO = "/dev/serial0";
static const char *const CONFIG_DEFECTO = "/etc/envmon";
static const char *const DATOS_DEFECTO = "/var/lib/envmon";
static const char *const WWW_DEFECTO = "/usr/share/envmon/www";
static const char *const PUERTO_DEFECTO = "80";

typedef struct {
    uart_t uart;
} contexto_t;

static int64_t ahora_ms(void) { return puente_ahora_ms(); }

static void log_stderr(void *ctx, const char *mensaje) {
    (void)ctx;
    fprintf(stderr, "envmond: %s\n", mensaje);
}

static void tx_uart(void *ctx, const char *carga) {
    contexto_t *c = ctx;
    if (uart_abierto(&c->uart)) (void)uart_enviar(&c->uart, carga);
}

static void uso(FILE *f) {
    fprintf(f,
            "uso: envmond [--uart RUTA] [--config-dir DIR] [--data-dir DIR]\n"
            "             [--http-puerto N] [--www-dir DIR]\n"
            "  --uart RUTA        puerto serie hacia el STM32 (por defecto %s)\n"
            "  --config-dir DIR   configuracion y reset.pending (por defecto %s)\n"
            "  --data-dir DIR     historial CSV (por defecto %s)\n"
            "  --http-puerto N    puerto HTTP (por defecto %s; 0 = sin web)\n"
            "  --www-dir DIR      paginas web (por defecto %s)\n"
            "  --version          muestra la version\n",
            UART_DEFECTO, CONFIG_DEFECTO, DATOS_DEFECTO, PUERTO_DEFECTO, WWW_DEFECTO);
}

static void falla_uart(contexto_t *c, int64_t *reabrir, const char *que) {
    fprintf(stderr, "envmond: uart: %s en %s (%s); reintento en %d s\n", que, c->uart.ruta,
            strerror(errno), REABRIR_UART_MS / 1000);
    uart_cerrar(&c->uart);
    *reabrir = ahora_ms() + REABRIR_UART_MS;
}

/* La vista que leen los hilos HTTP. */
static void publicar(puente_t *p, const servicio_t *s, const uart_t *u) {
    static puente_vista_t v;
    memset(&v, 0, sizeof(v));
    servicio_instantanea(s, ahora_ms(), time(NULL), &v.inst);
    v.modo = servicio_modo(s);
    const config_t *cfg = servicio_config(s);
    v.hay_config = cfg != NULL;
    if (cfg != NULL) v.cfg = *cfg;
    v.bytes_rx = u->bytes_rx;
    v.bytes_tx = u->bytes_tx;
    v.tramas_tx = u->tramas_tx;
    puente_publicar(p, &v);
}

/* Metricas (RF-60 a RF-64): metrics.c guarda estado estatico, por eso solo
 * se llama desde este hilo. Marca los sockets propios (RF-61). */
static void recolectar_metricas(puente_t *p) {
    static sys_metrics_t m;
    static uint32_t inodos[64];
    bool propio[METRICS_MAX_PORTS] = { false };
    const metrics_paths_t rutas = metrics_default_paths();
    memset(&m, 0, sizeof(m));
    if (metrics_collect(&rutas, &m) != 0) fprintf(stderr, "envmond: metricas incompletas\n");
    const size_t n = web_inodos_propios("/proc/self/fd", inodos, sizeof(inodos) / sizeof(inodos[0]));
    for (size_t i = 0; i < m.port_count && i < METRICS_MAX_PORTS; i++)
        for (size_t j = 0; j < n && !propio[i]; j++) propio[i] = m.ports[i].inode == inodos[j];
    puente_poner_metricas(p, &m, propio, ahora_ms());
}

/* Hora del navegador (decision de Mateo): la Pi Zero W no tiene RTC y con
 * el bring-up por punto de acceso no hay NTP. Solo si el reloj
 * marca antes de 2026-01-01 y la hora recibida es posterior (CAP_SYS_TIME). */
static void ajustar_hora(bool hay, time_t hora) {
    if (!hay || time(NULL) >= LOGGER_HORA_MINIMA || hora < LOGGER_HORA_MINIMA) return;
    const struct timespec ts = { hora, 0 };
    if (clock_settime(CLOCK_REALTIME, &ts) == 0)
        fprintf(stderr, "envmond: reloj ajustado con la hora del navegador (%lld)\n", (long long)hora);
    else
        fprintf(stderr, "envmond: no se pudo ajustar el reloj: %s\n", strerror(errno));
}

static void atender_puente(puente_t *p, servicio_t *s) {
    static puente_pedido_t ped;
    bool metricas = false;
    if (puente_atender(p, &ped, &metricas)) {
        int r;
        if (servicio_modo(s) != ped.modo_requerido) {
            r = PUENTE_ERR_MODO;
        } else {
            ajustar_hora(ped.hay_hora, ped.hora);
            r = servicio_aplicar_config(s, &ped.cfg, ahora_ms(), time(NULL));
        }
        puente_responder(p, ped.turno, r);
        explicit_bzero(&ped, sizeof(ped));
    }
    if (metricas) recolectar_metricas(p);
}

int main(int argc, char **argv) {
    const char *ruta_uart = UART_DEFECTO;
    const char *dir_config = CONFIG_DEFECTO;
    const char *dir_datos = DATOS_DEFECTO;
    const char *dir_www = WWW_DEFECTO;
    const char *puerto = PUERTO_DEFECTO;
    static const struct option opciones[] = {
        { "uart", required_argument, NULL, 'u' },
        { "config-dir", required_argument, NULL, 'c' },
        { "data-dir", required_argument, NULL, 'd' },
        { "http-puerto", required_argument, NULL, 'p' },
        { "www-dir", required_argument, NULL, 'w' },
        { "version", no_argument, NULL, 'V' },
        { "help", no_argument, NULL, 'h' },
        { NULL, 0, NULL, 0 },
    };
    int op;
    while ((op = getopt_long(argc, argv, "u:c:d:p:w:Vh", opciones, NULL)) != -1) {
        switch (op) {
        case 'u': ruta_uart = optarg; break;
        case 'c': dir_config = optarg; break;
        case 'd': dir_datos = optarg; break;
        case 'p': puerto = optarg; break;
        case 'w': dir_www = optarg; break;
        case 'V': puts("envmond " ENVMOND_VERSION); return 0;
        case 'h': uso(stdout); return 0;
        default: uso(stderr); return 2;
        }
    }
    if (optind != argc) { uso(stderr); return 2; }
    const bool con_web = strcmp(puerto, "0") != 0;
    setvbuf(stderr, NULL, _IOLBF, 0);  /* una linea por mensaje en journald */

    /* Las senales se bloquean ANTES de crear los hilos de CivetWeb (heredan
     * la mascara): solo este hilo las recibe, por signalfd. */
    sigset_t senales;
    sigemptyset(&senales);
    sigaddset(&senales, SIGTERM);
    sigaddset(&senales, SIGINT);
    if (sigprocmask(SIG_BLOCK, &senales, NULL) != 0) { perror("envmond: sigprocmask"); return 1; }
    signal(SIGPIPE, SIG_IGN);
    const int sfd = signalfd(-1, &senales, SFD_CLOEXEC | SFD_NONBLOCK);
    if (sfd < 0) { perror("envmond: signalfd"); return 1; }

    static contexto_t c;
    uart_init(&c.uart);
    static servicio_t s;
    const servicio_params_t prm = { dir_config, dir_datos, tx_uart, log_stderr, &c, NULL };
    fprintf(stderr, "envmond: version %s, uart %s, config %s, datos %s\n", ENVMOND_VERSION,
            ruta_uart, dir_config, dir_datos);
    /* RF-53: un reset pendiente se completa aqui, antes de servir la web. */
    if (servicio_init(&s, &prm, ahora_ms(), time(NULL)) != 0) {
        fprintf(stderr, "envmond: directorios no validos\n");
        close(sfd);
        return 2;
    }
    static puente_t p;
    if (puente_init(&p) != 0) { perror("envmond: puente"); close(sfd); return 1; }
    publicar(&p, &s, &c.uart);
    http_t *http = NULL;
    int64_t reintentar_http = 0;

    int64_t reabrir = 0;
    if (uart_abrir(&c.uart, ruta_uart) != 0) falla_uart(&c, &reabrir, "no se pudo abrir");

    bool salir = false;
    while (!salir) {
        int64_t t = ahora_ms();
        servicio_tick(&s, t, time(NULL));
        if (uart_abierto(&c.uart) && uart_tx_pendiente(&c.uart) && uart_vaciar(&c.uart) != 0)
            falla_uart(&c, &reabrir, "error de escritura");
        if (!uart_abierto(&c.uart) && t >= reabrir) {
            if (uart_abrir(&c.uart, ruta_uart) == 0)
                fprintf(stderr, "envmond: uart: %s abierto\n", ruta_uart);
            else
                falla_uart(&c, &reabrir, "no se pudo abrir");
        }
        publicar(&p, &s, &c.uart);
        if (con_web && http == NULL && t >= reintentar_http) {
            http = http_iniciar(&p, puerto, dir_www, dir_datos, log_stderr, NULL);
            if (http == NULL) reintentar_http = t + REINTENTAR_HTTP_MS;
        }

        int plazo = servicio_plazo_ms(&s, t);
        if (!uart_abierto(&c.uart) && reabrir - t < plazo) plazo = (int)(reabrir - t > 0 ? reabrir - t : 0);
        struct pollfd pfd[3] = { { .fd = sfd, .events = POLLIN },
                                 { .fd = puente_fd(&p), .events = POLLIN },
                                 { .fd = -1 } };
        nfds_t n = 2;
        if (uart_abierto(&c.uart)) {
            pfd[2].fd = c.uart.fd;
            pfd[2].events = (short)(POLLIN | (uart_tx_pendiente(&c.uart) ? POLLOUT : 0));
            n = 3;
        }
        if (poll(pfd, n, plazo) < 0) {
            if (errno == EINTR) continue;
            perror("envmond: poll");
            break;
        }
        if (pfd[0].revents & POLLIN) {
            struct signalfd_siginfo si;
            if (read(sfd, &si, sizeof(si)) == (ssize_t)sizeof(si))
                fprintf(stderr, "envmond: senal %u, deteniendo\n", (unsigned)si.ssi_signo);
            salir = true;
        }
        if (n == 3 && pfd[2].revents != 0) {
            const short ev = pfd[2].revents;
            bool fallo = false;
            if (ev & POLLIN) {
                uint8_t buf[512];
                ssize_t r;
                while ((r = uart_leer(&c.uart, buf, sizeof(buf))) > 0)
                    servicio_bytes(&s, buf, (size_t)r, ahora_ms(), time(NULL));
                if (r < 0) fallo = true;
            }
            if (!fallo && (ev & POLLOUT) && uart_vaciar(&c.uart) != 0) fallo = true;
            if (!fallo && (ev & (POLLERR | POLLNVAL | POLLHUP)) && !(ev & POLLIN)) {
                errno = EIO;
                fallo = true;
            }
            if (fallo) falla_uart(&c, &reabrir, "el puerto fallo");
        }
        if (pfd[1].revents & POLLIN) {
            atender_puente(&p, &s);
            publicar(&p, &s, &c.uart);  /* la web ve el cambio de inmediato */
        }
    }

    http_detener(http);  /* primero los hilos HTTP: ya nadie usa el puente */
    servicio_detener(&s);
    uart_cerrar(&c.uart);
    puente_destruir(&p);
    close(sfd);
    return 0;
}

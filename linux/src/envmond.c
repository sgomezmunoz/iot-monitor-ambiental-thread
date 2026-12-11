/*
 * envmond: servicio Linux del monitor ambiental (docs/arquitectura.md §5).
 *
 * Un hilo de servicio + hilos HTTP de CivetWeb con mutex (decision de
 * Mateo). Este hilo ejecuta el lazo poll(): UART no bloqueante, signalfd
 * para SIGTERM/SIGINT, el eventfd del puente (pedidos de la web), la FIFO
 * de nodos Thread (tramas NOD/ACT del puente IoT, Fase 6) y un plazo hasta
 * el siguiente latido SYS. Es el unico dueno del estado: toda la
 * logica vive en servicio.c; los hilos HTTP solo leen la vista publicada y
 * dejan pedidos en el puente.
 */
#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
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
/* Escribe iot/tools/puente_iot.py --fifo; /run/envmon lo crea systemd
 * (RuntimeDirectory=envmon, grupo envmon con escritura). */
static const char *const NODOS_DEFECTO = "/run/envmon/nodos";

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
            "             [--http-puerto N] [--www-dir DIR] [--fifo-nodos RUTA]\n"
            "  --uart RUTA        puerto serie hacia el STM32 (por defecto %s)\n"
            "  --config-dir DIR   configuracion y reset.pending (por defecto %s)\n"
            "  --data-dir DIR     historial CSV (por defecto %s)\n"
            "  --http-puerto N    puerto HTTP (por defecto %s; 0 = sin web)\n"
            "  --www-dir DIR      paginas web (por defecto %s)\n"
            "  --fifo-nodos RUTA  FIFO con tramas NOD/ACT del puente IoT (por defecto %s;\n"
            "                     \"\" = sin nodos). Se crea con modo 0660 si falta.\n"
            "  --version          muestra la version\n",
            UART_DEFECTO, CONFIG_DEFECTO, DATOS_DEFECTO, PUERTO_DEFECTO, WWW_DEFECTO, NODOS_DEFECTO);
}

/* FIFO de nodos: se crea si falta (0660, el puente IoT escribe como grupo
 * envmon) y se abre O_RDWR | O_NONBLOCK: al tener este proceso tambien el
 * extremo de escritura, poll() no da POLLHUP en bucle cuando el puente
 * cierra, y open() no bloquea esperando un escritor. Si no se puede, se
 * avisa una vez y envmond sigue sin nodos (el flujo UART no depende de esto).
 * Devuelve el descriptor o -1. */
static int abrir_fifo_nodos(const char *ruta) {
    if (ruta[0] == '\0') return -1;
    bool creada = false;
    if (mkfifo(ruta, 0660) == 0) creada = true;
    else if (errno != EEXIST) {
        fprintf(stderr, "envmond: nodos: no se pudo crear la FIFO %s (%s); sigue sin nodos\n", ruta,
                strerror(errno));
        return -1;
    }
    const int fd = open(ruta, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "envmond: nodos: no se pudo abrir %s (%s); sigue sin nodos\n", ruta,
                strerror(errno));
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISFIFO(st.st_mode)) {
        fprintf(stderr, "envmond: nodos: %s no es una FIFO; sigue sin nodos\n", ruta);
        close(fd);
        return -1;
    }
    /* mkfifo() aplica la umask (0022 por defecto): se fija 0660 explicito. */
    if (creada && fchmod(fd, 0660) != 0)
        fprintf(stderr, "envmond: nodos: no se pudo fijar el modo 0660 de %s (%s)\n", ruta,
                strerror(errno));
    fprintf(stderr, "envmond: nodos: leyendo %s\n", ruta);
    return fd;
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
    const char *ruta_nodos = NODOS_DEFECTO;
    static const struct option opciones[] = {
        { "uart", required_argument, NULL, 'u' },
        { "config-dir", required_argument, NULL, 'c' },
        { "data-dir", required_argument, NULL, 'd' },
        { "http-puerto", required_argument, NULL, 'p' },
        { "www-dir", required_argument, NULL, 'w' },
        { "fifo-nodos", required_argument, NULL, 'n' },
        { "version", no_argument, NULL, 'V' },
        { "help", no_argument, NULL, 'h' },
        { NULL, 0, NULL, 0 },
    };
    int op;
    while ((op = getopt_long(argc, argv, "u:c:d:p:w:n:Vh", opciones, NULL)) != -1) {
        switch (op) {
        case 'u': ruta_uart = optarg; break;
        case 'c': dir_config = optarg; break;
        case 'd': dir_datos = optarg; break;
        case 'p': puerto = optarg; break;
        case 'w': dir_www = optarg; break;
        case 'n': ruta_nodos = optarg; break;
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
    int fd_nodos = abrir_fifo_nodos(ruta_nodos);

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
        struct pollfd pfd[4] = { { .fd = sfd, .events = POLLIN },
                                 { .fd = puente_fd(&p), .events = POLLIN },
                                 { .fd = -1 }, { .fd = -1 } };
        nfds_t n = 2;
        int i_uart = -1, i_nodos = -1;
        if (uart_abierto(&c.uart)) {
            i_uart = (int)n++;
            pfd[i_uart].fd = c.uart.fd;
            pfd[i_uart].events = (short)(POLLIN | (uart_tx_pendiente(&c.uart) ? POLLOUT : 0));
        }
        if (fd_nodos >= 0) {
            i_nodos = (int)n++;
            pfd[i_nodos].fd = fd_nodos;
            pfd[i_nodos].events = POLLIN;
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
        if (i_uart >= 0 && pfd[i_uart].revents != 0) {
            const short ev = pfd[i_uart].revents;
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
        if (i_nodos >= 0 && pfd[i_nodos].revents != 0) {
            const short ev = pfd[i_nodos].revents;
            ssize_t r = 0;
            if (ev & POLLIN) {
                uint8_t buf[512];
                while ((r = read(fd_nodos, buf, sizeof(buf))) > 0)
                    servicio_bytes_nodos(&s, buf, (size_t)r, ahora_ms(), time(NULL));
                if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) r = 0;
            }
            /* Con O_RDWR no hay POLLHUP; cualquier otro error deja sin nodos. */
            if (r < 0 || (ev & (POLLERR | POLLNVAL))) {
                fprintf(stderr, "envmond: nodos: la FIFO fallo (%s); sigue sin nodos\n",
                        r < 0 ? strerror(errno) : "POLLERR");
                close(fd_nodos);
                fd_nodos = -1;
            }
        }
        if (pfd[1].revents & POLLIN) {
            atender_puente(&p, &s);
            publicar(&p, &s, &c.uart);  /* la web ve el cambio de inmediato */
        }
    }

    http_detener(http);  /* primero los hilos HTTP: ya nadie usa el puente */
    servicio_detener(&s);
    uart_cerrar(&c.uart);
    if (fd_nodos >= 0) close(fd_nodos);
    puente_destruir(&p);
    close(sfd);
    return 0;
}

#ifndef ENVMOND_PARSER_H
#define ENVMOND_PARSER_H

/*
 * Parser de tramas UART STM32 -> Raspberry Pi Zero W para envmond.
 *
 * Unica definicion valida del protocolo: docs/protocolo-uart.md (v0.2).
 * El parser no hace E/S ni usa memoria dinamica: recibe bytes y devuelve
 * mensajes decodificados y contadores (RF-10, RF-11, RF-12, RF-62).
 * Pruebas: PU-04, PU-05 y PU-06 (linux/tests/test_parser.c).
 *
 * El mismo encuadre (framing, checksum, division de campos) decodifica las
 * tramas NOD y ACT de los nodos Thread (propuesta de iot/README.md §7), que
 * llegan por una FIFO desde el puente IoT, no por la UART. Cada parser_t
 * tiene un origen fijo: el de la UART (parser_init) solo conoce ENV, STA y
 * BTN, y cuenta NOD/ACT como desconocidas, igual que antes de la Fase 6; el
 * de la FIFO (parser_init_nodos) solo conoce NOD y ACT.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Longitud maxima de una linea, incluidos '$' y "\r\n" (protocolo §2). */
#define PARSER_MAX_LINE 64u
/* Capacidad de parser_sta_t.fw, incluido el '\0'. */
#define PARSER_FW_MAX 12u

typedef enum {
    PARSER_NADA = 0,
    PARSER_ENV,
    PARSER_STA,
    PARSER_BTN, /* solo existe BTN,RST; no lleva mas datos */
    PARSER_NOD, /* solo con parser_init_nodos() */
    PARSER_ACT  /* solo con parser_init_nodos() */
} parser_tipo_t;

/* Que tipos acepta un parser_t (ver arriba). */
typedef enum {
    PARSER_ORIGEN_STM32 = 0,  /* UART: ENV, STA, BTN */
    PARSER_ORIGEN_NODOS       /* FIFO del puente IoT: NOD, ACT */
} parser_origen_t;

typedef struct {
    uint32_t seq;        /* 0..99999999 */
    uint8_t estado;      /* 0..3 */
    bool valida;         /* estado == 0 */
    int32_t temp_centi;  /* centesimas de grado C; 0 si !valida */
    uint16_t hr_centi;   /* centesimas de %HR; 0 si !valida */
} parser_env_t;

typedef struct {
    uint32_t uptime_s;
    uint32_t err_i2c;
    uint8_t causa_reset;      /* 0..4 */
    char fw[PARSER_FW_MAX];   /* "MAJ.MIN.PAT" */
    uint32_t lazo_max_us;     /* 0..99999 */
    uint32_t pila_libre_b;    /* 0..99999 */
} parser_sta_t;

/* $NOD,<nodo>,<seq>,<temp>,<hr>,<estado>*CS. Estados: 0 valida,
 * 1 sin lecturas recientes, 3 fuera de rango, 4 simulada, 5 nodo caido (el 2
 * no existe). temp y hr van en 0 y 4, vacios en 1 y 5; en 3 cada uno puede
 * ir o no. */
typedef struct {
    uint8_t nodo;        /* 00..99 */
    uint32_t seq;        /* 0..99999999 */
    uint8_t estado;      /* 0, 1, 3, 4 o 5 */
    bool hay_temp;
    int32_t temp_centi;  /* 0 si !hay_temp */
    bool hay_hr;
    uint16_t hr_centi;   /* 0 si !hay_hr */
} parser_nod_t;

/* $ACT,<nodo>,<v>,<err>*CS: estado ordenado del actuador y si confirmo. */
typedef struct {
    uint8_t nodo;        /* 00..99 */
    bool encendido;      /* v = 1 */
    bool err;            /* err = 1: el nodo no confirmo */
} parser_act_t;

typedef struct {
    parser_tipo_t tipo;
    union {
        parser_env_t env;
        parser_sta_t sta;
        parser_nod_t nod;
        parser_act_t act;
    } u;
} parser_msg_t;

/* Mismos nombres que el objeto "uart" de GET /api/estado (interfaces.md §2). */
typedef struct {
    uint32_t tramas_ok;
    uint32_t err_checksum;
    uint32_t err_trama;
    uint32_t desconocidas;
    uint32_t perdidas;
} parser_contadores_t;

/* Estado interno: tratarlo como opaco y usar solo las funciones de abajo. */
typedef struct {
    parser_origen_t origen;
    char buf[PARSER_MAX_LINE];
    size_t len;
    bool en_trama;
    parser_contadores_t cont;
    bool hay_seq;
    uint32_t ultimo_seq;
    bool hay_uptime;
    uint32_t ultimo_uptime;
    bool reinicio_pendiente;
    uint32_t reinicios_inferidos;
} parser_t;

/* Parser de la UART del STM32 (origen PARSER_ORIGEN_STM32). */
void parser_init(parser_t *p);
/* Parser de la FIFO de nodos (origen PARSER_ORIGEN_NODOS). */
void parser_init_nodos(parser_t *p);

/* Procesa un byte. Si completa un mensaje valido, llena *out y devuelve su
 * tipo; en otro caso devuelve PARSER_NADA. */
parser_tipo_t parser_byte(parser_t *p, uint8_t b, parser_msg_t *out);

/* Consume bytes de datos[0..n) hasta completar un mensaje o agotar el bloque.
 * Devuelve cuantos bytes uso y deja el tipo en *tipo (PARSER_NADA si no
 * completo ninguno). El llamador repite con el resto del bloque. */
size_t parser_bloque(parser_t *p, const uint8_t *datos, size_t n,
                     parser_msg_t *out, parser_tipo_t *tipo);

const parser_contadores_t *parser_contadores(const parser_t *p);

/* Retrocesos de seq sin STA previo que se trataron como reinicio del STM32.
 * Dato interno de diagnostico: no forma parte de /api/estado. */
uint32_t parser_reinicios_inferidos(const parser_t *p);

#endif

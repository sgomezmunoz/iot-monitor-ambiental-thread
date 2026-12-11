#ifndef ENVMOND_HTTP_H
#define ENVMOND_HTTP_H

/*
 * Servidor HTTP de envmond con CivetWeb (docs/interfaces.md §2bis).
 * Los manejadores corren en los hilos de CivetWeb (num_threads = 2) y solo
 * hablan con el lazo a traves del puente.
 */

#include "puente.h"

#define HTTP_HILOS "2"

typedef struct http http_t;

/* Arranca el servidor en `puerto` sirviendo `dir_www`. dir_datos es donde
 * esta el historial CSV. Devuelve NULL si no pudo escuchar. */
http_t *http_iniciar(puente_t *p, const char *puerto, const char *dir_www, const char *dir_datos,
                     void (*log)(void *ctx, const char *mensaje), void *ctx);
void http_detener(http_t *h);

#endif

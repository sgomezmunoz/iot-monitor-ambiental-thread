# Registro de asistencia IA #9: módulo `metrics` y PU-08

Responsable: Juan Fernando (juanfermc31). Herramienta: Gemini, según lo informó Juan Fernando. Fecha del commit: 2026-11-24. Registrado por Mateo el 2026-11-29.

**La transcripción no está disponible.** Este archivo resume lo que informó Juan Fernando y lo que se puede comprobar en el repositorio. No es una exportación de la conversación.

## Propósito

Diseñar e implementar el módulo de métricas del sistema para la página de diagnóstico:

- `linux/src/metrics.h` y `linux/src/metrics.c`: lectura de `/proc` para RF-60 (CPU, memoria), RF-61 (bytes por interfaz y puertos TCP/UDP en escucha) y RF-64 (RSS, CPU y descriptores del propio proceso).
- `linux/tests/test_metrics.c` (PU-08) y su regla en `linux/Makefile`.

## Resultado en el repositorio

- Commit `cd1d9ef` de juanfermc31, «feat(metrics): implementar modulo metrics en C11 con pruebas CMocka (PU-08) y validacion Valgrind (RNF-03)».
- `metrics.c` (268 líneas), `metrics.h` (64) y `test_metrics.c` (159), sin cambios desde entonces en `main`.
- `test_metrics.c` tiene 2 pruebas CMocka:
  - `test_metrics_collection_fixtures`: escribe archivos de `/proc` de ejemplo en un directorio temporal y compara memoria, RSS, descriptores, interfaces y puertos con valores esperados. Para la CPU solo comprueba que el porcentaje sea ≥ 0.
  - `test_metrics_real_host`: lee el `/proc` real del host y comprueba que no falle.

## Verificación

Según lo informado por Juan Fernando: revisión contra `interfaces.md`, compilación estricta (`-std=c11 -Wall -Wextra -Werror`), pruebas CMocka y Valgrind.

Verificación de PU-08 por Mateo (2026-11-29, `main` en `241a600`):

- `make -C linux tests/test_metrics` y su ejecución: 2/2 pruebas en PASSED ([tests/evidencias/pu08-test.txt](../../tests/evidencias/pu08-test.txt)).
- La misma prueba bajo Valgrind, con los flags de `make -C linux valgrind`: 0 errores y sin fugas ([tests/evidencias/pu08-valgrind.txt](../../tests/evidencias/pu08-valgrind.txt)).

**Resultado: PU-08 queda en curso, no aprobada.** El criterio de la matriz pide copias de `/proc/stat`, `/proc/meminfo`, `/proc/net/dev` y `/proc/net/tcp` tomadas de la placa, con valores esperados para cada archivo. La prueba usa datos sintéticos y solo comprueba que la CPU sea ≥ 0. Falta:

1. Usar copias reales de `/proc` de la Raspberry Pi Zero 2 W, con sus valores esperados.
2. Comparar el porcentaje de CPU con un valor calculado a mano a partir de dos lecturas de `/proc/stat`.

Otra opción es que el equipo cambie el criterio. El detalle está en [tests/registro.md](../../tests/registro.md).

# Registro de asistencia IA #18: placa final Raspberry Pi Zero W

Fecha: 2026-11-30. Responsable: Mateo. Herramienta: Claude Code (Anthropic, modelo Claude Opus 5.5), en la rama `docs/placa-pi-zero-w`, creada desde `origin/main` (`66d2a21`).

Este archivo resume la sesión y no es una exportación completa de la conversación.

## Contexto

Decisión del equipo (Mateo, 2026-11-30): la placa final es la Raspberry Pi Zero W Rev 1.1 (ARMv6, un núcleo a 1 GHz, 512 MB, Raspberry Pi OS de 32 bits, Wi-Fi de 2,4 GHz, sin Ethernet y sin RTC; PL011 en GPIO14/15 = `/dev/serial0`, Bluetooth desactivado con `dtoverlay=disable-bt`). La Zero 2 W deja de ser el destino. La Milk-V Duo S se perdió el 2026-11-27 y queda solo como historia. Varios documentos, algunos de Andrew, todavía nombraban la Milk-V o la Zero 2 W.

## Decisiones de Mateo

- Buscar en todo el repositorio (salvo `linux/third_party/` y `.git`) los términos de la placa anterior y clasificar cada coincidencia como ACTUALIZAR, CONSERVAR COMO HISTORIA o PREGUNTAR antes de editar.
- Conservar sin tocar: `uso-ia.md`, `ia-chats/`, las entradas fechadas de `roles.md` y `tests/registro.md`, `tests/evidencias/` y las menciones explícitas al reto anterior o a la pérdida de la Milk-V.
- Una sola nota de historia en `descripcion-sistema.md` y otra en la tabla de decisiones de `arquitectura.md` (D9).
- Corrección de Mateo a la propuesta: Valgrind **sí** funciona en ARMv6 (Memcheck en la Zero W, 30 min sin errores e integración 38/38); SystemTap no se usó; el build de host con `socat` sigue como verificación principal.
- Las decisiones de `requerimientos.md` §6 que ya resolvió la evidencia de Andrew (RAM, hora, `crypt` `$6$`, Valgrind, pines de la UART) se marcan resueltas, con enlace a `tests/evidencias/zero-w-armv6.md`.
- UART y consola serie: usar exactamente lo documentado por Andrew en `linux/README.md` §6 y `hardware/README.md` (PL011 en GPIO14/15, `enable_uart=1`, `uart_2ndstage=0`, `disable-bt`, `console=tty1` conservada).
- RNF-09: quitar «el puerto Ethernet» y agregar «sin tapar la antena Wi-Fi con metal», como PS-07.
- No tocar la matriz, el manual, el código (salvo comentarios), `linux/www`, `firmware/src`, `uart_probe.c` ni `milkv_readonly_probe.sh`.

## Trabajo de la herramienta

- Búsqueda y tabla de clasificación (170 coincidencias).
- Reescritura de `linux/README.md` §1 a §5 y de `docs/bringup-v0.md` para la Zero W, con un párrafo «Histórico: Milk-V Duo S»; `milkv_readonly_probe.sh` queda descrito como histórico.
- Actualización de README, `docs/README.md`, descripción, requerimientos (nombre y datos de la placa, decisiones resueltas, RNF-09), arquitectura (§3, compilación, D4, D8, D9), guía (placa, §6.2, §6.3, un solo núcleo, RF-46, pendientes), criterios de conservación, `hardware/README.md` (sin la columna de destino), `firmware/README.md`, rol de Andrew en `roles.md` y comentarios de `linux/Makefile`, `envmond.c`, `parser.c`, `parser.h`, `envmond.service` y `env_protocol.h`.
- Rendimiento con un núcleo: el diseño no depende de varios núcleos (el lazo pasa casi todo el tiempo en `poll`); se citan CPU media de 0,14 % y RSS máximo de 1,5 MiB, aclarando que se midieron con la Fase B y que el consumo de la Fase C (CivetWeb) no se midió en la placa.

Hallazgos señalados a Mateo durante la revisión:

- `env_protocol.h`: las funciones `env_temp_centi`, `env_humidity_centi` y `env_sht_crc8` son las conversiones del SHT31 y el firmware DHT11 no las usa (solo `tests/test_protocol.c`). Cambiar el comentario a «DHT11» habría sido falso; se documentó como conversión heredada del SHT31.
- La RAM medida (1,5 MiB) corresponde a la Fase B, antes de CivetWeb.
- `tests/evidencias/zero-w-armv6.md` decía que «el diseño conserva la Zero 2 W como SBC de destino». Por decisión de Mateo se cambió solo esa frase por «La Raspberry Pi Zero W de este banco es la placa final del proyecto (decisión del equipo, 2026-11-30)»; el resto de la evidencia de Andrew no se tocó.

## Verificación

- `make -C linux clean all check` y `make -C tests check` aprobados en el PC de Mateo.
- Búsqueda repetida: lo que queda son menciones históricas, alternativas descartadas o afirmaciones ciertas para la Zero W (por ejemplo, «sin Ethernet» o «no se utiliza I²C»).

## Pendiente

- Medir el RSS y la CPU de la Fase C en la Zero W.

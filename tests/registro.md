# Registro de ejecuciones de desarrollo

Los ensayos offline no sustituyen las pruebas de integración física ni la revisión cruzada. La matriz mantiene sus estados hasta contar con evidencia verificada por el integrante asignado.

| Fecha | Prueba | Ejecuta | Resultado | Evidencia / limitación |
|---|---|---|---|---|
| 2026-11-26 | Ensayos host CRC, conversión, tramas y parser (parcial PU-01/02/03) | Codex bajo solicitud de Andrew | Aprobada (offline) | `make -C tests check`: 16 alteraciones de bit del vector CRC; 65536 conversiones comparadas contra fórmulas; vectores ENV/STA/SYS/BTN/ACK; tamaño 64 bytes, recuperación y 100000 bytes pseudoaleatorios. La revisión formal de Juan Fernando sigue pendiente. |
| 2026-11-26 | Máquina de botón y LED (PU-10 parcial, PI-13 lógica) | Codex, host | Aprobada (offline) | `make -C tests check`: rebote <50 ms, pulsación corta/9 s/10 s, 5 envíos, ACK, rearme, prioridades y rollover de reloj. ASan/UBSan en ambos tests C sin hallazgos, con detección de fugas deshabilitada por incompatibilidad del entorno; no sustituye Valgrind ni pruebas físicas. |
| 2026-11-26 | UART simulada, probe de laboratorio (no PU-04/05/06 de envmond) | Codex, host x86-64 | Aprobada (offline) | `make -C linux check`: 7 pruebas PTY; validación 115200 8N1, loopback aislado, SYS, ACK opt-in, trama malformada/CRC, desbordamiento secuencia, desconexión, ausencia de ENV, protección de consola y restauración termios. No se abrió UART física. |
| 2026-11-26 | Compilación ARM (ambas Nucleo, 6 targets; PS-11 preliminar) | Codex | Aprobada (offline) | PlatformIO 6.1.18 / ststm32 19.5.0 / STM32CubeL4 1.18.1 / GCC ARM 7.2.1: seis SUCCESS, ELF ARM y símbolo fuerte SysTick_Handler (T) en todos. Tamaños abajo; sin flashear. |
| 2026-11-26 | Compilación/ejecución Linux en Milk-V | Codex | Pendiente (placa) | Probe compilado y ensayado x86-64; compilador cruzado RISC-V no disponible. Compilación nativa en Debian de Milk-V documentada; kernel/DT/pinmux/UART2 pendientes. |

### Compilación ARM: tamaños y variantes (desarrollo)

Valores en bytes de `arm-none-eabi-size` (text+data, data+bss incluyendo 4 KiB de stack y reserva de heap); no medición del consumo dinámico. El vector se incluye en el ELF; verificar también tamaño de imagen al flashear.

| Target | Flash text+data | RAM reservada data+bss | Resultado de build |
|---|---:|---:|---|
| nucleo_l432kc | 15300 | 5280 | SUCCESS |
| nucleo_l412kb | 15060 | 5280 | SUCCESS |
| nucleo_l432kc_synthetic | 13396 | 5272 | SUCCESS |
| nucleo_l412kb_synthetic | 13156 | 5272 | SUCCESS |
| nucleo_l432kc_watchdog_test | 15428 | 5288 | SUCCESS |
| nucleo_l412kb_watchdog_test | 15188 | 5288 | SUCCESS |

Las dos versiones normales quedan bajo RNF-13 en inspección de tamaño preliminar. Ninguna prueba de matriz se marca aprobada hasta revisión cruzada.

## Migración a DHT11 — firmware v0.3.0

La tabla anterior corresponde al firmware anterior v0.2.0 (SHT31), no al DHT11.

| Fecha | Prueba | Resultado | Evidencia / limitación |
|---|---|---|---|
| 2026-11-26 | Decodificación DHT11 y regresión firmware/UART | Aprobada (host) | `make -C tests check`: cuatro ejecutables; vectores DHT11 V1.3 con temperatura positiva/negativa, checksum aditivo (incluida reducción módulo 256), formato y rango, clasificación de anchos de pulso y vectores de tramas UART; regresión de protocolo/control. La temporización eléctrica no se probó. |
| 2026-11-26 | Compatibilidad con parser real de Mateo | Aprobada (host) | `tests/test_dht11_parser_compat`: DHT11 → centésimas → encuadre UART → parser de envmond (main tras PR #5); tramas válidas, fallas 1/2/3 y STA (contador/versión) aceptadas. No es una prueba de envmond completo. Suite CMocka del parser no ejecutada aquí por falta de cmocka.h. |
| 2026-11-26 | Probe UART — regresión PTY | Aprobada (host) | `make -C linux check`: siete pruebas, sin acceder a UART física. |
| 2026-11-26 | Compilación y enlace ARM directo (6 variantes) | Aprobada (offline) | GCC ARM 7.2.1, HAL STM32CubeL4 1.18.1, startup oficial y scripts de enlace del repositorio, `-Wall -Wextra -Werror`; imágenes ELF/BIN para normal, sintético y watchdog en ambas placas. No se flashearon. |
| 2026-11-26 | Compilación PlatformIO (6 variantes) | Aprobada (offline) | PlatformIO 6.1.18 / ststm32 19.5.0 / CubeL4 1.18.1 / GCC ARM 7.2.1: seis SUCCESS. Verificados vectores MSP, SysTick y USART1, sin símbolos HAL_I2C; decodificador DHT11 enlazado en real/watchdog y no en sintético. Sin flashear. |

### DHT11 v0.3.0: tamaños de imágenes PlatformIO

| Target | BIN (bytes) | RAM reservada (bytes, incl. stack/heap) |
|---|---:|---:|
| nucleo_l432kc | 12616 | 5192 |
| nucleo_l412kb | 12808 | 5192 |
| nucleo_l432kc_synthetic | 11944 | 5176 |
| nucleo_l412kb_synthetic | 12136 | 5176 |
| nucleo_l432kc_watchdog_test | 12760 | 5192 |
| nucleo_l412kb_watchdog_test | 12936 | 5192 |

No se afirma uso dinámico de RAM ni funcionamiento eléctrico. Ambos targets normales quedan bajo el límite RNF-13 en inspección estática.

## Formato de evidencia para clase

Copiar una fila por sesión, guardar logs/fotos/capturas de analizador lógico junto a la evidencia del equipo y enlazarla. Identificar placa, revisión, commit, entorno, versión del binario, cableado y condiciones de ensayo.

| ID | Fecha | Commit y target | Equipo / instrumento | Ejecuta / verifica | Criterio y medición | Resultado | Evidencia |
|---|---|---|---|---|---|---|---|
| PU-04 | 2026-11-26 (22:33, UTC−5) | `6a88f34` (cabeza del PR #5), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | `make -C linux test`: 6 pruebas `pu04_*` en PASSED (de 19 de `test_parser`); `make -C linux valgrind`: 0 errores, sin fugas | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #5](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/5#pullrequestreview-6083096061), con capturas de la ejecución |
| PU-05 | 2026-11-26 (22:33, UTC−5) | `6a88f34` (cabeza del PR #5), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 9 pruebas `pu05_*` en PASSED (incluidas 10 000 tramas y bytes aleatorios); Valgrind: 0 errores, sin fugas | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #5](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/5#pullrequestreview-6083096061), con capturas de la ejecución |
| PU-06 | 2026-11-26 (22:33, UTC−5) | `6a88f34` (cabeza del PR #5), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 4 pruebas `pu06_*` en PASSED (huecos, desbordamiento, reinicio con STA, retroceso sin STA); Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #5](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/5#pullrequestreview-6083096061), con capturas de la ejecución |
| PU-07 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 8 pruebas `pu07_*` en PASSED (de 22 de `test_config`), con fallas inyectadas antes y después del `rename`; Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-09 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 8 pruebas `pu09_*` en PASSED (de 12 de `test_logger`), incluida `pu09_serie_contra_referencia`; Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-11 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 4 pruebas `pu11_*` en PASSED (8 días con retención 7, cambio de día y de mes); Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-12 | 2026-11-29 (11:30, UTC−5) | `ab4a9a1` (cabeza del PR #10), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 5 pruebas `pu12_*` en PASSED (`test_reset`), con corte en cada paso; Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #10](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/10#pullrequestreview-6103758968), con capturas de la ejecución |
| PU-13 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 13 pruebas `pu13_*` en PASSED (de 17 de `test_alarm`): 4 no activan y 5 sí, histéresis; Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-14 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 11 pruebas `pu14_*` en PASSED (campos vacíos, rango, mín ≥ máx, contraseña, caracteres); Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-15 | 2026-11-29 (11:12, UTC−5) | `53376fa` (cabeza del PR #9), host | PC de Juan Fernando (host x86-64), CMocka y Valgrind | Implementa Mateo / verifica Juan Fernando | 3 pruebas `pu15_*` en PASSED (formato del hash, verificación, archivo sin contraseña en claro); Valgrind: 0 errores | Aprobada (host) | [Revisión APPROVED de juanfermc31 en el PR #9](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/9#pullrequestreview-6103692311), con capturas de la ejecución |
| PU-08 | 2026-11-29 (19:52, UTC−5) | `241a600` (`main`), host | PC de Mateo (Debian 13, x86-64), GCC 14.2, CMocka 1.1.7 y Valgrind 3.24 | Implementa Juan Fernando / verifica Mateo | Ejecución: 2/2 pruebas en PASSED; Valgrind: 0 errores, sin fugas. **Hallazgos frente al criterio:** (1) las copias de `/proc/stat`, `/proc/meminfo`, `/proc/net/dev` y `/proc/net/tcp` son datos sintéticos escritos en la prueba, no tomados de la placa; (2) el uso de CPU solo se comprueba con ≥ 0, sin un valor esperado. Memoria, RSS, descriptores, interfaces y puertos sí se comparan con valores esperados | En curso | [tests/evidencias/pu08-test.txt](evidencias/pu08-test.txt), [tests/evidencias/pu08-valgrind.txt](evidencias/pu08-valgrind.txt). Se aprueba cuando la prueba use copias de `/proc` de la Raspberry Pi Zero 2 W con valores esperados, también para la CPU, o cuando el equipo cambie el criterio |
| PI-01 | | | | | | Pendiente | |
| PI-02 | | | | | | Pendiente | |
| PI-03 | | | | | | Pendiente | |
| PI-04 | | | | | | Pendiente | |
| PI-05 | | | | | | Pendiente | |
| PI-06 | | | | | | Pendiente | |
| PI-12 | | | | | | Pendiente | |
| PI-13 | | | | | | Pendiente | |
| PI-16 | | | | | | Pendiente | |
| PU-01 | 2026-12-04 (07:45, UTC−5) | `HEAD` (`main`), host | PC Ubuntu x86-64, GCC y Unity | Implementa Andrew / verifica Juan Fernando | Suma módulo 256 DHT11: vector `53, 0, 24, 4 → 81` pasa y alterar byte sin ajustar checksum se rechaza (3 Tests, 0 Failures) | Aprobada (host) | Verificada por Juan Fernando; log Unity en `/tmp/pu01_test/evidencia_pu01.txt` |
| PU-02 | 2026-12-04 (07:49, UTC−5) | `HEAD` (`main`), host | PC Ubuntu x86-64, GCC y Unity | Implementa Andrew / verifica Juan Fernando | Decodificación DHT11 a centésimas (`2440`/`5300`), signo negativo, fracción, límites V1.3 y formato inválido (3 Tests, 0 Failures) | Aprobada (host) | Verificada por Juan Fernando; log Unity en `/tmp/pu02_test/evidencia_pu02.txt` |
| PU-03 | 2026-12-04 (07:55, UTC−5) | `HEAD` (`main`), host | PC Ubuntu x86-64, GCC y Unity | Implementa Andrew / verifica Juan Fernando | Generación byte a byte de tramas `ENV` y `STA` con checksum, negativos y campos vacíos (3 Tests, 0 Failures) | Aprobada (host) | Verificada por Juan Fernando; log Unity en `tests/evidencias/pu03.txt` |
| PB-01 | 2026-12-04 (12:19, UTC−5) | `HEAD` (`main`), bring-up | Interfaz web, navegador y hardware | Implementa Andrew + Mateo / verifica Juan Fernando | Arranque sin configuración: LED verde a 1 Hz, redirección al formulario y umbrales 18–22 °C / 35–50 % HR sugeridos y editables | Aprobada | Verificada por Juan Fernando; evidencia en [tests/evidencias/multimedia.md](evidencias/multimedia.md) |
| PB-02 | 2026-12-04 (12:19, UTC−5) | `HEAD` (`main`), bring-up | Navegador y terminal (`ls`) | Implementa Mateo / verifica Juan Fernando | Datos inválidos rechazados con mensaje junto al campo sin crear `/etc/envmon/config` | Aprobada | Verificada por Juan Fernando; evidencia en [tests/evidencias/multimedia.md](evidencias/multimedia.md) |
| PB-03 | 2026-12-04 (12:19, UTC−5) | `HEAD` (`main`), bring-up | Navegador, cronómetro y hardware | Implementa Andrew + Mateo / verifica Juan Fernando | Configuración completa: pasa a operación normal (LED verde fijo) en ≤ 5 s sin reiniciar y muestra medición actual | Aprobada | Verificada por Juan Fernando; evidencia en [tests/evidencias/multimedia.md](evidencias/multimedia.md) |
| PB-04 | 2026-12-04 (12:19, UTC−5) | `HEAD` (`main`), bring-up | Desconexión física (10 repeticiones) y hardware | Implementa Mateo / verifica Juan Fernando | Corte de energía durante el guardado (10 repeticiones): arranque posterior en estado coherente | Aprobada | Verificada por Juan Fernando; evidencia en [tests/evidencias/multimedia.md](evidencias/multimedia.md) |

## Criterio vigente de PU-08 — nota del 2026-12-01

La placa de referencia para las capturas de `/proc` es la **Raspberry Pi Zero W Rev 1.1**, conforme a D9 y a la [matriz](../docs/matriz-verificacion.md). La fila anterior se conserva como evidencia fechada. PU-08 sigue en curso. Faltan capturas de la placa incorporadas como casos reproducibles y un valor esperado de CPU. El contraste en vivo de la Fase C no sustituye esos casos unitarios.

## Despliegue de la Fase C — 2026-12-01

Ejecución de desarrollo en `4bbc2a2` sobre la Raspberry Pi Zero W y la NUCLEO-L432KC con DHT11 real. Los estados formales siguen en la matriz. [Mediciones, límites y huellas](evidencias/fase-c-zero-w-2026-12-01.md)

| Fecha | Prueba | Ejecuta | Resultado | Evidencia / limitación |
|---|---|---|---|---|
| 2026-12-01 | Compilación ARMv6, UART y revisión de flash | Andrew con Codex | Compilación y 7 PTY correctas. UART con incidencia | 6 ENV válidas y 2 STA en el sondeo, una trama inválida sin saltos. Flash equivalente al firmware corregido. |
| 2026-12-01 | PB-01/02/03, PI-08, PI-14 | Andrew con Codex | Flujo de web y datos comprobado | Chrome y API, formulario válido e inválido, dashboard, historial CSV y ajustes. Pendientes los criterios físicos o de duración que exceden ese ensayo. |
| 2026-12-01 | PI-09, PI-10, PI-15, PS-10 | Andrew con Codex | Evidencia parcial | Alarma y recuperación por cambios de umbral. Diagnóstico con diferencias en IPv6 y descriptores. Servicio aislado de Internet y Chrome sin recursos externos. Quedan pendientes LED físico y celular. |
| 2026-12-01 | PI-07 y PS-09 | Andrew con Codex | Reinicio, persistencia y límites de recursos comprobados en el ensayo | HTTP recuperado en 1,950 s tras SIGKILL, CSV preservado tras el arranque. Una hora con CPU media de 0,624 %, RSS máximo de 2.188 KiB, cero errores UART o pérdidas y un incremento del contador DHT11. |


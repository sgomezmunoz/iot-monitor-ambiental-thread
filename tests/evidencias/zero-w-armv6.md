# Banco Raspberry Pi Zero W ARMv6

Ensayos de desarrollo del 27 al 29 de noviembre de 2026. El banco usó Raspberry Pi Zero W Rev 1.1 con Raspberry Pi OS 13 de 32 bits, kernel `6.18.50+rpt-rpi-v6`, GCC 14.2.0 y NUCLEO-L432KC. La Raspberry Pi Zero W de este banco es la placa final del proyecto (decisión del equipo, 2026-11-30). [Cableado](../../hardware/README.md) · [Arranque y PL011](../../linux/README.md#6-servicio-envmond-compilación-pruebas-e-instalación)

## Revisiones probadas

| Revisión | Qué se ejecutó |
|---|---|
| `131498e` | Primera auditoría de arranque, compilación ARMv6, probe, 7 PTY, cuatro ejecutables C y 19 casos de parser. Falló la compilación de métricas por `%lu` con `uint64_t *`. Una copia temporal con `SCNu64` pasó los 21 casos de parser y métricas. |
| `dab5f90` | Corrección de métricas. Una sonda conservó valores superiores a 32 bits. Pasaron 94 casos CMocka, 7 PTY y la integración simulada de la Fase B, 28/28 nativa y 38/38 bajo Memcheck. Las pruebas unitarias bajo Memcheck se completaron en varias ejecuciones después de límites de tiempo en dos suites. La corrida virtual de 180 s pasó, con el error de checksum inyectado por el simulador. |
| `ef7462e` | Fase B de `envmond 0.2.0` con corrección del reset. Base de las pruebas históricas físicas, systemd, recursos y Valgrind. La integración nativa de esa revisión pasó 95 casos CMocka, 7 PTY, cuatro ejecutables C, 28/28 verificaciones simuladas y 38/38 bajo Memcheck. |
| `9a4b829` | Fuentes de la NUCLEO para el banco sintético `0.3.90`, firmware normal `0.3.0` y diagnóstico de watchdog `0.3.91`. |
| `1e70db5` y corrección local de décimas de HR | DHT11 físico y firmware normal `0.3.0`. El binario grabado con la corrección tuvo SHA-256 `52a1083770a7756100008d63a09623e60d98d7dc96d01c11536b4fd8fedb27e6`. En este ensayo Linux siguió usando `ef7462e`. |

El diseño de la Fase C, incorporado en `main` `241a600`, añade CivetWeb, HTTP, hilos, métricas en el daemon y capacidades nuevas en la unidad de sistema. Las corridas largas, la instalación de sistema en la placa y los ensayos físicos que siguen corresponden a las revisiones de la tabla. La regresión de la rama integrada se registra al final.

## Enlace, firmware y reset

| Ensayo | Resultado de desarrollo |
|---|---|
| Arranque y PL011 | El acceso inicial por red y la UART dedicada requirieron diagnóstico. En la Zero W se respaldó la configuración de arranque, se pasó PL011 a GPIO14/15 y se conservó `tty1`. Volvió SSH tras el reinicio. El loopback físico devolvió 3/3 tramas. |
| NUCLEO sintética y `uart_probe` | El primer intento de 30 s tuvo una trama inválida aunque el probe salió con código 0. La repetición de 30 s pasó. En 600 s llegaron 601 ENV consecutivas y 60 STA, con cero errores. SWD confirmó que el STM32 recibió `SYS,1`. El probe envió 557 latidos en esa ventana y cumplió el umbral de desarrollo del 90 %. |
| Latido y alarmas en Fase B | En operación normal se observaron intervalos de 1.001–1.002 ms entre latidos en el STM32. Las alarmas sintéticas de temperatura y humedad emitieron `SYS,2`. Con una pausa del daemon de 8 s, LD3 bajó 5.079 ms después del último SYS y se recuperó al reanudarlo. El patrón del pin rojo se observó por SWD. El banco carecía de un LED rojo externo. |
| Factory reset bloqueado | En `dab5f90`, un borrado bloqueado dejó el plazo de `poll` en 0 ms tras vencer `SYS,3` y usó 99,7 % de un núcleo. En `ef7462e` pasó la regresión 14/14 y se midieron cero ticks de CPU durante la espera. Se comprobó recuperación al restituir permisos con el mismo PID y tras `SIGKILL`, con `SYS,0` como primer latido del proceso nuevo. |
| Factory reset físico | La primera ventana de intervención terminó sin `BTN,RST`. En la repetición por PA12/D2, el nivel bajo duró 30,093 s y se disparó el reset a los 10,1 s. Se capturó `BTN,RST → ACK,RST → SYS,3 → SYS,0` y se verificó el borrado de configuración e histórico de prueba y el retiro del marcador con el mismo PID. |
| Watchdog y diagnóstico sin sensor | `0.3.91` volvió a emitir STA con causa 2 tras el bloqueo programado. El firmware normal sin DHT11 emitió 7 ENV de estado 1, con campos vacíos. ST-LINK verificó la restauración del sintético para esa fase de banco. |

## Daemon, persistencia y recursos

| Ensayo sobre `ef7462e` | Resultado de desarrollo |
|---|---|
| Banco sintético físico de 30 min | Se aceptaron 1.982 tramas y se guardaron 1.802 ENV en 31 filas. Hubo un error de trama y una pérdida por secuencia. El criterio estricto de cero errores falló. Se observaron CPU media de 0,136 % y RSS de 1.548 KiB. |
| Repetición física instrumentada de 30 min | 66.879 bytes, 1.983 tramas aceptadas (1.803 ENV, 180 STA), sin errores ni pérdidas. El replay de los bytes coincidió con el daemon. El control con una ENV truncada detectó el error y el salto. Los contadores PL011 se mantuvieron. La incidencia previa quedó sin reproducir. |
| Memcheck con UART virtual de 30 min | 4/4 comprobaciones, 1.803 latidos, cero errores y memoria liberada. Se aceptaron 680 tramas y se contaron 10 errores de checksum introducidos por el simulador. |
| Una hora con UART física sintética | 3.600,004 s, 720 muestras del mismo PID, CPU media de 0,1372 % y RSS máximo de 1.548 KiB. Se aceptaron 3.967 tramas, sin errores ni pérdidas, y se guardaron 3.606 ENV en 61 filas. |
| systemd de usuario y raíz privada | Se verificaron el empaquetado, sysusers, tmpfiles y la habilitación fuera de línea. La unidad de usuario reinició tras `SIGKILL`, reabrió el PTY en 1.537 ms, conservó el prefijo del CSV y agregó cinco lecturas. |
| Unidad de sistema de la Fase B | Se instaló con rutas de banco exclusivas. Arrancó automáticamente tras reiniciar la Pi, conservó el CSV y agregó 33 lecturas. Tras `SIGKILL` reabrió PL011 en 2.792 ms, conservó el histórico y agregó otras 21 lecturas. Se comprobó `ProtectSystem=strict` y el acceso de escritura en las rutas de banco. La unidad quedó inactiva y deshabilitada y PL011 libre. |

## DHT11 físico

- Inicialmente PA9/TX de la NUCLEO, GPIO15/RX de la Pi y PB5 leían bajo. Tras corregir el cableado, la revisión previa del decoder aceptó 6 de 64 lecturas y rechazó 58 con estado 3. SWD capturó `34 06 1a 08 5c` en hexadecimal. Esa trama tiene checksum correcto. El decoder previo rechazaba la fracción de HR `06` y el corregido conserva **26,8 °C y 52,6 % HR** en centésimas UART. [Manual ASAIR de diciembre de 2022](https://www.aosong.com/userfiles/files/media/DHT11%E6%B8%A9%E6%B9%BF%E5%BA%A6%E4%BC%A0%E6%84%9F%E5%99%A8%E8%AF%B4%E6%98%8E%E4%B9%A6%EF%BC%88%E4%B8%AD%EF%BC%89%20A0-1208.pdf)
- Con el firmware corregido, el probe pasó 190 s con **63/63 ENV válidas**, secuencias 1–63, 19 STA y cero errores UART o saltos. Cadencia mediana de 2,995 s.
- Con `envmond`, la corrida de 30 min guardó **599/601 ENV (99,67 %)** en 31 filas. Hubo dos adquisiciones de estado 1 (seq 140 y 561), cero errores UART o pérdidas, CPU media de 0,129 % y RSS máximo de 1.548 KiB. Los contadores de error de PL011 se mantuvieron. En la prueba se usaron rutas de configuración e histórico propias para datos reales.
- La corrida dentro de rango emitió `SYS,1`. Con máximos de 25 °C y 47 % HR, en dos ejecuciones reales se observó `SYS,2` tras la quinta lectura consecutiva fuera de rango, a 208 ms y 44 ms respectivamente.
- Se observó respuesta a la variación local, de una base de 27,0 °C y 49,6–50,3 % HR a picos de 30,0 °C y 74,6 % HR. Una ENV se rechazó con estado 3. En frío se recibieron 10 ENV de estado 1 con el sensor ausente y 11 ENV válidas al reconectarlo. Cada arranque tuvo una trama de encuadre inválido con un byte NUL después de `$`. La NUCLEO quedó con el firmware normal corregido y el sensor conectado.

## Evidencia conservada

Los archivos completos de banco se preservan en el almacenamiento local de evidencias, con históricos sintéticos y reales independientes. El resumen y la huella del archivo permiten identificar cada conjunto.

| Archivo de banco | SHA-256 |
|---|---|
| `valgrind-1800.tar.gz` | `bc94026e55802f2ce502209538db01ac81c618d7336671c7ebcea25af93b6a04` |
| `recursos-3600.tar.gz` | `457db4ab847f82cfa4e8c0b54198874c28c11ec64b786349e5e819913103751d` |
| `uart-fisica-1800.tar.gz` | `25e2fd1ff19689b7f69a028545521c64ac95223385a9a8af322f07892cbc25b2` |
| `systemd-sistema.tar.gz` | `6e7720499d7e850d49295927ef0c18dae511fff4a6265bc33bbb053f0576a422` |
| `dht11-probe-190s.tar.gz` | `73fea44985c864d29a3af13eeb5a201192fad22812186e11ce25de4901b10d2e` |
| `envmond-dht11-real.tar.gz` | `67c46106279b34cb44237735f4ae6aa1d6995c0cf87e1904f7eb6192e84b2845` |
| `variacion-dht11.tar.gz` | `d644e35769b8967e4aaffc64aa989fe3b574703cca47d3c061a6e25f962b5229` |
| `dht11-intervenciones-frias.tar.gz` | `4fce09144cfb140cb1bfe38b895fcb55d57d601ebc0bd70f373864f9fad4e029` |

Quedan fuera del alcance de estas mediciones la exactitud con instrumento patrón, la recuperación en caliente con uptime continuo, el corte eléctrico durante el reset, la corrida de 24 h y la puesta en servicio de la Fase C con hardware. Estos ensayos son de desarrollo. [Matriz formal](../../docs/matriz-verificacion.md)

## Regresión de la rama integrada

Código `c8da002` sobre `241a600`. Las pruebas Linux usaron Raspberry Pi Zero W ARMv6, UART virtual y directorios privados. Se recompiló el firmware normal en PlatformIO.

| Comprobación | Resultado |
|---|---|
| `make -C tests check CC=gcc` | 4 ejecutables aprobados (protocolo, control, DHT11 y compatibilidad DHT11 → parser). |
| `make -C linux clean all check CC=gcc` | Compilación correcta de la Fase C. `envmond` ELF32 ARM EABI5, ARMv6, hard-float. 7 pruebas PTY aprobadas. |
| `make -C linux tests/test_metrics test_servicio CC=gcc` y ejecución de `linux/tests/test_metrics` | 14/14 servicio, incluida la regresión del plazo del reset. 2/2 métricas, con fixture y lectura de `/proc`. CMocka se usó desde una extracción privada. |
| `make -C linux integracion CC=gcc` | **83/83** comprobaciones con STM32 simulado, incluidos los casos HTTP y JSON de Mateo. |
| `pio run -d firmware -e nucleo_l432kc` | Compilación aprobada, 12.224 B de flash y 580 B de RAM estática. El `firmware.bin` tiene el mismo SHA-256 que el grabado para el banco DHT11. |

El daemon integrado se probó en UART virtual. La evidencia física de arriba corresponde a la Fase B. [Extracto de regresión](zero-w-armv6-regresion.txt)

# Registro de asistencia IA #25 — DHT11 real en Zero W y NUCLEO-L432KC

Fecha 2026-11-29. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Revisión y banco

Se consultaron las sesiones [#22](22-chatgpt-codex-uart-nucleo-l432kc.md), [#23](23-chatgpt-codex-envmond-banco-sintetico.md) y [#24](24-chatgpt-codex-envmond-validacion-autonoma.md). El firmware normal de partida corresponde al commit `1e70db589deb6ef9508c917bb224b649676106ec` de `validacion/envmond-zero-w-armv6`. Se recompiló el target `nucleo_l432kc` con PlatformIO Core 6.2.0, plataforma ST STM32 19.5.0 y `-Werror`. La versión reportada por STA es `0.3.0`. Los binarios de la Pi, `envmond 0.2.0` y `uart_probe`, corresponden a `ef7462e`, con fuentes Linux equivalentes en el HEAD de validación. SSH por `nombre local de la Pi` usó la clave de host conocida. PL011 quedó en `/dev/serial0 → /dev/ttyAMA0`.

El DHT11 usa DATA en PB5/D11, alimentación de 3,3 V y masa común. El firmware libera DATA en drenador abierto, requiere pull-up externo y consulta cada 3 s. El enlace UART usa PA9/D1 hacia GPIO15 de la Pi y PA10/D0 desde GPIO14. [Pinout UM1956 de ST](https://www.st.com/resource/en/user_manual/um1956-stm32-nucleo32-boards-mb1180-stmicroelectronics.pdf)

## Incidencias y regresión

- **FAIL, cableado inicial.** PL011 abrió a 115200 8N1 y transmitió latidos, pero al inicio GPIO15/RX y PA9/TX leían bajo y la Pi carecía de tramas. Por SWD, PB5 estaba bajo con la salida de drenador abierto liberada. El MCU seguía ejecutando y acumuló 24 intentos de sensor fallidos hasta el final de la primera ventana SWD, todos con estado 1 en las muestras. Andrew corrigió primero DATA a D11 y luego el enlace UART de retorno. Se verificó `SYS,1` recibido por el STM32, GPIO15 volvió a alto y llegaron STA y ENV a la Pi. La primera traza de 190 s solo recibió dos ENV de estado 3 al final y una trama inválida.
- **FAIL, decoder original.** Con el cableado corregido, en 190 s se recibieron 64 ENV consecutivas y 19 STA de `0.3.0`. Se aceptaron 6 ENV (9,375 %) y se rechazaron 58 con estado 3. Cadencia de 2.991/2.994/2.996 ms (mín/mediana/máx), sin saltos ni errores UART. Los cinco bytes capturados con un breakpoint de hardware al entrar a `env_dht11_decode` fueron `34 06 1a 08 5c`, `34 05 1a 08 5b` y `34 00 1a 09 57` en hexadecimal. Los dos primeros cumplen el checksum aditivo y el decoder los rechazaba por el byte fraccional de HR. El tercero sí decodificó a 26,9 °C y 52 % HR. Se retiró el breakpoint y el MCU volvió a ejecutar.
- **PASS, corrección del decoder.** El manual ASAIR de diciembre de 2022 documenta el byte fraccional de HR. Se admitieron décimas de 0 a 9, conservando el checksum, el rango de HR 5–95 %, los límites de temperatura y el formato UART. El vector físico `34 06 1a 08 5c` falló contra el código anterior y aprobó tras la corrección como 26,8 °C y 52,6 % HR. `make -C tests check CC=gcc` aprobó los cuatro ejecutables en ARMv6. La prueba de compatibilidad confirma que el parser Linux conserva las décimas. La corrección permanece local sobre `1e70db5`, con SHA-256 del binario grabado `52a1083770a7756100008d63a09623e60d98d7dc96d01c11536b4fd8fedb27e6`. ST-LINK verificó el binario normal antes y después de la corrección. [Manual DHT11 de Aosong, §5.2](https://www.aosong.com/userfiles/files/media/DHT11%E6%B8%A9%E6%B9%BF%E5%BA%A6%E4%BC%A0%E6%84%9F%E5%99%A8%E8%AF%B4%E6%98%8E%E4%B9%A6%EF%BC%88%E4%B8%AD%EF%BC%89%20A0-1208.pdf)

## Validación por uart_probe

**PASS.** Con el firmware normal corregido, `uart_probe` capturó 190 s y aceptó 63/63 ENV de estado 0 (100 %), secuencias 1–63, 19 STA de `0.3.0` y contador de errores del sensor 0 al inicio y al final. La cadencia fue 2.986/2.995/3.004 ms (mín/mediana/máx). Valores observados de 26,0 a 26,2 °C y de 51,3 a 52,2 % HR. No hubo saltos, tramas inválidas, cargas malformadas ni tipos desconocidos.

Evidencias en `C:/dev/7mo/Linux/evidencia-dht11-real-20261129-211540/`. Las tres capturas y sus trazas de UART están en `dht11-probe-190s.tar.gz`, SHA-256 `73fea44985c864d29a3af13eeb5a201192fad22812186e11ce25de4901b10d2e`. Los logs de ST-LINK, las fuentes y el parche están en la misma carpeta. Los resultados corresponden a mediciones de banco, con precisión referencial todavía pendiente.


## Integración real con envmond

**PASS, corrida de 30 min.** El mismo PID 1787 procesó 781 tramas (601 ENV, 180 STA) y escribió 599 lecturas válidas en 31 filas de CSV. El total y los extremos del CSV coincidieron con las tramas de entrada. Los umbrales de banco fueron 15–40 °C y 20–80 % HR. Las mediciones observadas estuvieron entre 26,0 y 27,4 °C y entre 48,7 y 70,5 % HR. El daemon envió 1.801 latidos `SYS,1`. Se obtuvieron cero errores UART de checksum y encuadre, cero tipos desconocidos y cero pérdidas de secuencia, tanto en el log del daemon como en la traza. Los contadores de error de PL011 no aumentaron.

Dos intentos (secuencias 140 y 561) llegaron como ENV de estado 1, con campos vacíos. STA pasó de 0 a 2 errores del sensor. La tasa de lecturas válidas fue **99,67 %**. El fallo ocurrió en la adquisición DHT11. El estado 1 engloba ausencia de respuesta, línea bloqueada y pulsos fuera de tiempo. La UART correcta en esas dos ENV permite separar la incidencia del transporte serie. Quedó sin identificar cuál condición de captura del DHT11 disparó el fallo intermitente. La cadencia entre secuencias contiguas fue 2.980,03/2.995,28/3.009,66 ms (mín/mediana/máx).

En 361 muestras del PID, la CPU media fue 0,129 % de un núcleo y el RSS y VmHWM máximos fueron 1.548 KiB. La UART se observó con strace. Los recursos son del proceso `envmond` bajo esa instrumentación. El histórico, los umbrales, los bytes y las muestras quedan en `envmond-dht11-real.tar.gz`, SHA-256 `67c46106279b34cb44237735f4ae6aa1d6995c0cf87e1904f7eb6192e84b2845`.

**PASS, alarmas con el sensor real.** En dos ejecuciones separadas, el caso de temperatura usó máximo 25 °C y observó 27,0 °C. El caso de humedad usó máximo 47 % y observó 50,1–50,6 % HR. El primer `SYS,2` llegó 208 ms después de la quinta ENV consecutiva fuera de rango en temperatura y 44 ms después de la quinta en humedad. En cada caso se aceptaron y guardaron 12 ENV válidas y se observaron 13 latidos normales y 24 de alarma.


## Variación ambiental

**PASS, respuesta observada con el DHT11 real.** Con `uart_probe` y el mismo firmware, Andrew acercó la mano al sensor sin tocarlo. La línea base tenía 27,0 °C y 49,6–50,3 % HR. Después de la indicación se observaron picos de 30,0 °C y 74,6 % HR. Tras retirar la mano, las últimas lecturas de temperatura bajaron hasta 29,5 °C. La captura completa tuvo 62 ENV válidas y una ENV de estado 3 (98,41 %), sin errores de UART ni saltos. El instante exacto de retirar la mano no se instrumentó. El resultado demuestra respuesta a una perturbación local. Evidencia en `variacion-dht11.tar.gz`, SHA-256 `d644e35769b8967e4aaffc64aa989fe3b574703cca47d3c061a6e25f962b5229`.

## Desconexión y reconexión en frío

**PASS.** Andrew desconectó y reconectó el DHT11 con ambas placas sin alimentación. La Raspberry se apagó mediante `systemctl poweroff` antes de cada cambio. Los identificadores de arranque de la Pi cambiaron en cada ciclo. En la primera captura, sin DHT11, se recibieron 10 ENV de estado 1 con campos vacíos y cuatro STA de `0.3.0`. Al reconectar se recibieron 11 ENV válidas, tres STA de `0.3.0` y ningún error del sensor. Las mediciones tras el arranque fueron 28,4–28,9 °C y 42,8–43,6 % HR.

En cada captura de arranque, la primera trama rechazada contenía un byte NUL entre `$` y `ENV`. La reproducción de los bytes detectó un error de encuadre en cada caso, en concordancia con `uart_probe`. Las secuencias posteriores no tuvieron saltos. El origen del NUL queda abierto. En la prueba de variación se observó una ENV de estado 3. Su trama binaria del sensor no se capturó y queda pendiente identificar el valor rechazado.

La prueba en frío acredita la detección de ausencia y la vuelta de lecturas después de arrancar. La recuperación en caliente con uptime continuo y la exactitud frente a un instrumento de referencia quedan pendientes.

## Cierre

`envmond.service` quedó instalado, inactivo y deshabilitado. Los procesos de banco cerraron y PL011 quedó libre. La NUCLEO quedó ejecutando el firmware normal `0.3.0` corregido con el DHT11 conectado. Los históricos reales se escribieron en subdirectorios `historico-real` de `/var/tmp/envmond-dht11-real.sgokasq0`. Las capturas de ausencia y reconexión se conservan en `dht11-intervenciones-frias.tar.gz`, acompañadas por el manifiesto `SHA256SUMS`. La verificación formal sigue pendiente.

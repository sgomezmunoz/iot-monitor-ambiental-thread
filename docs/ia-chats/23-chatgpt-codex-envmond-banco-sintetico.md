# Registro de asistencia IA #23 — Banco físico con envmond y STM32 sintético

Fecha 2026-11-29. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Alcance y aislamiento

La Pi Zero W Rev 1.1 y la NUCLEO-L432KC ya estaban conectadas por UART. Se verificó por SSH `/dev/serial0 → /dev/ttyAMA0`, consola `tty1` y la ausencia de `uart_probe` y de una instalación de envmond antes de comenzar. El firmware sintético `0.3.90` declara 21,50 °C y 45,00 % HR. Las lecturas viajan por el enlace físico y pertenecen al banco de pruebas.

Origen del ejecutable `ef7462e2d09e4af5d71d03ff4bf402222ac51e7a`, con la corrección del reintento de factory reset. Compilación nativa `make -C source/linux all tests/crear_config CC=gcc`, `-Werror` y ELF32 ARM EABI5. Se verificó el SHA-256 del archivo de fuentes transferido. Cada caso pasó rutas explícitas `--config-dir` y `--data-dir` independientes con el nombre de configuración `BANCO SINTETICO - SIN SENSOR` y un archivo de procedencia. Los scripts, logs y CSV se guardan en `C:\dev\7mo\Linux\evidencia-envmond-fisico`.

## Ensayos de desarrollo

| Ensayo | Estado | Evidencia |
|---|---|---|
| UART física y CSV durante 30 minutos | **Completado con incidencia UART** | 1.800,011 s en el mismo PID. 1.982 tramas aceptadas, checksum 0, error de trama 1, desconocidas 0, pérdidas por secuencia 1. Las 31 filas CSV agregan 1.802 ENV válidas con los valores del generador. Se preservó la incidencia y el criterio estricto de cero errores quedó sin cumplir. |
| CPU y RAM | **PASS de desarrollo** | 0,136 % medio de un núcleo, RSS y máximo de 1.548 KiB en 361 muestras del proceso. |
| Latido en operación normal | **PASS** | La STM32 procesó `SYS,1`. En 14 intervalos medidos en su reloj se observaron 1.001–1.002 ms. LD3/PB3 alto y D3/PB0 bajo en la traza de GPIO. |
| Alarma por temperatura | **PASS** | Máximo de 21 °C frente a lectura de 21,50 °C. La STM32 pasó de `SYS,1` a `SYS,2` en 5.008 ms medidos entre latidos observados. LD3 alto y D3 alternante. |
| Alarma por humedad | **PASS** | Máximo de 44 % HR frente a lectura de 45 %. `SYS,1 → SYS,2` en 5.008 ms entre latidos observados. LD3 alto y D3 alternante. |
| Pérdida y recuperación del latido | **PASS** | Pausa de ocho segundos por `SIGSTOP` y continuación con `SIGCONT` sobre el mismo PID de banco. Hueco de 8.374 ms entre latidos. LD3 bajo a los 5.079 ms del último SYS, D3 alternante y recuperación de LD3 al volver `SYS,1`. El cierre registró 35 tramas aceptadas y cero errores y pérdidas. |
| Entrada física de factory reset | **PENDIENTE** | Se armó un caso nuevo con configuración y un CSV sintético, y se solicitó el puente D2–GND. En 2.600 muestras SWD no se observó un accionamiento estable y envmond no registró `BTN,RST`. Se cerró el proceso de prueba y se conservaron los archivos. La intervención posterior pasó en el [registro #24](24-chatgpt-codex-envmond-validacion-autonoma.md). |
| Watchdog del STM32 y restauración | **PASS** | El diagnóstico `0.3.91` emitió `STA` de arranque y reinició con causa 2 a los 18.961 ms del arranque. Siguió enviando STA tras ese reinicio. ST-LINK verificó la restauración de `0.3.90` y por UART se recibieron su STA y 15 ENV sintéticas válidas. |
| Firmware normal sin DHT11 | **PASS** | Después de identificar `0.3.0`, se recibieron 7 ENV con estado 1 y campos de temperatura y humedad vacíos. Cero mediciones válidas en la ventana normal. |
| systemd transitorio de usuario | **PASS** | Con `Restart=always`, un `SIGKILL` al PID 5879 dio paso al PID 5903 en 1.671 ms. El nuevo proceso abrió la UART, aceptó 9 tramas con cero errores y dejó un CSV con 8 lecturas. Se detuvo la unidad al finalizar. |
| Instalación de sistema y arranque tras reinicio de la Pi | **PENDIENTE de autorización** | `make install DESTDIR=…` preparó la copia privada. El script validado sintácticamente crea una unidad temporal, una cuenta de banco y rutas exclusivas de configuración e histórico. Después del reinicio verifica la apertura de PL011 y retira la unidad. La sesión posterior completó la prueba de sistema. [Registro #24](24-chatgpt-codex-envmond-validacion-autonoma.md) |

La lectura SWD de `GPIOB_IDR` comprobó el nivel digital de D3 (PB0) y LD3 (PB3), y `GPIOB_ODR` comprobó el valor solicitado por el firmware. La NUCLEO no tenía LED rojo externo. La lectura de SRAM confirmó el estado de SYS y el tiempo del último mensaje aceptado sin detener el núcleo. [Referencia de registros GPIO de ST](https://www.st.com/resource/en/reference_manual/rm0394-stm32l41xxx42xxx43xxx44xxx45xxx46xxx-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)

El programa de banco `banco.py` recogió datos de `/proc/PID/stat` y `/proc/PID/status` cada cinco segundos. Los umbrales se configuraron antes de iniciar cada caso. La prueba de supervisor usó `systemd-run --user --property=Restart=always --property=RestartSec=1` y un `SIGKILL` dirigido al PID verificado de la unidad transitoria. [Política Restart de systemd](https://www.freedesktop.org/software/systemd/man/latest/systemd.service.html)

Evidencia principal en `continuo-resumen.json`, `continuo-evidencia/recursos.csv`, `continuo-evidencia/historico-sintetico/`, `temperatura-resumen-swd.json`, `humedad-resumen-swd.json`, `latido-resumen-swd.json`, `reset-cierre.txt`, `firmware-resumen.json`, `systemd-usuario.txt` y `estado-final-pi.txt`. Al cerrar, `envmond.service` y `envmond-sintetico.service` figuraban ausentes y la UART quedó libre.

## Verificación formal

Los ensayos de banco sustentan el enlace físico, consumo, persistencia, reinicio y pruebas del firmware según las evidencias detalladas. La matriz sigue a cargo de sus verificadores. Los umbrales se ajustan en archivos de prueba y el proceso se reinicia para cargarlos. Las mediciones ópticas de los LED, el sensor real, su calibración y la prueba de 24 horas requieren evidencias propias. [Matriz de verificación](../matriz-verificacion.md)

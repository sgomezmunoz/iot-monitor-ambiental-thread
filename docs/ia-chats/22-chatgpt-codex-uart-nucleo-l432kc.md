# Registro de asistencia IA #22 — UART física entre Zero W y NUCLEO-L432KC

Fecha 2026-11-29. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Hardware y compilaciones

Windows detectó una NUCLEO-L432KC como `NODE_L432KC` y un único ST-LINK v2-1 (`0483:374B`, puerto virtual COM9). El firmware se tomó del commit `9a4b829d7faf86ba080a3c1363c255426ec46f86` de `validacion/envmond-zero-w-armv6`. Se usaron PlatformIO Core 6.2.0, ststm32 19.5.0, STM32CubeL4 1.18.1 y GCC ARM 7.2.1 con `-Werror`. [Referencia de la NUCLEO](https://www.st.com/en/evaluation-tools/nucleo-l432kc.html)

| Variante | Compilación | Flash / RAM según PlatformIO | Grabación |
|---|---|---|---|
| `nucleo_l432kc_synthetic` | PASS | 11.536 B / 568 B | PASS. OpenOCD/ST-LINK verificó la flash y reinició el MCU. |
| `nucleo_l432kc` | PASS | 12.208 B / 580 B | Reservada para la prueba del DHT11. |

`pio run -d firmware -e nucleo_l432kc_synthetic -e nucleo_l432kc` y `pio run -d firmware -e nucleo_l432kc_synthetic -t upload`. Binarios, hashes, scripts y logs en `C:\dev\7mo\Linux\evidencia-uart-nucleo-l432kc`.

## Conexión y método

El cableado de 3,3 V usa la PL011 y USART1. Pi pin físico 8 (GPIO14/TX) a NUCLEO D0/PA10 (CN3.2), Pi pin físico 10 (GPIO15/RX) a NUCLEO D1/PA9 (CN3.1) y Pi pin físico 6 a NUCLEO GND (CN3.4). Cada placa tiene alimentación propia por USB. El puerto virtual COM9 pertenece al ST-LINK. [Mapa de la NUCLEO, UM1956](https://www.st.com/resource/en/user_manual/um1956-stm32-nucleo32-boards-mb1180-stmicroelectronics.pdf) · [Mapa UART de la Pi](https://www.raspberrypi.com/documentation/computers/configuration.html#primary-and-secondary-uarts)

La captura de desarrollo usa por SSH `./uart_probe --confirm-data-uart --sys-state 1 --duration SEGUNDOS /dev/serial0`. Se verifica el binario ARMv6, el alias a `/dev/ttyAMA0` y que la consola, getty y envmond estén fuera de la UART. El probe transmite `SYS,1`, valida XOR y formato al recibir, y cuenta discontinuidades de `ENV.seq`. No habilita ACK simulado. Las tramas recibidas quedan en el log con su tiempo relativo.

El SSH de Windows usó `ssh -o BatchMode=yes -o StrictHostKeyChecking=yes -o HostName=IP_ACTUAL_DE_BANCO -o HostKeyAlias=IDENTIDAD_DE_HOST_ANTERIOR envmon-rpi`. Así se conectó a la IP de la red actual con la clave de host ya conocida.

## Resultados de desarrollo

| Ventana | Resultado | ENV | STA | SYS TX | Tramas inválidas | Saltos ENV |
|---|---|---:|---:|---:|---:|---:|
| 30 s, primer intento | FAIL | 30 | 3 | 28 | 1 | 0 |
| 30 s, repetición sin recablear ni reprogramar | PASS | 30 | 3 | 28 | 0 | 0 |
| 600 s | PASS de desarrollo | 601 | 60 | 557 | 0 | 0 |

En ambos ensayos cortos el proceso salió con código 0. El veredicto del primero es FAIL por el contador agregado de tramas inválidas. `uart_probe` no conserva los bytes descartados, así que el contador no permite saber si fue un error XOR o de encuadre. Las ENV aceptadas contenían +21,50 °C, 45,00 % HR y estado 0, con `STA` de firmware `0.3.90` y contador de sensor en cero. En el reintento la secuencia pasó de 488 a 517 y el intervalo observado de ENV fue de 993 a 1.003 ms.

OpenOCD leyó por SWD `control.last_sys_ms`, `sys_state` y `sys_seen` en SRAM con el núcleo en estado `running`. Las direcciones y los desplazamientos se contrastaron con el ELF grabado. Durante el reintento, `last_sys_ms` pasó de `0x77e6b` a `0x78704`, con `sys_state=1` y `sys_seen=1`. Eso confirma que USART1 recibió y procesó el latido. El umbral de desarrollo para el conteo de SYS es el 90 % del número de segundos, siguiendo la comprobación de integración del repositorio. Se registran aparte el conteo y la cadencia observada. [Prueba de integración](../../linux/tests/integracion.sh#L94)

En los 600 s del probe llegaron 601 ENV consecutivas (secuencias 523–1123) con intervalos de 988–1.009 ms y 60 STA con tiempo de actividad creciente. Los contadores de sensor, tramas inválidas, formato, tipos desconocidos y saltos fueron cero. El proceso devolvió 0. La envoltura registró 601 s de reloj de pared incluyendo la preparación y la granularidad de un segundo de los sellos. Se verificó en Windows el SHA-256 del log que se copió desde la Pi.

Durante la ventana prolongada se midieron 12 intervalos consecutivos de SYS recibidos según el tick de la STM32. Mínimo 1.000 ms, máximo 1.101 ms, media 1.083 ms. El núcleo estuvo en `running` y el estado recibido fue 1. Otra muestra cerca del final confirmó que la STM32 seguía actualizando `last_sys_ms`. La cadencia fue más lenta que el segundo nominal. El probe comprueba el plazo en un lazo con `poll` de hasta 100 ms y rearma desde el instante del envío. Los 557 SYS representan el 92,8 % del nominal. El resultado confirma la recepción física del latido como prueba de desarrollo. [Lazo del probe](../../linux/uart_probe.c#L325)

Evidencias principales en `captura-30s.log`, `captura-30s-reintento.log`, `captura-600s.log`, `resumen-600s.json`, `sys-600s-cadencia.txt`, `sys-600s-final.txt` y `programacion.txt`.

## Siguiente prueba con el DHT11

1. Identificar revisión y tensión admitida por el sensor. Confirmar orden de terminales en el módulo. En un DHT11 desnudo de cuatro pines, mirar la rejilla con las patillas hacia abajo para identificar, de izquierda a derecha, VDD, DATA, NC y GND.
2. Con ambas placas apagadas, conservar los tres cables UART y conectar el DHT11. DATA a **D11/PB5 (CN3.14)**, GND al común y VDD a **3V3 (CN4.14)** si la variante admite 3,3 V. Si el sensor o módulo carece de pull-up, añadir 4,7 kΩ entre DATA y 3V3. Una variante que requiere otra alimentación necesita revisar niveles antes de conectarla. [Guía del firmware](../../firmware/README.md)
3. Programar solo el target `nucleo_l432kc` con `pio run -d firmware -e nucleo_l432kc -t upload`. El build normal ya está disponible. Capturar al menos 30 s y comprobar `STA` con versión `0.3.0`, `ENV` válidas cada 3 s, su secuencia y el latido. Para la verificación del sensor se requieren lecturas de referencia y evidencia del intervalo y de la recuperación al desconectarlo y reconectarlo.

## Alcance de verificación formal

Las capturas son evidencia de desarrollo. PI-03 también requiere medir la velocidad UART con analizador lógico y que Juan Fernando verifique el resultado. PI-04 requiere comprobar los LED y medir el plazo al retirar el latido. PI-02 y PI-05 pertenecen al ensayo con el sensor físico. Se conservó la matriz formal. [Matriz de verificación](../matriz-verificacion.md)

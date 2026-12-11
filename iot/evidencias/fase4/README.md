# Evidencia de la fase 4: red Thread desde el coordinador

Fecha: 2026-12-11. Coordinador C6 #1 (MAC 98:a3:16:98:0e:a4), gabinete C6 #2 y ventilador C6 #3 en la red `envmon` (canal 15, PAN `0xabcd`). Direcciones en [README §8](../../README.md#8-direcciones-de-los-nodos-ml-eid).

## Resultado

| Prueba | Resultado | Log |
|---|---|---|
| Coordinador en la red | ✅ `router`, ML-EID `fd4e:f649:6e94:4db7:360b:653:c04c:71dd` | Pi |
| Tres nodos en la misma partición | ✅ `ot router table`: 0x2800, 0xa400 (coordinador) y 0xc800 | Pi |
| `ot ping` al gabinete | ✅ 3/3, 12–27 ms | Pi |
| `ot ping` al ventilador | ✅ 3/3, 12–28 ms | Pi |
| `ot coap observe <gabinete> env/air` | ✅ 3 notificaciones cada 45 s (CON) | Pi |
| `ot coap put <ventilador> act/fan con 1` / `con 0` | ✅ respuestas `a1617601` / `a1617600` | Pi |

Notificaciones del gabinete (CBOR `{"t","h"}` en float16):

| Hora | Carga | Temperatura | Humedad |
|---|---|---|---|
| 01:44:25 | `a26174f94e2d6168f95406` | 24,70 °C | 64,38 %HR |
| 01:45:10 | `a26174f94e336168f95405` | 24,80 °C | 64,31 %HR |
| 01:45:55 | `a26174f94e336168f95405` | 24,80 °C | 64,31 %HR |

El encendido del LED (GPIO10 y RGB blanco) se confirma solo por la respuesta CoAP del nodo; no hay registro visual en estos logs.

## Archivos

| Archivo | Contenido |
|---|---|
| `fase4-coordinador-pi-2026-12-11.log` | **Evidencia principal.** Coordinador por USB en la Raspberry Pi Zero W (`/dev/ttyACM0`), ejecutado por SSH |
| `fase4-coordinador-pc-2026-12-11.log` | Misma prueba con el coordinador en el PC (`COM4`). El ventilador estaba desconectado: sus `put` y `ping` fallan |
| `fase4-ventilador-pc-2026-12-11.log` | Repetición desde el PC con el ventilador conectado: `ping` 3/3 a ambos nodos y `put` con respuesta |
| `fase4-intento-pi-reinicios-2026-12-11.log` | Primer intento en la Pi: el C6 #1 se reinicia cada 2–5 s y la CLI no responde (ver «Hallazgos») |
| `fase4.py` | Script para la Pi (pyserial). Abre con DTR alto y RTS bajo, reabre el puerto si se reenumera y reinicia el C6 una vez si el shell está mudo |
| `fase4.ps1`, `fase4-ventilador.ps1` | Mismas pruebas desde Windows (PowerShell, `System.IO.Ports`) |

Para repetir en la Pi: `ssh andw@<IP> 'python3 - 100' < fase4.py > fase4.log` (el argumento son los segundos de `observe`).

## Hallazgos

1. **Fuente de la Pi.** Con el cargador original, el C6 #1 se reenumeraba por USB cada 2–5 s (`usb 1-1: USB disconnect` en el kernel) y, tras un reinicio de la Pi, dejó de enumerarse. `vcgencmd get_throttled` daba `0x0`, así que la Pi no detectaba subtensión propia. En el PC el mismo C6 y el mismo cable funcionaban estables. Con otro cargador el puerto quedó estable (30 s sin desconexiones) y la prueba pasó. En la Zero W el puerto "USB" toma la corriente directamente de "PWR IN": la fuente tiene que alimentar también al C6.
2. **Shell mudo al arrancar con la Pi.** El C6 arrancó junto con la Pi sin nadie leyendo la consola y no respondía (README §9). `fase4.py` lo detecta y lo reinicia una vez con DTR=0 y RTS=0; después responde normalmente.
3. **`ieee802154_esp32: No pkt available`.** Aparecieron en el coordinador mientras el ventilador estaba apagado y había `put` sin respuesta (`coap receive response error 28: ResponseTimeout`). Con los tres nodos encendidos no aparecieron.

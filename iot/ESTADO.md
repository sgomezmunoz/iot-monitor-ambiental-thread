# Estado del proyecto IoT y cómo retomarlo

Última actualización: 2026-12-11. Este documento resume qué está hecho, qué falta y cómo seguir desde otro PC. La guía técnica completa está en [README.md](README.md). El plan de trabajo es «Plan de trabajo: extensión IoT del monitor ambiental con 3 ESP32-C6».

## Hecho

| Fase | Estado | Evidencia |
|---|---|---|
| 0. Repositorio | ✅ | Este repo parte de `anhenaobe/smart-environmental-monitoring-system` @ `4d9ac93` (commit `50c2294`) |
| 1. Todo por USB-Serial-JTAG | ✅ | Los tres roles usan `usb_console.conf` y `usb_console.overlay`; la guía dice «puerto USB» y `/dev/ttyACM0` |
| — Firmware `envmon_node` | ✅ | Reconstruido desde el Lab 4 (no existía `iot_envmon.zip`). Compila coordinador, gabinete, ventilador y simulado sin warnings |
| — Puente `tools/puente_iot.py` | ✅ | 39 pruebas (`python3 -m unittest discover -s iot/tools/tests -v`), incluida una de punta a punta contra `coordinador_sim.py` |
| 2. Compilar y flashear | ✅ | Las tres placas flasheadas. Gabinete: `envmon node ready: sensor: dht22`, `envmon stats` con 25,0 °C y 70,7 %HR sin fallos. Ventilador: `/act/fan`. Coordinador: `no resources` |
| 3. Red Thread | ✅ | Red `envmon`, canal 15, PAN `0xabcd`. Las tres placas tienen el dataset y vuelven solas a la red al reiniciar. ML-EID en README §8. Las tres juntas en la misma partición como routers (`ot router table`, [evidencia fase 4](evidencias/fase4/)) |
| 4. Red desde el coordinador | ✅ | Coordinador en la Pi: `ot ping` 3/3 al gabinete y al ventilador, `observe env/air` con 3 notificaciones (24,7–24,8 °C, 64 %HR) y `act/fan con 1`/`con 0` con respuesta `a1617601`/`a1617600`. [Logs y scripts](evidencias/fase4/) |

Defectos encontrados en placa y corregidos:

- **Abrir el puerto reiniciaba el C6** (pyserial pasa por DTR=0/RTS=1). El puente ahora abre con DTR alto y RTS bajo y luego baja DTR (`3426041`).
- **Un C6 que arranca sin host leyendo la consola deja el shell mudo** (la escritura da timeout). El puente lo detecta y reinicia el coordinador una vez (`971cb54`).
- **Umbral de notificación**: un cambio de exactamente 0,5 °C o 2 %HR ahora notifica (`f77ae3c`).
- **El C6 #1 se reiniciaba en bucle conectado a la Pi** (se reenumeraba por USB cada 2–5 s). Era la fuente de la Pi: el puerto "USB" de la Zero W toma la corriente de "PWR IN". Con otro cargador quedó estable ([hallazgos](evidencias/fase4/README.md#hallazgos)).

## Falta

1. **Fase 5: puente de punta a punta en la Pi.** `python3-serial` (3.5) ya está instalado y el usuario `andw` ya está en `dialout`. Luego:
   ```
   python3 iot/tools/puente_iot.py --puerto /dev/ttyACM0 \
     --gabinete fd4e:f649:6e94:4db7:b32b:ef20:79bb:cd94 \
     --ventilador fd4e:f649:6e94:4db7:d6c3:2c33:fa13:62b7 \
     --salida evidencia-fase5.log
   ```
   Después, las pruebas de falla de README §6.
2. **Fase 6: integración en envmond y la web.** Las tramas `NOD` y `ACT` (propuesta en README §7) entran a `docs/protocolo-uart.md` como v0.4; el formato lo deciden Samuel Gómez y Juan Fernando M. Después:
   - FIFO `/run/envmon/nodos` (el puente ya tiene `--fifo`) y un segundo `parser_t` en envmond.
   - `GET /api/estado` con `nodos` y `ventilador`; alarmas e historial del gabinete 2 (18–22 °C, 35–50 %HR).
   - Tarjeta del gabinete 2 en la web, unidad systemd del puente y pruebas del parser en `linux/tests/`.
3. **Fase 7: documentación y entrega.** README principal y `hardware/README.md` con la red de nodos; decisiones (gateway por USB en vez de Border Router, canal 15, ML-EID como dirección, regla del ventilador en el borde); evidencia de las fases 4 (hecha) y 5.
4. **Pendientes menores** de la verificación:
   - Race leve entre la cola de trabajo y el servidor CoAP en `env_air.c` (sin efecto observado).
   - `fan.c` acepta bytes extra después del mapa CBOR.
   - El coordinador registra `ieee802154_esp32: No pkt available` mientras hay `put` sin respuesta a un nodo apagado (sin efecto con los tres nodos encendidos).

## Retomar en otro PC

1. **Entorno:** Zephyr del curso (`west.yml` de `iot-systems-design-equipo`, SDK 1.0.1) y `west blobs fetch hal_espressif`. Desde `iot/firmware/envmon_node`, los comandos de README §2.
2. **Placas en WSL:** `usbipd bind --busid <id>` (como administrador, una vez) y `usbipd attach --wsl --auto-attach --busid <id>`. Cada placa se reconoce por `/dev/serial/by-id/*<MAC>*`. Si una placa no aparece en Windows, probá otro puerto USB: uno de los puertos del PC original no las reconocía.
3. **Dataset de la red:** no está en el repo porque contiene la clave de red. Para sumar o reemplazar un nodo: en el coordinador `ot dataset active -x`; en el nodo `ot dataset set active <hex>`, `ot ifconfig up` y `ot thread start`.
4. **Raspberry Pi:** el usuario es `andw` y se conecta por Wi-Fi. El PC tiene que estar en la **misma red Wi-Fi**. Si usás un celular, conectá el PC al hotspot por Wi-Fi y no por cable USB: el módem USB y el hotspot Wi-Fi quedan en subredes distintas que no se ven. La IP cambia según la red (el 2026-12-11 fue `10.254.251.57`): buscala en la lista de clientes del router o hotspot.
5. **Fuente de la Pi:** usá un cargador de 5 V y al menos 2 A con cable corto. Con una fuente débil el C6 #1 se reinicia en bucle. Si al arrancar la Pi el shell del coordinador no responde, `iot/evidencias/fase4/fase4.py` lo reinicia una vez (README §9).

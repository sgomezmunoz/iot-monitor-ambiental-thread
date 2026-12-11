# Red Thread de nodos ESP32-C6 (gabinete 2 y ventilador)

Extensión IoT del monitor ambiental. Tres ESP32-C6-DevKitC-1 forman una red Thread:

| Placa | Rol | Qué hace |
|---|---|---|
| ESP32-C6 #1 | Coordinador | Conectado por USB a la Raspberry Pi. Líder de la red; la Pi lo maneja por su shell OpenThread |
| ESP32-C6 #2 | Gabinete 2 | DHT22 en GPIO19. Publica `/env/air` (CoAP Observe, CBOR `{"t", "h"}`) |
| ESP32-C6 #3 | Ventilador | LED en GPIO10. Recurso `/act/fan` (CBOR `{"v": 0\|1}`) |

En la Pi, `tools/puente_iot.py` observa el gabinete 2 y emite tramas `NOD`. También decide el ventilador: lo enciende con HR > 80 % y lo apaga con HR < 77 %. La orden baja como un PUT CON al C6 #3 y su confirmación sale como trama `ACT`. El gabinete 1 (STM32 + DHT11 por UART) no cambia.

Contenido:

- `firmware/envmon_node/`: firmware Zephyr único para las tres placas, derivado del Lab 4 (`iot-systems-design-equipo/firmware/lab4_sensors`).
- `tools/puente_iot.py`: puente coordinador → envmond (Python 3 + `python3-serial`).
- `tools/coordinador_sim.py`: coordinador simulado sobre un pty, para probar el puente sin placas.
- `tools/tests/`: pruebas del puente (`python3 -m unittest discover -s iot/tools/tests -v`).

## 1. Solo el puerto USB-Serial-JTAG

Las tres C6 se usan **solo por el USB-C marcado "USB"**, el USB-Serial-JTAG nativo del chip. El puerto "UART" (puente USB-serie) no funciona en estas placas y no se usa para nada. Por el puerto USB pasan la alimentación, el flasheo y la consola con el shell de OpenThread. En Linux aparece como `/dev/ttyACM0`. En Windows es el COMx del dispositivo "USB JTAG/serial debug unit".

Por eso **los tres roles** se compilan con `usb_console.conf` y `usb_console.overlay`, que mueven la consola y el shell a `&usb_serial`. `usb_console.conf` agrega `CONFIG_BOOT_DELAY=1500`: el puerto se reenumera en cada reinicio, y así no se pierden los mensajes de arranque.

Desde WSL, cada placa se pasa con [usbipd-win](https://github.com/dorssel/usbipd-win), desde PowerShell como administrador:

```
usbipd list                        # buscar "USB JTAG/serial debug unit"
usbipd bind --busid <BUSID>        # una sola vez por placa
usbipd attach --wsl --busid <BUSID>
```

Como el puerto se reenumera al reiniciar o flashear, puede hacer falta repetir `attach`. `usbipd attach --wsl --auto-attach --busid <BUSID>` lo hace solo.

## 2. Compilar y flashear

### 2.1 Entorno

El entorno es el Zephyr del curso (`west.yml` de `iot-systems-design-equipo`, SDK 1.0.1) con los blobs de Espressif:

```
source ~/zephyrproject/.venv/bin/activate
export ZEPHYR_BASE=~/zephyrproject/zephyr
west blobs fetch hal_espressif      # una vez
cd iot/firmware/envmon_node
B="west build -p always -b esp32c6_devkitc/esp32c6/hpcore"
```

La placa de 16 MB usa `-DSNIPPET=espressif-flash-16M` en lugar de `espressif-flash-4M`.

### 2.2 C6 #1, coordinador (sin sensor; logs solo de error y advertencia)

```
$B -d build_coord . -- -DSNIPPET=espressif-flash-4M \
  -DEXTRA_CONF_FILE="usb_console.conf;roles/coordinator.conf" \
  -DEXTRA_DTC_OVERLAY_FILE="usb_console.overlay"
west flash -d build_coord --esp-device /dev/ttyACM0
```

### 2.3 C6 #2, gabinete 2 (DHT22 en GPIO19)

```
$B -d build_gab . -- -DSNIPPET=espressif-flash-4M \
  -DEXTRA_CONF_FILE="usb_console.conf" \
  -DEXTRA_DTC_OVERLAY_FILE="usb_console.overlay;sensors/dht22.overlay"
west flash -d build_gab --esp-device /dev/ttyACM0
```

Si no hay DHT22, se puede compilar con lecturas simuladas. Se agrega `roles/simulated.conf` a la conf extra y se quita `sensors/dht22.overlay`: `-DEXTRA_CONF_FILE="usb_console.conf;roles/simulated.conf"`. Las lecturas simuladas salen con `"s": 1`, el puente las marca con estado 4 y no se presentan como mediciones.

### 2.4 C6 #3, ventilador (LED en GPIO10)

```
$B -d build_fan . -- -DSNIPPET=espressif-flash-4M \
  -DEXTRA_CONF_FILE="usb_console.conf" \
  -DEXTRA_DTC_OVERLAY_FILE="usb_console.overlay;actuators/fan_led.overlay"
west flash -d build_fan --esp-device /dev/ttyACM0
```

Cada placa se flashea **sola**, conectada al laptop por su puerto USB. Si `west flash` no la encuentra, mantené BOOT (GPIO9) presionado al conectar el cable.

### 2.5 Consola

Abrí la consola con `screen /dev/ttyACM0 115200` o `west espressif monitor`; en USB nativo la velocidad no importa. Al arrancar, cada placa imprime:

```
envmon node ready: sensor: dht22, CoAP on UDP 5683: /env/air, Thread: ...
```

El coordinador dice `sensor: none ... no resources` y el ventilador `/act/fan`. En el C6 #2, `envmon stats` debe mostrar temperatura y humedad sin lecturas fallidas.

Comandos del grupo `envmon`:

| Comando | Qué hace |
|---|---|
| `envmon stats` | Última lectura, fallos y tiempo de lectura |
| `envmon reset` | Pone los contadores en cero |
| `envmon log on\|off` | Imprime cada lectura |
| `envmon inject <C> [<HR>]` | Pasa una lectura inventada por los controles |

`inject` sirve para probar los controles de plausibilidad, no la regla del ventilador: la siguiente lectura del sensor la reemplaza en 2 s. Para probar el ventilador, soplá sobre el DHT22 o usá la variante simulada (`roles/simulated.conf`), cuya humedad oscila 45 ± 6 %HR y no llega al umbral de 80 %HR; además, con lecturas simuladas el puente emite estado 4 y no mueve el ventilador, así que para la regla usá el sensor real o el coordinador simulado.

## 3. Formar la red Thread

En el C6 #1:

```
ot dataset init new
ot dataset channel 15
ot dataset panid 0xabcd
ot dataset networkname envmon
ot dataset commit active
ot ifconfig up
ot thread start
ot state                 # → leader
ot dataset active -x     # copiar el hex
```

En el C6 #2 y el C6 #3:

```
ot dataset set active <hex>
ot ifconfig up
ot thread start
ot state                 # → child o router
ot ipaddr mleid          # anotar en la sección 8
```

El dataset queda en flash. Al arrancar, cada nodo se une solo a la red; el banner dice `Thread: auto-join "envmon" on channel 15`. **Prueba:** desenchufá y volvé a enchufar cada placa; debe volver a la red sin comandos. `west flash` sin borrar conserva el dataset; un borrado completo de la flash lo pierde.

El LED RGB muestra el rol: rojo = desconectado, amarillo = child, verde = router, azul = leader, blanco = ventilador encendido.

## 4. Probar la red desde la CLI del coordinador

```
ot coap start
ot coap observe <ML-EID C6 #2> env/air
```

Deben llegar notificaciones con la carga CBOR `{"t", "h"}` en float16. La CLI no muestra el código CoAP, solo la carga en hexadecimal:

```
coap response from fd..:.. OBS=12 with payload: a26174f94e106168f951c0
```

Se notifica cuando la temperatura cambia 0,5 °C o más, o la humedad 2 %HR o más (NON), y al menos cada 45 s (CON). Si el nodo no tiene una lectura de menos de 60 s, responde 5.03 con el texto `no fresh reading`; en hexadecimal, `6e6f2066726573682072656164696e67`.

```
ot coap put <ML-EID C6 #3> act/fan con 1     # LED encendido, RGB blanco; respuesta a1617601
ot coap put <ML-EID C6 #3> act/fan con 0     # LED apagado; respuesta a1617600
```

## 5. Puente de punta a punta con la Pi

1. Conectá el C6 #1 al micro-USB "USB" de la Pi (`/dev/ttyACM0`).
2. Instalá el puerto serie y agregá tu usuario al grupo `dialout`:

   ```
   sudo apt install python3-serial
   sudo usermod -aG dialout $USER      # volver a iniciar sesión
   ```

3. Corré el puente:

   ```
   python3 iot/tools/puente_iot.py --puerto /dev/ttyACM0 \
     --gabinete <ML-EID C6 #2> --ventilador <ML-EID C6 #3> \
     --salida evidencia-fase5.log
   ```

El puente abre el puerto sin reiniciar el coordinador. En el USB-Serial-JTAG, DTR=0 con RTS=1 reinicia el chip; Linux sube las dos líneas al abrir, así que el puente abre con DTR alto y RTS bajo y recién después baja DTR. Mientras el puente corre, la consola del C6 #1 está ocupada; para depurar el coordinador hay que detener el puente. Con `--fifo /run/envmon/nodos` también escribe las tramas en una FIFO para envmond (fase 6). `-v` registra los comandos enviados y las líneas recibidas.

Sin placas, el puente se puede probar contra el coordinador simulado:

```
python3 iot/tools/coordinador_sim.py --guion "21.0/45,21.2/51,21.1/46" --periodo 5
# imprime la ruta del pty; en otra terminal:
python3 iot/tools/puente_iot.py --puerto /dev/pts/N --gabinete <dir> --ventilador <dir>
```

Las direcciones de `--gabinete` y `--ventilador` tienen que ser las que usa el simulador; se configuran con sus opciones del mismo nombre. En la stdin del simulador se pueden escribir estos comandos para provocar fallas:

| Comando | Qué simula |
|---|---|
| `callar` / `hablar` | El gabinete deja de notificar / vuelve a notificar |
| `sin_lectura` / `con_lectura` | El gabinete responde 5.03 / vuelve a dar lecturas |
| `mudo` / `responde` | El ventilador no contesta / vuelve a contestar |
| `simulada on\|off` | Lecturas con `"s": 1` |
| `lectura T H` | Fija la próxima lectura |
| `estado` | Muestra el estado del simulador |

## 6. Pruebas de falla (evidencia con `--salida`)

| Prueba | Cómo | Esperado |
|---|---|---|
| Regla del ventilador | Soplar sobre el DHT22 (sube la humedad) y esperar a que baje | `ACT,03,1,0` al pasar 80 %HR; `ACT,03,0,0` bajo 77 %HR. Entre 77 y 80 no cambia |
| Latencia | Cronometrar desde la lectura que cruza el umbral hasta que se enciende el LED | < 5 s |
| Sensor desconectado | Desconectar DATA del DHT22 | `NOD,02,...,1` en unos 60 s; vuelve a estado 0 sola al reconectar |
| Nodo caído | Desenchufar el C6 #2 | `NOD,02,...,5` a los 60 s sin notificaciones; se recupera al volver |
| Ventilador caído | Desenchufar el C6 #3 | `ACT,03,v,1`: el puente reafirma el estado cada 30 s |
| Corte de energía | Desenchufar y enchufar cualquier C6 | Vuelve a la red y a sus tramas sin comandos |
| Gabinete 1 | Usar la web como siempre | El flujo STM32 → envmond → web sigue igual |

## 7. Tramas NOD y ACT (propuesta para el protocolo v0.4)

Usan el mismo formato y checksum que `docs/protocolo-uart.md`. Esta es la **propuesta**; entra al protocolo solo con el acuerdo de Samuel Gómez y Juan Fernando M.

```
$NOD,<nodo>,<seq>,<temp>,<hr>,<estado>*CS     p. ej. $NOD,02,00000042,+02450,05310,0*CS
$ACT,<nodo>,<v>,<err>*CS                      p. ej. $ACT,03,1,0*CS
```

`NOD`:

- `nodo`: dos dígitos; `02` es el gabinete 2.
- `seq`: el número Observe de la notificación, mód 10^8. Las tramas que genera el puente (estados 1 y 5) repiten el último seq.
- `temp` y `hr`: el mismo formato que en `ENV`. Van vacíos en los estados 1 y 5, y en el 3 si el valor no cabe en el campo.
- `estado`:
  - 0: válida.
  - 1: el nodo no tiene lecturas recientes (5.03).
  - 3: fuera de rango.
  - 4: simulada (trae valores, no es medición).
  - 5: nodo caído (60 s sin notificaciones).

`ACT`:

- `nodo`: `03` es el ventilador.
- `v`: el estado ordenado.
- `err`: 0 si el nodo confirmó, 1 si no respondió.

## 8. Direcciones de los nodos (ML-EID)

| Placa | ML-EID |
|---|---|
| C6 #1 coordinador (MAC 98:a3:16:98:0e:a4, flash 16 MB) | `fd4e:f649:6e94:4db7:360b:653:c04c:71dd` |
| C6 #2 gabinete 2 (MAC 40:4c:ca:44:f8:08) | `fd4e:f649:6e94:4db7:b32b:ef20:79bb:cd94` |
| C6 #3 ventilador (MAC 20:6e:f1:13:a4:7c) | `fd4e:f649:6e94:4db7:d6c3:2c33:fa13:62b7` |

La ML-EID no cambia mientras el dataset sea el mismo. Si se forma una red nueva, hay que volver a anotarlas.

## 9. Problemas frecuentes

- **`west flash` no encuentra la placa.** Mantené BOOT (GPIO9) presionado al conectar el cable y revisá que use el puerto "USB", no el "UART". En WSL, volvé a hacer `usbipd attach`.
- **La placa se reinicia al abrir el puerto.** Es la secuencia DTR/RTS: un programa que baja DTR antes que RTS pasa por DTR=0, RTS=1 y reinicia el chip (pasa con pyserial y `dtr=False, rts=False`). El puente lo evita; para tus scripts usá `dtr=True, rts=False` antes de `open()` y `dtr=False` después. Con el reinicio no se pierde nada: el nodo vuelve solo a la red.
- **El shell no responde (la escritura da timeout y no sale nada).** Pasa cuando la placa arrancó sin que nadie leyera su consola, por ejemplo el coordinador al encender la Pi antes que el puente. Se arregla reiniciándola; el puente lo detecta y la reinicia solo una vez. A mano: abrí el puerto con DTR y RTS en bajo (pyserial `dtr=False, rts=False` antes de `open()`) o desenchufá y volvé a enchufar mientras la consola está abierta.
- **No llegan los mensajes de arranque.** El puerto se reenumera al reiniciar. `CONFIG_BOOT_DELAY=1500` da tiempo para reabrir la consola; si no alcanza, `kernel reboot cold` desde la consola abierta.
- **La Pi se reinicia o el C6 #1 se desconecta.** La fuente es débil: el C6 #1 toma corriente del USB de la Pi. Usá una de 5 V y al menos 2 A; `vcgencmd get_throttled` debe dar `0x0`.
- **Un solo puerto por placa.** Mientras la Pi usa la consola del C6 #1, ningún otro programa puede abrirla.

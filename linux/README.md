# Linux: servicio envmond y herramienta de bring-up

El software de la **Raspberry Pi Zero W Rev 1.1** (ARMv6 de 32 bits hard-float,
un núcleo a 1 GHz, 512 MB, Raspberry Pi OS de 32 bits, Wi-Fi de 2,4 GHz, sin
Ethernet y sin RTC) se ejecuta en Linux; no se programa con el binario STM32.
El servicio definitivo `envmond` (responsable Mateo) valida tramas, agrega
muestras, guarda histórico y configuración, gestiona alarmas y reset y sirve
HTTP según [interfaces](../docs/interfaces.md) y
[protocolo UART v0.2](../docs/protocolo-uart.md); se compila e instala según §6.
Este directorio contiene además herramientas de prueba **independientes de ese
servicio**:

- `uart_probe.c`: utilidad C de diagnóstico, UART raw 115200/8N1 sin flujo,
  latido `SYS,0` cada segundo, lectura/validación ENV, STA y BTN; permite
  probar otros estados y simular ACK explícitamente. No registra ni controla
  el clima, no instala servicios, no escribe configuración ni borra histórico
  o crea `reset.pending`.
- `Makefile` y [pruebas PTY](../tests/test_uart_virtual.py): compilación nativa
  Linux, sin dependencias adicionales fuera de GCC, make y Python 3 para tests.

## 1. Entorno conocido y compilación

En el banco de Andrew (27 a 29 de noviembre de 2026) la Raspberry Pi Zero W
Rev 1.1 tenía Raspberry Pi OS 13 de 32 bits (`armhf`, `armv6l`), kernel
`6.18.50+rpt-rpi-v6` y GCC 14.2.0. Allí `make -C linux clean all check CC=gcc`
produjo `envmond` como ELF32 ARM EABI5, ARMv6, hard-float, y pasaron las 7
pruebas PTY ([evidencia](../tests/evidencias/zero-w-armv6.md)).

Prueba offline en Linux/WSL/VM, desde la raíz de este repo:

```sh
make -C linux clean check
make -C tests check
```

En la Pi se compila de forma nativa con `gcc`, a partir de las fuentes de
**esta misma revisión**. Con SSH por Wi-Fi accesible, desde el PC (sin
escribir credenciales en comandos; sustituir usuario y host por los
verificados):

```sh
git archive --format=tar.gz -o /tmp/sem.tar.gz HEAD
scp /tmp/sem.tar.gz usuario@HOST_PI:/tmp/
```

En la Pi (`uname -m` debe dar `armv6l`):

```sh
mkdir -p "$HOME/sem" && tar xzf /tmp/sem.tar.gz -C "$HOME/sem" && cd "$HOME/sem"
gcc -dumpmachine
make -C linux clean all check CC=gcc
file linux/envmond linux/uart_probe   # ELF32 ARM EABI5, ARMv6, hard-float
./linux/uart_probe --help
```

Si no hay `make`, compilar la herramienta de prueba con:
```sh
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Ifirmware/include \
    linux/uart_probe.c firmware/src/env_protocol.c -o linux/uart_probe
```

El ST-LINK de la NUCLEO es **otro dispositivo USB**; se usa para grabar y
depurar la STM32, no para acceder a Linux. Si se usa un adaptador USB-TTL
para pruebas del enlace, verificar que es de 3,3 V y no conectar su VCC.

## 2. UART de datos: PL011 en GPIO14/15

La UART del enlace es el **PL011** de la Pi en la cabecera de 40 pines; la
tabla completa del cableado con la NUCLEO está en
[hardware/README.md](../hardware/README.md):

| Señal | Raspberry Pi Zero W | NUCLEO-L432KC |
|---|---|---|
| TX Pi → RX STM32 | Pin físico 8, GPIO14/TXD0 | CN3.2, D0/PA10 (RX USART1) |
| TX STM32 → RX Pi | Pin físico 10, GPIO15/RXD0 | CN3.1, D1/PA9 (TX USART1) |
| Masa | Pin físico 6, GND | CN3.4, GND |

El enlace usa 3,3 V y 115200 8N1; se comparte GND y las placas mantienen sus
fuentes USB independientes. No unir las alimentaciones.

Configuración del arranque que se usó en el banco (detalle en §6): respaldar
`/boot/firmware/config.txt` y `/boot/firmware/cmdline.txt` y asegurar el
acceso por red antes de cambiarlos; en `config.txt`, `enable_uart=1`,
`uart_2ndstage=0` y `dtoverlay=disable-bt` (el overlay desactiva el Bluetooth,
que de otro modo ocupa el PL011); en `cmdline.txt`, retirar la consola serie y
conservar `console=tty1`. Tras reiniciar, comprobar:

```sh
ls -l /dev/serial0          # -> ttyAMA0
ls -l /dev/ttyAMA0          # root:dialout, 0660
cat /proc/cmdline           # sin console=serial0
systemctl status serial-getty@ttyAMA0.service   # inactivo
```

Antes de abrir el puerto, comprobar que nadie lo usa (`fuser -v /dev/serial0`
o `lsof /dev/serial0`) y que `envmond` está detenido si se va a usar
`uart_probe`: **no deben usar el mismo tty a la vez**. No matar procesos ni
deshabilitar servicios ajenos sin hablar con su responsable; no usar
`chmod 666`. El probe exige confirmación, rechaza consolas detectables por
Linux, usa TIOCEXCL y restaura termios al salir (salvo desconexión física,
SIGKILL o corte de energía); TIOCEXCL **no** prueba que ningún otro proceso
tuviera ya abierto el dispositivo, por eso la comprobación previa sigue siendo
necesaria.

## 3. Loopback físico local (PI-01)

Con la Pi apagada y la STM32 **desconectada**, unir únicamente el pin físico 8
(GPIO14/TX) con el pin físico 10 (GPIO15/RX), de preferencia mediante una
resistencia serie de 1 kΩ. Encender la Pi, comprobar de nuevo §2 y ejecutar
desde el repo:

```sh
PORT=/dev/serial0
./linux/uart_probe --confirm-data-uart --loopback --duration 3 "$PORT"
```

Esperar `ECHO LPB,00000000`, `ECHO LPB,00000001`, `ECHO LPB,00000002`,
resumen `LOOPBACK tx=3 echo=3 other=0 invalid_frames=0` y código de salida 0
(en el banco de Andrew el loopback devolvió 3/3 tramas). `LPB` es una trama
**solo de loopback** y no pertenece al contrato del producto. Sin eco, con
errores o con ecos duplicados o inesperados, el código de salida no es 0. La
prueba verifica la ida y vuelta local, **no** la comunicación con la STM32.
Apagar, quitar el puente 8–10 y solo entonces conectar las dos placas según la
tabla de §2. Nunca unir dos salidas ni dejar ese puente durante la prueba real.

## 4. Integración STM32 ↔ Raspberry Pi Zero W

Después de cargar el firmware del target correspondiente (ver [firmware](../firmware/README.md)),
sin otros procesos usando el tty:

```sh
./linux/uart_probe --confirm-data-uart --duration 20 "$PORT"
```

Esperar tramas `RX ENV,... [t=...ms]` (cada 3 s con el firmware normal y cada
1 s con el sintético); `STA` al inicio y cada ~10 s. Si inició la STM32 antes
que el probe se puede perder la STA inicial, pero debe verse la periódica. El
resumen separa `env_ok` (mediciones válidas), `env_sensor_error` (estado
1/2/3), STA, BTN, checksum/framing agregados (`invalid_frames`), errores
semánticos y tipos desconocidos. `sequence_jumps` incluye saltos, duplicados o
reinicios; no implica por sí solo pérdida de datos. El timestamp monotónico
indica recepción Linux, no instante exacto de adquisición. La prueba acotada
termina con error si no aparece ninguna ENV de formato válido (incluso estados
de error de sensor son válidos en el protocolo). Salida 0 **no equivale a PASS
de integración**: revisar siempre los contadores. El estado por defecto enviado
es SYS,0 (bring-up).

Probar estados SYS simulados y desaparición/recuperación de latido, usando
ensayos independientes:

```sh
./linux/uart_probe --confirm-data-uart --sys-state 1 "$PORT"
# Ctrl+C; esperar más de 5 s en la STM32.
# Debe indicar Linux no disponible, sin detener las ENV.
./linux/uart_probe --confirm-data-uart --sys-state 2 --duration 20 "$PORT"
```

Verificar los LED según el protocolo; el probe no puede certificar por sí mismo
que el micro recibió SYS. Interrumpir solo el probe, no la alimentación.
Registrar secuencia antes/después; durante la pausa no hay un receptor que
pueda certificar todas las ENV, por lo que se observa TX STM32 pasivamente con
analizador lógico. Los estados son forzados, no alarmas reales.

Ensayo de botón sin ACK: ejecutar sin bandera, presionar el botón de usuario
10 segundos; `BTN,RST` esperado, hasta cinco solicitudes a 1 s si no llega ACK.
Observar indicación de fallo y no reintento mientras se mantiene presionado;
soltar antes de una nueva prueba. El probe nunca borra datos.

Ensayo de recepción ACK (simulación explícita):
```sh
./linux/uart_probe --confirm-data-uart --simulate-reset-ack "$PORT"
```
Presionar 10 s; se observa BTN y se transmite ACK al recibir cada solicitud
correcta. El log advierte `SIMULATED ONLY; no reset.pending, no factory reset`.
La STM32 debe dejar de retransmitir tras ACK, según protocolo. **No es una prueba
de reset persistente**; solo se realiza sin `envmond` conectado. El reset
durable (`reset.pending`, borrado y reanudación) lo hace `envmond` y se prueba
con él (PF-02, PF-03). No marcar pruebas de factory reset completo por este modo.

### Ensayo de 10 min (PI-03)

Usar el modo de datos ficticios previsto en firmware, inequívocamente rotulado
como tal, sin registrar esas muestras como mediciones de conservación. Iniciar
la transmisión estable, abrir una captura de **600 s** con SYS,0:

```sh
./linux/uart_probe --confirm-data-uart --duration 600 "$PORT" \
    > /tmp/sem-600s-rx.log 2> /tmp/sem-600s-diag.log
cat /tmp/sem-600s-diag.log
grep -c '^RX ENV,' /tmp/sem-600s-rx.log
```

Criterio formal: contar exactamente 600 ENV transmitidas en el intervalo elegido
de 10 min a 1 Hz, con sus 600 secuencias consecutivas recibidas, únicamente
estado 0, 0 errores de trama/checksum, 0 malformadas/desconocidas y 0 saltos de
secuencia, contrastadas **contra TX por analizador lógico**. Debido a la fase
de arranque y pequeñas diferencias de relojes, una ventana de 600 s en Linux
puede caer justo sobre una frontera de trama: registrar la anomalía, no
redondear el conteo ni inventar muestras perdidas. Repetir sincronizando una
ventana de 600 ENV a partir de la primera trama completa (p. ej. captura de
602 s con inicio y fin definidos por la captura TX); verificar correspondencia
de esas mismas 600 tramas dentro de la ventana de referencia de 10 min.
Verificar 115200 baudios ±2 % mediante instrumento (112896–117504 baudios),
no solo leer termios.
Sin instrumento ni evidencia física completa no se puede marcar PI-03 PASS.

Al finalizar, cerrar el probe, conservar los logs de evidencia junto con fecha,
placa, firmware/commit, tty y captura del analizador, y comprobar que no quedó
otro proceso usando el puerto. No cambiar configuración o servicios para la
entrega sin autorización.

## 5. Qué se verificó sin placas

`make -C linux check` usa un pseudo-terminal de Linux para verificar raw 8N1,
SYS periódico, parsing y rechazo, secuencia/wrap, ausencia de ACK por defecto,
ACK simulado, loopback, ausencia de ENV, desconexión y restauración de termios
en cierres normales. Esto no verifica el kernel/DT real, pines, voltajes,
transmisión eléctrica, cadencia de la STM32 ni adquisición del DHT11. Lo que
sí se ensayó en la Raspberry Pi Zero W está en
[tests/evidencias/zero-w-armv6.md](../tests/evidencias/zero-w-armv6.md).

## 6. Servicio `envmond`: compilación, pruebas e instalación

`envmond` es el servicio definitivo (Mateo). No reemplaza a `uart_probe`: **no
deben usar el mismo tty a la vez**. Guía de estudio: [guia-envmond.md](../docs/guia-envmond.md).

```sh
make -C linux envmond            # o "make -C linux host" en el PC
make -C linux test valgrind      # pruebas unitarias CMocka + Valgrind
make -C linux integracion        # host: socat + STM32 simulado, ~45 s
make -C linux integracion-valgrind
make -C linux integracion-larga DURACION=1800   # PI-11 (30 min bajo Valgrind)
```

Dependencias en el host: `gcc`, `make`, `libcmocka-dev`, `libcrypt-dev`,
`valgrind`, `socat`. En la SBC solo hacen falta `gcc`, `make` y `libcrypt-dev`
(libxcrypt; comprobar que admite `$6$`).

**SBC final: Raspberry Pi Zero W Rev 1.1** con Raspberry Pi OS (Debian Trixie
de 32 bits, `armhf`, `armv6l`, systemd) y GCC 14.2.0, la misma placa del banco.
Antes de instalar, habilitar la UART principal y liberarla del
Bluetooth y de la consola (ver [guia-envmond.md §6.3](../docs/guia-envmond.md)).

En el banco Zero W se comprobó `/dev/serial0 → /dev/ttyAMA0`, GPIO14/15 en
`TXD0`/`RXD0`, 115200 8N1 y permisos `root:dialout` `0660`. El arranque usó
`enable_uart=1`, `uart_2ndstage=0` y `dtoverlay=disable-bt` en
`/boot/firmware/config.txt`. En `cmdline.txt` se retiró la consola serie y se
conservó `console=tty1`. El overlay desactiva Bluetooth. Respaldar ambos
archivos y asegurar acceso por red antes de cambiar el arranque.
[Cableado](../hardware/README.md) · [Evidencia por revisión](../tests/evidencias/zero-w-armv6.md)

Instalación en la Pi con permisos de administrador desde el repositorio.

```sh
make -C linux install                       # binario, unidad, sysusers y tmpfiles
systemd-sysusers                            # crea el usuario envmon (grupo dialout)
systemd-tmpfiles --create envmond.conf      # /etc/envmon y /var/lib/envmon de envmon
systemctl daemon-reload
systemctl edit envmond                      # solo si la UART no es /dev/serial0:
                                            #   [Service]
                                            #   Environment=ENVMOND_UART=/dev/ttyAMA0
systemctl enable --now envmond
journalctl -u envmond -f                    # log del servicio
```

La unidad usa `Restart=always`, `RestartSec=1` y `StartLimitIntervalSec=0`
(PI-07: reinicio en ≤ 5 s tras `kill -9`), usuario `envmon` sin privilegios,
`NoNewPrivileges=yes` y `ProtectSystem=strict`; solo `/etc/envmon` y
`/var/lib/envmon` son escribibles (más `/run/envmon`, ver abajo). Antes de habilitarla, confirmar que la UART
elegida no es la consola (`/proc/cmdline` sin `console=serial0`) y que ningún
`serial-getty` la usa.

### Nodos Thread (Fase 6): FIFO `--fifo-nodos`

`envmond --fifo-nodos RUTA` (por defecto `/run/envmon/nodos`; `""` la
desactiva) lee las tramas `NOD`/`ACT` del puente IoT
([iot/README.md](../iot/README.md) §5 y §7) y las publica en `nodos` y
`ventilador` de `GET /api/estado` ([interfaces.md](../docs/interfaces.md) §2).
Usa un segundo parser, separado del de la UART: el flujo del STM32 no cambia
(por la UART, `NOD`/`ACT` siguen contando como `desconocidas`; por la FIFO,
`ENV`/`STA`/`BTN` se ignoran).

- La unidad crea `/run/envmon` (`RuntimeDirectory=envmon`, `envmon:envmon`,
  `0770`, conservado en los reinicios del servicio).
- `envmond` crea la FIFO con modo `0660` si falta y la abre en lectura y
  escritura sin bloqueo: arranca sin esperar al puente y no recibe `POLLHUP`
  cuando el puente cierra. Si no puede crearla o abrirla, lo registra una vez
  y sigue sin nodos.
- El puente escribe si su usuario está en el grupo `envmon`
  (`usermod -aG envmon <usuario>` y volver a iniciar sesión):
  `python3 iot/tools/puente_iot.py ... --fifo /run/envmon/nodos`.

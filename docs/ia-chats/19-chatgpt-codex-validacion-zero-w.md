# Registro de asistencia IA #19 — Validación nativa en Raspberry Pi Zero W

Fecha 2026-11-27. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Solicitud

Validar desde Windows la conectividad SSH y el estado de una Raspberry Pi Zero W, cotejar la revisión local con GitHub, compilar y probar el componente Linux en la placa y documentar el procedimiento posterior para liberar la UART. Registrar los resultados para revisión del equipo.

## Entorno y transferencia

- `ssh -o BatchMode=yes envmon-rpi` funcionó desde el perfil de Windows que tiene configurado el alias. La sesión aislada inicial no lo resolvía. La consulta del modelo confirmó **Raspberry Pi Zero W Rev 1.1**, Raspbian 13 (Trixie), kernel `6.18.50+rpt-rpi-v6`, `armv6l` y espacio de usuario `armhf` de 32 bits.
- `systemd` informó `running` y cero unidades fallidas. Se observaron 426 MiB de RAM utilizables, 217 MiB disponibles, 8,9 GiB libres en la raíz ext4, 34,2 °C y `get_throttled=0x0` en la consulta.
- `git ls-remote --symref origin HEAD refs/heads/main` confirmó que `main` local y remoto apuntaban a `131498e0e995e416ed7065f2377233ba1f3ed9e2`. El árbol de trabajo estaba limpio antes de agregar este registro. Se transfirió un `git archive` de los archivos rastreados necesarios por SCP a `/tmp` y se verificó su SHA-256 en la Pi.
- Para `uart_probe` se usaron GCC 14.2.0, Make 4.4.1 y las cabeceras de libc disponibles. El ensayo PTY usó Python 3.13.5. Las pruebas unitarias de parser y métricas requieren `libcmocka-dev` y `libcmocka0`. Se descargaron ambas versiones `1.1.7-3` de Raspbian para `armhf` con `apt-get download` y se extrajeron con `dpkg-deb -x` bajo el directorio temporal. Su uso se limitó al proceso de pruebas mediante las rutas de cabeceras y bibliotecas.

## Pruebas de desarrollo ejecutadas

| Comando o ensayo | Resultado en la revisión auditada |
|---|---|
| `make -C linux clean all check CC=gcc` | PASS. Compilación nativa y 7 pruebas PTY. `file` y `readelf` identificaron ARMv6, ELF32, EABI5 hard-float. `uart_probe --help` ejecutó con salida 0. |
| `make -C tests check CC=gcc` | PASS. Cuatro ejecutables de protocolo, control, DHT11 y compatibilidad DHT11 → parser. |
| `make -C linux test CC=gcc` con CMocka temporal | FAIL. GCC 14.2.0 detuvo la compilación de `tests/test_metrics` con `-Werror=format`. Cuatro grupos de lecturas en `metrics.c` usan `%lu` con punteros a `uint64_t`. En `armhf` de esta placa, `unsigned long` tiene 32 bits y `uint64_t` corresponde a `unsigned long long`. |
| `make -C linux test_parser CC=gcc` con CMocka temporal | PASS. 19 pruebas del parser para encuadre, validación, errores y secuencias. |
| `make -C linux clean test CC=gcc` en una copia temporal con `SCNu64` | PASS. Dos pruebas de métricas, incluida la lectura del `/proc` de la Pi, y 19 del parser. Se mantuvo `-Werror`. La propuesta cambió las 21 conversiones que reciben `uint64_t *`. Los formatos que reciben `unsigned long *` se conservaron. |
| Valgrind, daemon `envmond` y UART física con STM32 | PENDIENTE. Valgrind estaba ausente. El árbol revisado contiene los módulos de parser y métricas y `uart_probe`. El daemon, HTTP e histórico siguen pendientes de implementación. La UART física de datos quedó fuera de esta ejecución. |

Para reproducir la suite CMocka desde un directorio temporal que contenga los fuentes y los paquetes extraídos en `deps/root`:

```sh
cmocka="$PWD/deps/root"
lib="$cmocka/usr/lib/$(gcc -dumpmachine)"
env LD_LIBRARY_PATH="$lib" make -C linux test CC=gcc \
    "TEST_CFLAGS=-std=c11 -g -Wall -Wextra -Werror -Isrc -I$cmocka/usr/include" \
    "TEST_LDLIBS=-L$lib -lcmocka"
```

## Uso posterior de la UART con STM32

Se observó `/dev/serial0 → /dev/ttyS0` y `serial-getty@ttyS0.service` activo, con `UnitFileState=enabled-runtime`. `/proc/consoles` incluye `ttyS0`. `pinctrl get 14-15` mostró `TXD1` y `RXD1`. La consola del kernel se configura persistente mediante `console=serial0,115200` y el firmware tiene `uart_2ndstage=1`.

1. Al autorizar el cambio, confirmar una nueva sesión SSH funcional y respaldar `/boot/firmware/config.txt` y `/boot/firmware/cmdline.txt`.
2. En `raspi-config → Interface Options → Serial Port`, desactivar el shell serie y mantener habilitado el puerto. Confirmar `enable_uart=1` y que la línea de arranque conserva `console=tty1` junto con los parámetros de raíz. Quitar `console=serial0,115200` de la línea de arranque y desactivar `uart_2ndstage` para que el firmware deje de enviar texto por el enlace de datos. [Consola y UART de Raspberry Pi](https://www.raspberrypi.com/documentation/computers/configuration.html#disable-the-linux-serial-console) · [Registro de firmware](https://www.raspberrypi.com/documentation/computers/config_txt.html#uart_2ndstage)
3. Tras reiniciar, verificar el acceso SSH, el destino de `/dev/serial0`, `/proc/consoles` y que `serial-getty@ttyS0.service` esté inactivo. Si sigue activo, identificar si hubo una habilitación explícita antes de desactivarla. Comprobar también los procesos que tienen abierta la UART y los permisos del usuario del servicio. [Generador de getty de systemd](https://www.freedesktop.org/software/systemd/man/latest/systemd-getty-generator.html)
4. Con las placas apagadas, conectar TX de la Pi (GPIO14, pin 8) a RX del STM32 (PA10/D0) y RX de la Pi (GPIO15, pin 10) a TX del STM32 (PA9/D1). Compartir masa por el pin 6 y usar señal de 3,3 V. Ensayar a 115200 8N1 sin control de flujo y verificar tramas. [Cableado del proyecto](../../hardware/README.md) · [Asignación de UART en Raspberry Pi](https://www.raspberrypi.com/documentation/computers/configuration.html#configure-uarts)

El experimento de métricas quedó en una copia temporal de la Pi. El registro documental queda pendiente de revisión del equipo. La matriz formal conserva sus estados.

Este documento resume los aportes técnicos y las verificaciones de la sesión.

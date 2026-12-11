# Registro de asistencia IA #20 — envmond en Raspberry Pi Zero W ARMv6

Fecha 2026-11-27. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Alcance

Se pidió validar el servicio de Mateo en la Raspberry Pi Zero W Rev 1.1 desde Windows, corregir el formato de lectura de `uint64_t` para la ABI de 32 bits y probar el daemon con una STM32 simulada. La preparación de systemd y PL011 quedó como procedimiento para otra sesión.

## Revisiones y trabajo aislado

| Referencia | Commit |
|---|---|
| `origin/main` | `131498e0e995e416ed7065f2377233ba1f3ed9e2` |
| `origin/feat/envmond-logica` | `53376fa5020a82f72414637bbfd1f7a8c217a1bc` |
| `origin/feat/envmond-servicio` | `ab4a9a1f71dca37d964ccb0d432ec23bf767f929` |
| `validacion/envmond-zero-w-armv6`, commit probado | `dab5f90e0a30bdc1a2e255251fe3bb452bfbd60c` |

Se actualizaron las referencias remotas con `git fetch` y se creó un worktree independiente desde el commit del servicio. El commit local cambia `linux/src/metrics.c`. Los archivos y registros del worktree original se conservaron. Los registros de Mateo #13 y #14 se mantienen intactos en la rama de validación.

## Plataforma, ABI y corrección

- SSH confirmó `Raspberry Pi Zero W Rev 1.1`, kernel `6.18.50+rpt-rpi-v6`, `armv6l`, Raspbian 13 y GCC 14.2.0. `envmond` se compiló con `-Werror` y se identificó como ELF32 ARMv6 EABI5 hard-float, con `libcrypt.so.1` y `libc.so.6` resueltas.
- La placa reportó 426 MiB de RAM y 8,9 GiB disponibles en la partición raíz. `systemctl is-system-running` devolvió `running` y `systemctl --failed --no-legend` no listó unidades.
- Una sonda compilada en la placa midió `long=4`, `uint64_t=8`, `size_t=4`, `time_t=8` y `off_t=8` bytes. `SCNu64` se expandió a `llu`. El archivo de métricas del commit padre reprodujo `-Werror=format`.
- La corrección usa `SCNu64` de `<inttypes.h>` en las 21 conversiones que reciben `uint64_t *`. Se conservaron los seis `%lu` de `/proc/self/stat` que reciben `unsigned long *`. La revisión de otros formatos encontró cast explícito de `time_t` a `long long` en el logger y acumulación manual de enteros en config y parser. La compilación nativa de los módulos y sus pruebas se mantuvo bajo `-Werror`.
- Se transfirieron por SCP archivos de Git verificados mediante `sha256sum -c`. CMocka 1.1.7-3 y socat 1.8.0.3 se extrajeron con `dpkg-deb -x` dentro de `/tmp`. Los ensayos usaron PTYs y rutas explícitas para configuración e histórico. El directorio temporal estaba en tmpfs. Todas las operaciones en la placa se ejecutaron con el usuario SSH sin `sudo`.
- La compilación requiere GCC, Make y las cabeceras de libc y libcrypt. Las pruebas añaden Python 3 para los PTYs de `uart_probe`, CMocka para las suites C, socat para enlazar pseudoterminales y Valgrind con los símbolos del cargador para Memcheck. [Comandos y dependencias del proyecto](../../linux/README.md)

## Resultados

| Prueba | Estado | Evidencia |
|---|---|---|
| SSH y transferencia | PASS | Acceso por alias con `BatchMode=yes` y hashes verificados en la Pi. |
| Compilación nativa | PASS | `envmond` 0.2.0 y `uart_probe` compilaron con `-Werror`. La ayuda de `envmond` ejecutó con código 0. |
| Métricas en la base de Mateo | FAIL reproducido | `gcc -std=c11 -Wall -Wextra -Werror` rechazó `%lu` con `uint64_t *`. |
| Métricas tras la corrección | PASS | Una sonda con entradas de `/proc` sintéticas conservó valores superiores a `UINT32_MAX` en memoria, RSS y contadores RX/TX. |
| Pruebas unitarias y de protocolo | PASS | Ocho suites CMocka, 94 casos, siete pruebas PTY y cuatro ejecutables de C compartido. |
| Integración de desarrollo | PASS | 28/28. Configuración válida e inválida, SYS, alarmas, contadores, CSV con siete lecturas, reset y arranque con marcador previo. |
| Integración con Valgrind | PASS | 38/38. Los cinco escenarios cumplieron las comprobaciones de errores y fugas de Memcheck. |
| Integración extendida con Valgrind, 180 s | PASS | 4/4. Se alcanzó la recepción de SYS exigida (≥90 %), la salida fue limpia y Memcheck no encontró errores ni fugas definitivas o indirectas. Se contaron 66 tramas correctas y un checksum erróneo del simulador. |
| Ensayo de instalación | PASS | `DESTDIR` temporal y `systemd-analyze verify` de la unidad de ensayo. |
| UART física, instalación real y PI-11 de 1.800 s | PENDIENTE | Quedan para la configuración autorizada y la verificación formal del equipo. |

### Perfil y reset interrumpido

- **PASS, perfil normal.** Se midió únicamente el PID de `envmond` sin instrumentación, con `sim_stm32 aleatorio 63`. En 63,264 s y 64 muestras, VmRSS y VmHWM fueron **1.564 KiB**. `/proc/PID/stat` avanzó 3 ticks de usuario y 0 de kernel con `CLK_TCK=100`, equivalente a **0,047 % de CPU** de un núcleo en esa ventana. El simulador recibió 64 latidos SYS con checksum válido y el CSV registró 19 lecturas válidas. El log de cierre registró 23 tramas correctas y un error de checksum de la secuencia sintética.
- **PASS, recuperación.** Se impidió el borrado en el directorio de datos temporal quitando su permiso de escritura, se envió `BTN,RST` y se observó `ACK,RST` con `reset.pending` presente. Se interrumpió el proceso de prueba con `SIGKILL`, se restauró el permiso y se reinició con los mismos directorios. Eliminó historial, configuración y marcador, dejó constancia de la recuperación y el primer latido fue `SYS,0`. La prueba interrumpió el proceso sobre tmpfs. Queda pendiente el ensayo de corte eléctrico sobre microSD.
- **FAIL, espera bajo fallo persistente de borrado.** Mientras el borrado seguía bloqueado, el proceso consumió **99,7 % de un núcleo** durante una muestra de 1,003 s. `servicio_plazo_ms` sigue considerando el plazo de reset vencido y el lazo llama `poll` con cero mientras espera el próximo reintento. Se propone tomar el próximo plazo de reintento cuando expire el plazo inicial y cubrir esa transición con una prueba. El commit probado conserva ese comportamiento. [Cálculo del plazo](../../linux/src/servicio.c#L249)

### Memcheck de las suites unitarias

**PASS, 94/94 casos completados entre varias ejecuciones.** `make -C linux valgrind` agotó su límite de 260 s al entrar en el caso 18 de configuración. La primera ejecución independiente del logger agotó 180 s durante la simulación de ocho días. Se completaron las suites restantes directamente y se retomaron los casos pendientes con un ejecutable temporal que aplica `cmocka_set_test_filter` sobre los tests originales. La verificación de contraseñas terminó en 136 s y la retención de ocho días en 226 s, ambas sin errores y con toda la memoria liberada. Los cuatro logs contienen 94 casos distintos marcados como correctos y ningún resumen de Memcheck con errores.

Los detalles están en `integracion-perfil-valgrind.txt`, `valgrind-continuacion.txt`, `valgrind-logger-complemento.txt` y `valgrind-ultimos-casos.txt`.

## Comandos y evidencias

- `ssh -o BatchMode=yes -o StrictHostKeyChecking=yes envmon-rpi`, `git -c http.sslBackend=openssl fetch --no-tags origin` y `git worktree add -b validacion/envmond-zero-w-armv6 … ab4a9a1`. Se usó el perfil Windows que tiene configurado el alias SSH.
- `git archive`, `scp`, `sha256sum -c` y `tar -xf` para transferir y verificar el commit probado. El primer archivo de transferencia convirtió un script de integración a CRLF. Se repuso el blob LF del mismo commit mediante `git -c core.autocrlf=false -c core.eol=lf archive`. La comprobación en la Pi contó cero caracteres CR.
- `make -C linux clean all check CC=gcc`, `make -C linux test` con cabeceras y biblioteca CMocka temporales, `make -C tests check CC=gcc` y `make -C linux integracion CC=gcc` con `TMPDIR` privado.
- `python3 -m py_compile` y `python3 -u ensayo-envmond-revisado.py` para el perfil y la interrupción del reset. El primer ensayo esperaba un mensaje de apertura que el daemon solo imprime al reabrir. La versión revisada verifica el descriptor abierto en `/proc/PID/fd`.
- `make -C linux install DESTDIR=<privado>` y `systemd-analyze verify` sobre una copia de la unidad cuyo `ExecStart` apunta al binario staged. Se verificó el layout de binario, unidad, sysusers y tmpfiles.
- `make -C linux valgrind` e `integracion-valgrind` con límites de ejecución y la versión ARMv6 de los paquetes Raspberry Pi. Se obtuvo `libc6-dbg` de la misma versión de glibc, se comprobó el build-ID y se añadió al árbol temporal el nombre de `.gnu_debuglink` esperado por el cargador. La prueba `valgrind /bin/true` pasó con cero errores. [Búsqueda de símbolos en Valgrind](https://valgrind.org/docs/manual/manual-core.html)
- `make -C linux integracion-larga CC=gcc DURACION=180` para el ensayo extendido. Su salida quedó en `integracion-extendida-valgrind.txt`. PI-11 utiliza 1.800 s.
- Los logs completos y datos de perfil se guardaron fuera del repositorio en `evidencia-envmond-zero-w`. `plataforma-uart.txt` documenta el estado de la placa, `compilacion-e-integracion.txt` la compilación y las suites nativas, `metricas-valores-64.txt` la sonda de formatos y `integracion-perfil-valgrind.txt` las comprobaciones de integración y systemd. Las trazas del perfil y del reset están en `trazas-perfil-reset/`. La matriz y los resultados formales de los integrantes conservan su estado.

## Funciones pendientes de implementación

HTTP/CivetWeb, API JSON y páginas de configuración pertenecen a la Fase C. El Makefile actual enlaza al daemon con parser, UART, configuración, alarmas, logger, reset y servicio. Métricas compila y pasa su suite de forma independiente y aún no forma parte del binario `envmond`. La edición y autenticación de la configuración mediante la interfaz web quedan pendientes. [Guía de envmond](../guia-envmond.md) · [Makefile Linux](../../linux/Makefile)

## Procedimiento posterior para PL011 y systemd

La lectura de la placa confirmó `/dev/serial0 → /dev/ttyS0`, `console=ttyS0,115200`, `serial-getty@ttyS0.service` activo y GPIO14/15 en `TXD1/RXD1`. `/dev/ttyAMA0` no estaba presente. Las pruebas usaron pseudoterminales.

1. Confirmar una segunda conexión SSH funcional antes del cambio. Guardar copias de `/boot/firmware/config.txt` y `/boot/firmware/cmdline.txt`. Cuando esté autorizado, conservar `enable_uart=1`, agregar `dtoverlay=disable-bt` en una sección aplicable y deshabilitar `hciuart.service` si existe. Este camino libera PL011 a cambio de desactivar Bluetooth. [Asignación oficial de PL011](https://www.raspberrypi.com/documentation/computers/configuration.html#disable-bluetooth-and-make-uart0-primary)
2. Conservar la consola local `tty1` y los parámetros de raíz. Eliminar de `cmdline.txt` la consola serie y cualquier `earlycon` dirigido a ella. Desactivar `uart_2ndstage` en `config.txt` para evitar texto de arranque hacia la STM32. Conservar el formato de una sola línea de `cmdline.txt`. Reiniciar únicamente cuando se autorice y verificar que SSH sigue disponible. [Consola UART](https://www.raspberrypi.com/documentation/computers/configuration.html#disable-the-linux-serial-console) · [Registro de firmware](https://www.raspberrypi.com/documentation/computers/config_txt.html#uart_2ndstage)
3. Confirmar que `readlink -f /dev/serial0` devuelve `/dev/ttyAMA0`, que GPIO14/15 usan `TXD0/RXD0`, que la UART está fuera de `/proc/consoles` y que no quedan gettys ni procesos que la usen. Si queda un getty serie habilitado manualmente, detener y deshabilitar esa instancia dentro de la ventana autorizada. Comprobar permisos del grupo `dialout`. Con ambas placas apagadas, retirar el adaptador USB-UART de los GPIO si sigue conectado, cruzar GPIO14/TX (pin 8) a PA10/RX y GPIO15/RX (pin 10) a PA9/TX, y unir GND (pin 6 de la Pi) a GND. Las señales son de 3,3 V y cada placa conserva su alimentación. Probar 115200 8N1 y las tramas con la STM32 real. [Cableado](../../hardware/README.md) · [Generador systemd de getty](https://www.freedesktop.org/software/systemd/man/latest/systemd-getty-generator.html)
4. Compilar sin privilegios. En una ventana de instalación autorizada, ejecutar `sudo make -C linux install`, `sudo systemd-sysusers /usr/lib/sysusers.d/envmond.conf` y `sudo systemd-tmpfiles --create /usr/lib/tmpfiles.d/envmond.conf`. Confirmar usuario `envmon`, grupo secundario `dialout` y permisos de escritura en `/etc/envmon` y `/var/lib/envmon`. Ejecutar `sudo systemctl daemon-reload` y `sudo systemctl enable --now envmond`. Verificar estado, journal, tramas e historial con la UART física libre. [Unidad y configuración de servicio](../../linux/systemd/envmond.service) · [Directorios de systemd](https://www.freedesktop.org/software/systemd/man/latest/systemd.exec.html)

## Conclusión

La Zero W puede ejecutar la Fase B de `envmond` en ARMv6. La integración con STM32 simulado, el uso de recursos y la recuperación del reset respaldan su uso para el prototipo. La puesta en servicio requiere probar el enlace PL011 físico, la unidad systemd instalada y la recuperación sobre microSD. El consumo durante un fallo persistente de borrado merece corregirse antes de operar el monitor sin supervisión.

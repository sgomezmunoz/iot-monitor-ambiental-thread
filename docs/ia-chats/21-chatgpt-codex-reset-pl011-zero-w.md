# Registro de asistencia IA #21 — Reset bloqueado y preparación PL011

Fecha 2026-11-27. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Corrección y verificación

Se trabajó en `validacion/envmond-zero-w-armv6` con la referencia ARMv6 probada `dab5f90`. El commit `ef7462e` contiene la corrección y su prueba de regresión.

Después de vencer el plazo inicial de `SYS,3`, el servicio reintenta el borrado al llegar el siguiente latido. El cálculo anterior seguía pasando el plazo vencido a `poll` y provocaba un bucle activo. `servicio_plazo_ms` deja de considerar ese plazo cuando el reset sigue incompleto y el plazo ya venció. La persistencia de `reset.pending`, el `ACK,RST`, el orden del borrado y la recuperación al iniciar siguen usando las rutas existentes. [Servicio](../../linux/src/servicio.c#L249)

| Comprobación en la Zero W Rev 1.1 | Estado y evidencia |
|---|---|
| Regresión compilada sobre `dab5f90` | **FAIL reproducido.** El plazo fue 0 ms al agotarse `SYS,3` con el marcador presente. Se esperaban 1.000 ms. |
| Regresión con `ef7462e` | **PASS.** 14/14 en la suite de servicio. Se conservan los datos y el marcador durante el fallo, termina la espera al llegar el reintento y el servicio vuelve a `SYS,0` tras el borrado. |
| Compilación, suites nativas y PTY | **PASS.** GCC con `-Werror`, 95 casos CMocka, siete pruebas PTY y cuatro ejecutables C de protocolo. |
| Integración `sim_stm32` y `socat` | **PASS.** 28/28 comprobaciones nativas y 38/38 bajo Memcheck, sin errores ni fugas definitivas o indirectas. |
| Suite de servicio bajo Memcheck | **PASS.** 14/14, cero errores y toda la memoria liberada. |
| Ensayo con permisos reales en un directorio temporal | **PASS.** Durante el bloqueo persistieron el marcador, la configuración y el CSV. Se midieron cero ticks de CPU en muestras de 1,013 s y 1,003 s. Restituir el permiso completó el reset con el mismo PID. Tras un `SIGKILL`, el proceso siguiente limpió los archivos y emitió `SYS,0` como primer latido. |
| Instalación de ensayo para Raspberry Pi OS de 32 bits | **PASS.** `make install DESTDIR=…` instaló un ELF32 ARMv6 hard-float, la unidad y los archivos de sysusers y tmpfiles. Se probó la disposición real `/lib → /usr/lib`. `systemd-analyze verify` aprobó la copia con el ejecutable de ensayo y `systemd-sysusers --root=…` creó el usuario de ensayo y su pertenencia a `dialout`. `systemd-tmpfiles --dry-run --root=… --create envmond.conf` leyó ambos directorios. |

Se usaron `git archive`, `scp` y `sha256sum -c` para transferir las fuentes. Los comandos de prueba incluyen `make -C linux clean all check`, `make -C linux test_servicio`, `make -C linux test`, `make -C tests check`, `make -C linux integracion` e `integracion-valgrind`. Las dependencias de prueba se utilizaron desde su extracción previa en `/tmp`. La instalación de ensayo usó una raíz temporal y el usuario SSH. El arranque real de la unidad y su aislamiento requieren un ensayo separado.

Los logs y las copias se guardaron en Windows fuera del repositorio, en `C:\dev\7mo\Linux\evidencia-envmond-zero-w-pl011`. Allí están `regresion-baseline.txt`, `regresion-corregida.txt`, `validacion-ef7462e.txt`, `reset-real-bloqueado.txt`, `reset-evidencias.tar`, `instalacion-staging-usrmerge.txt` y `preflight-pl011.txt`.

## Arranque y conectividad

- Se copiaron `/boot/firmware/config.txt` y `/boot/firmware/cmdline.txt` desde la Pi a `arranque-original/` y se verificaron ambos SHA-256 contra el original. `arranque-propuesto/` contiene las versiones preparadas.
- SSH por `BatchMode=yes` y verificación estricta de host entra por `wlan0`. El perfil Wi-Fi activo se guarda en `/etc/NetworkManager/system-connections/` y tiene `autoconnect=yes`. `NetworkManager.service` y `ssh.service` estaban activos y habilitados. `authorized_keys` tiene permisos 0600. La vuelta de SSH después de aplicar cambios requiere el reinicio autorizado. [NetworkManager](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/nm-settings-nmcli.html)
- La consola actual usa `console=serial0,115200` y el getty de `ttyS0` está activo con habilitación temporal. `hciuart.service` figura como `not-found` y el firmware contiene `overlays/disable-bt.dtbo`.

### Cambios presentados para autorización

1. En la sección final `[all]` de `config.txt`, conservar `enable_uart=1`, cambiar a `uart_2ndstage=0` y añadir `dtoverlay=disable-bt`. La PL011 pasa a los GPIO14/15 y Bluetooth queda desactivado. La configuración Wi-Fi conserva su perfil actual. [UART de Raspberry Pi](https://www.raspberrypi.com/documentation/computers/configuration.html#disable-bluetooth-and-make-uart0-primary) · [Mensajes de arranque del firmware](https://www.raspberrypi.com/documentation/computers/config_txt.html#uart_2ndstage)
2. Quitar solamente `console=serial0,115200` de `cmdline.txt`. Se comprobó que `console=tty1`, los parámetros de raíz y todos los demás argumentos se preservan en una sola línea. La instancia del getty actual es temporal y `hciuart.service` está ausente. [Consola UART](https://www.raspberrypi.com/documentation/computers/configuration.html#disable-the-linux-serial-console)
3. Después de aplicar y reiniciar, reconectar por SSH con la misma clave de host, comprobar el identificador de arranque y `wlan0`, verificar `/dev/serial0 → /dev/ttyAMA0` y `pinctrl get 14,15` con `TXD0/RXD0`. Confirmar que la UART está fuera de `/proc/consoles`, que el getty está inactivo y que ningún proceso tiene abierto el dispositivo. Mantener `envmond` detenido mientras dure la prueba física.
4. Si se requiere revertir y SSH funciona, restaurar ambos archivos originales y reiniciar dentro de una intervención autorizada.

### Aplicación y verificación del 2026-11-28

Andrew autorizó los cambios y un reinicio. La primera conexión falló porque el alias conservaba la IPv4 de otra red. Andrew conectó `wlan0` al nuevo Wi-Fi y se retomó SSH en `IP_ACTUAL_DE_BANCO` con la clave de host ya conocida, usando `HostName` y `HostKeyAlias` en esa sesión. Andrew autenticó `sudo` en COM12 para ejecutar el script comprobado por SSH. El script verificó los archivos originales y propuestos antes de escribir, guardó el respaldo adicional en `/var/backups/envmon-pl011-6e816eec-e4c5-4e1f-87bf-856f40ed3d4a.S70LS6uj` y solicitó el único reinicio autorizado. Los SHA-256 posteriores al arranque coincidieron con los de la propuesta en Windows.

| Comprobación tras el reinicio | Resultado |
|---|---|
| SSH y Wi-Fi | **PASS.** `BatchMode=yes` y clave de host verificada. Volvió por `wlan0` a `IP_ACTUAL_DE_BANCO`, con el perfil persistente y autoconexión. El identificador de arranque cambió. |
| Asignación y consola | **PASS.** `/dev/serial0 → /dev/ttyAMA0`. GPIO14/15 en `TXD0/RXD0`. Solo `tty1` en `/proc/consoles`. Los tres gettys serie consultados estaban inactivos y deshabilitados. |
| Permisos | **PASS.** `/dev/ttyAMA0` es `root:dialout` con modo `0660`. Se comprobó acceso de lectura y escritura de `usuario SSH de banco`. |
| Bluetooth | **PASS.** Overlay `disable-bt` activo, sin controlador HCI visible. `hciuart.service` estaba ausente antes y después del reinicio. |
| systemd y envmond | **PASS.** systemd devolvió `running`, sin unidades fallidas. `envmond.service` figura ausente e inactivo. |
| Procesos con la UART abierta | **PASS.** Andrew autenticó `sudo` en una sesión SSH con terminal. El script ejecutó `fuser -v /dev/ttyAMA0` con privilegios y devolvió `PL011_LIBRE: sin procesos con /dev/ttyAMA0 abierto`. |

Evidencias en `preflight-nueva-red.txt`, `aplicacion-check.txt`, `reconexion-pl011.txt`, `verificacion-pl011.txt` e `inspeccion-privilegiada.txt` en la carpeta de Windows indicada arriba.

### Recuperación mediante la microSD

Usar esta recuperación si se pierde SSH después de aplicar la configuración UART. La copia original de Windows está en `C:\dev\7mo\Linux\evidencia-envmond-zero-w-pl011\arranque-original`.

1. Apagar la Pi antes de extraer la microSD e insertarla en un lector de Windows.
2. Abrir la partición FAT de arranque, normalmente etiquetada `bootfs`. Confirmar que contiene `config.txt`, `cmdline.txt` y la carpeta `overlays`. En Windows estos archivos están en la raíz de esa unidad.
3. Copiar `config.txt` y `cmdline.txt` de `arranque-original` a esa raíz, reemplazando ambos. Verificar los SHA-256 de los archivos de destino con `Get-FileHash -Algorithm SHA256` y compararlos con `arranque-original\SHA256SUMS`.
4. Expulsar la unidad y devolver la tarjeta a la Pi. Encenderla y probar `ssh -o BatchMode=yes envmon-rpi` desde la misma red. Si el router le asignó otra dirección, verificarla desde la consola antes de ajustar el alias. Los archivos originales vuelven a habilitar la consola serie de diagnóstico. [Archivos de arranque y edición desde otro equipo](https://www.raspberrypi.com/documentation/computers/config_txt.html#what-is-config-txt)

## Loopback físico de PL011

Después de liberar la UART y con la Pi apagada, retirar los cables del adaptador USB-UART de la cabecera, si siguen puestos. Colocar **un solo puente de pin físico 8 (GPIO14, TXD0) a pin físico 10 (GPIO15, RXD0)**. Para este puente en la misma placa solo se conectan esos dos pines. La STM32 permanece desconectada. [Numeración y asignación oficial](https://www.raspberrypi.com/documentation/computers/configuration.html#primary-and-secondary-uarts)

Encender, verificar que la UART está libre y ejecutar, desde la copia compilada, con un usuario con acceso a `dialout`:

```sh
./linux/uart_probe --confirm-data-uart --loopback --duration 3 /dev/serial0
```

El resultado esperado es código 0 y el mismo número de tramas LPB transmitidas y recibidas, con checksum válido, a 115200 baudios, 8N1 y sin control de flujo. Apagar antes de retirar el puente. [Comando de loopback del proyecto](../../linux/README.md)

**Resultado en la Zero W Rev 1.1 el 2026-11-28: PASS.** Andrew colocó el puente y la placa volvió por SSH a `IP_ACTUAL_DE_BANCO`. En ese arranque, el ID fue `6584b400-2d74-4f05-9cef-0e772a52f0ab`. Se verificaron el pinmux `TXD0/RXD0` y el SHA-256 de `uart_probe` ARMv6 compilado desde `ef7462e`. `./uart_probe --confirm-data-uart --loopback --duration 3 /dev/serial0` salió con código 0 y registró `LOOPBACK tx=3 echo=3 other=0 invalid_frames=0`. La prueba usó el puente local y dejó pendiente el enlace con STM32. La evidencia está en `loopback-pl011.txt` y `loopback-reconexion.txt`.

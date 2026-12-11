# Registro de asistencia IA #24 — Validación autónoma de envmond en la Zero W

Fecha 2026-11-29. Responsable Andrew. Herramienta ChatGPT/Codex (OpenAI).

## Banco y procedencia

Rama local `validacion/envmond-zero-w-armv6`, revisión documental de partida `1e70db5`. Los ejecutables y el parser de reproducción corresponden a `ef7462e`. El binario físico es `envmond 0.2.0` para ARMv6 hard-float. El banco usa Raspberry Pi Zero W Rev 1.1, PL011 en `/dev/serial0 → /dev/ttyAMA0` y NUCLEO-L432KC con firmware sintético `0.3.90`, 21,50 °C y 45,00 % HR a 1 Hz. Las configuraciones, los históricos y las trazas se crearon en directorios privados separados bajo `/var/tmp`, sin usar los directorios de producción.

En la intervención anterior, ST-LINK confirmó PA12 (D2) como entrada con pull-up y vio el nivel bajo durante 30,093 s. El pulsador disparó la solicitud alrededor de los 10,1 s. La traza UART confirmó `BTN,RST → ACK,RST → SYS,3 → SYS,0` y el mismo proceso borró la configuración y el histórico de prueba y retiró `reset.pending`. Al retirar el puente, PA12 volvió a alto. Las evidencias están en `C:/dev/7mo/Linux/evidencia-envmond-fisico/reset-intervencion-5222/`.

## Instalación, supervisión y persistencia

| Comprobación | Resultado de desarrollo |
|---|---|
| Paquete de instalación | **Aprobado en raíz privada.** `make -C linux install DESTDIR=…` instaló el binario, la unidad, sysusers y tmpfiles con disposición `/lib → /usr/lib`. `systemd-analyze verify --man=no` aprobó la unidad con el ejecutable de la raíz privada. Sysusers creó el usuario de ensayo `envmon` y lo añadió a `dialout`. Tmpfiles en modo simulación reconoció los dos directorios. Habilitar y deshabilitar fuera de línea creó y retiró el enlace en `multi-user.target.wants`. |
| Reinicio supervisado y persistencia | **Aprobado en systemd de usuario con UART virtual.** Una unidad transitoria con `Restart=always` y `RestartSec=1` pasó del PID 6971 al 7086 por `SIGKILL` y reabrió el PTY en 1.537 ms. Emitió `SYS,1`, recibió cinco ENV válidas y agregó un intervalo al mismo CSV. Los 131 bytes previos y el hash de la configuración coincidieron. La unidad se detuvo y desapareció del gestor. |
| Instalar y ejecutar el servicio de sistema, reiniciar la Pi y comprobar el histórico tras el arranque | **Aprobado en la Pi con el paquete real.** Una autenticación interactiva permitió ejecutar `make -C linux install`, `systemd-sysusers` y `systemd-tmpfiles`. El proceso `envmon` tenía `/usr` de solo lectura y las rutas de prueba de configuración e histórico en lectura y escritura bajo `ProtectSystem=strict`. Tras el reinicio se verificó un boot ID nuevo, el arranque automático con PID 523 y la conservación del CSV anterior con 33 lecturas nuevas. Tras `SIGKILL`, systemd cambió al PID 682 y reabrió PL011 en 2.792 ms. Conservó el CSV anterior, agregó 21 lecturas y mantuvo el hash de la configuración. |

La evidencia de instalación y supervisión se conservó en `C:/dev/7mo/Linux/evidencia-envmond-autonomo-20261129/systemd-privado.tar.gz`, con SHA-256 `17464022c07b49b055caee3184d48fda7c2b578c7f629ba747b39d60dc678b5b`.

## Ensayos largos

- **Memcheck sobre UART virtual, 1.800 s.** `make -C source/linux integracion-larga DURACION=1800 CC=gcc` aprobó 4/4 comprobaciones en la Pi ARMv6. El simulador recibió 1.803 latidos. `envmond` aceptó 680 tramas y contabilizó 10 errores de checksum de las tramas defectuosas que el simulador introdujo. Memcheck 3.24.0 informó 0 errores, 0 bytes vivos al salir y 10 reservas y 10 liberaciones. `socat`, Valgrind y los símbolos del cargador se usaron desde un directorio privado. La corrida comparte placa con parte de la medición de recursos. Archivo `valgrind-1800.tar.gz`, SHA-256 `bc94026e55802f2ce502209538db01ac81c618d7336671c7ebcea25af93b6a04`.
- **Recursos con UART física, 3.600,004 s.** El mismo PID 6303 ejecutó `envmond` directamente, sin instrumentar. En 720 muestras de `/proc`, la CPU media fue 0,1372 % de un núcleo y tanto RSS como VmHWM fueron 1.548 KiB. Los dos valores cumplieron el presupuesto de desarrollo. Aceptó 3.967 tramas, con cero errores de checksum, de trama, desconocidas y pérdidas. El histórico guardó 3.606 ENV en 61 filas, todas con las lecturas sintéticas esperadas. Archivo `recursos-3600.tar.gz`, SHA-256 `457db4ab847f82cfa4e8c0b54198874c28c11ec64b786349e5e819913103751d`.

Los archivos se encuentran en `C:/dev/7mo/Linux/evidencia-envmond-autonomo-20261129/`.

## Diagnóstico UART y cierre

La primera ejecución del capturador terminó porque el kernel no expone `/proc/PID/task/PID/children`. Se repitió el ensayo localizando al hijo de strace con `pgrep -P`. En **1.800,002 s** se capturaron **66.879 bytes**, 1.803 ENV sintéticas y 180 STA de firmware `0.3.90`. El daemon y la reproducción con el parser de `ef7462e` coincidieron en 1.983 tramas aceptadas, cero errores de trama y checksum, cero tipos desconocidos y cero saltos de secuencia. Se guardaron las lecturas originales de strace y sus tiempos. El control con una ENV truncada detectó el error de trama y el salto esperado.

Los contadores PL011 se leyeron 31 veces con `TIOCGICOUNT`. Los deltas de errores de encuadre, paridad, break y ambos tipos de desbordamiento fueron cero. El contador acumulado de overrun ya marcaba 2 al iniciar y permaneció en 2. La incidencia histórica no se reprodujo y esas dos cuentas acumuladas no permiten atribuirle una causa. Evidencia en `uart-fisica-1800.tar.gz`.

Tras la prueba real, `envmond.service` quedó instalado con `ActiveState=inactive` y `UnitFileState=disabled`, y el auxiliar de verificación de arranque quedó ausente e inactivo. Se retiró la sobreescritura temporal de la unidad. La PL011 quedó libre. Los directorios por defecto `/etc/envmon` y `/var/lib/envmon` quedaron vacíos. El histórico de banco se conserva en `/var/lib/envmond-banco-sintetico` y en los archivos de evidencia. El paquete `systemd-sistema.tar.gz` incluye los logs de instalación y arranque y los CSV antes y después. Los paquetes tienen un archivo SHA-256 adjunto.

Estos resultados son de desarrollo. La matriz de verificación formal conserva sus estados. Quedan pendientes el sensado con el DHT11 y las verificaciones físicas que requieren instrumentos u operador.

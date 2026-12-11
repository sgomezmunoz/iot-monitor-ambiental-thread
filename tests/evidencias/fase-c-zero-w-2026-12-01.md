# Fase C en la Raspberry Pi Zero W — 2026-12-01

Ejecución de desarrollo en la Raspberry Pi Zero W Rev 1.1 (ARMv6, Raspberry Pi OS de 32 bits) y la NUCLEO-L432KC con DHT11 físico. El binario de `envmond 0.3.0` se compiló en la placa desde `4bbc2a277d17181d015d379dfb4620912dd59860`. Las revisiones de la Fase B y la regresión anterior con UART virtual están registradas por separado. [Banco ARMv6 anterior](zero-w-armv6.md)

## Compilación e instalación

- `make -C linux clean all check CC=gcc` compiló el binario ELF32 ARM EABI5, ARMv6 hard-float y pasó siete pruebas PTY. `envmond` y el probe se compilaron con `-Werror`. CivetWeb se compiló con las opciones de advertencia de su regla en esa revisión.
- Se comprobó que `/dev/serial0` resolvía a `/dev/ttyAMA0` y que la UART estaba libre de consola y de otros procesos antes de la prueba. El sondeo de 19 s recibió seis ENV válidas, dos STA `0.3.0` y una trama inválida, sin saltos de secuencia. Tras el arranque definitivo se observó otra trama inválida, también sin pérdidas.
- La lectura de 12.632 bytes de flash por ST-LINK coincidió con el SHA-256 del binario DHT11 corregido. La STM32 no se reprogramó durante el despliegue.
- `make install`, sysusers, tmpfiles y systemd instalaron el binario, la unidad y las vistas. Se respaldaron las rutas previas de configuración y datos. Las pruebas usaron rutas aisladas y credenciales temporales. Tras la prueba se retiró la configuración temporal y se conservó el CSV aislado. La unidad de producción quedó activa, habilitada y en bring-up, con los datos de producción separados.

## Validación con hardware

| Ensayo | Resultado y límites de la ejecución |
|---|---|
| Bring-up y formulario | Chrome mostró el formulario y la validación de campos. Una petición inválida reportó siete errores de campo. El POST correcto pasó a modo normal en 0,161 s. Se comprobó HTTP 409 al repetir el POST en modo normal. |
| Dashboard e histórico | Chrome mostró mediciones reales, gráficas SVG y una tabla basada en el CSV. Una vista emulada de 390 px no tuvo desplazamiento horizontal de página. El CSV aislado conservado en el cierre contiene 65 filas. |
| Ajustes y alarma | Se verificó HTTP 401 y el rechazo visible de una contraseña incorrecta en Chrome. El cambio válido se aplicó en 0,27 s. Con el sensor real, reducir el máximo de temperatura activó SYS 2 en 14,707 s. Al restituir los umbrales, SYS 1 regresó en 2,763 s. Quedan pendientes la perturbación física controlada y la observación del LED para PI-09. |
| Diagnóstico | CPU frente a `top` dentro de 1,8 puntos y memoria disponible frente a `free` dentro de 2,22 puntos en las muestras registradas. RSS igual a `/proc`. Los contadores de red quedaron entre las lecturas antes y después de `/proc/net/dev`. Los puertos coincidieron con `ss -4`. La API omite los sockets IPv6 listados por `ss`. La API mostró 11 descriptores y una lectura posterior de `/proc/<pid>/fd` mostró 9. En una ventana de CPU no sincronizada, el promedio de `/proc/stat` difirió 27,07 puntos de la API. En esa misma captura la diferencia con `top` fue 1,8. |
| Sin Internet | Las vistas, recursos y API respondieron con datos reales en un espacio de red con solo loopback y sin rutas externas IPv4 o IPv6. Chrome cargó las vistas al bloquear solicitudes externas y no intentó ninguna. Queda pendiente PS-10 con un celular físico en una red aislada. |
| Recuperación y persistencia | Tras SIGKILL cambió el PID y HTTP volvió en 1,950 s. La configuración conservó su huella, el prefijo CSV permaneció intacto y el archivo creció de 203 a 254 bytes. Tras un arranque real se constató la unidad activa y habilitada y el CSV aislado conservó su huella. |

## Medición de una hora

Durante 3.600,1815 s en modo normal se conservó el mismo PID. Se hicieron 3.601 consultas a estado, 1.801 a diagnóstico, 61 al dashboard y 61 al histórico. Se registró `top -b` cada minuto y no hubo fallos de muestreo.

| Indicador | Medido | Referencia |
|---|---|---|
| CPU media del proceso | 0,624 % con ticks de `/proc/<pid>/stat` | RNF-11 y PS-09: ≤ 5 % |
| RSS máximo del proceso | 2.188 KiB, con un mínimo de 2.032 KiB | RNF-11 y PS-09: ≤ 8 MB |
| UART | 1.563 tramas RX válidas, 3.600 TX, cero errores de trama o checksum y cero pérdidas | Contadores de `/api/diagnostico` |
| Sensor | 1.203 secuencias ENV distintas observadas. El contador acumulado de STA pasó de 37 a 38. Ninguna consulta de estado careció de medición válida en el muestreo | `/api/estado` y `/api/diagnostico` |

El muestreador guardó la hora completa y falló al resumirla porque la primera respuesta aún no contenía STA. Se reconstruyó el resumen desde las muestras. La primera STA, a los 4,018 s, tenía el mismo contador de sensor (37) que antes de SIGKILL. Los resultados cumplen el umbral de recursos en este ensayo. La verificación formal de PS-09 conserva su estado.

## Huellas de los originales

Los archivos originales se conservan en el banco local. Las huellas identifican los archivos que sustentan este registro y el binario instalado.

| Archivo o dato | SHA-256 |
|---|---|
| Binario `envmond` instalado | `fd984a597d2b5c42dbbad1015427be21e684e5d5890a6a6f1d653525463f0434` |
| Flash STM32 leída | `52a1083770a7756100008d63a09623e60d98d7dc96d01c11536b4fd8fedb27e6` |
| `build.log` | `986994c7f5bfc34a01ef1fcef454ba0100cbc712553a74956178eb55ed4cc48e` |
| `hora-muestras.jsonl` | `de889f460028ac857e8bddf15e9303fab6cb416cb71057964a2ed56509694655` |
| `hora-resumen.json` | `f95adcd9d18eb178510f21283fb309fd9b8b212cca21b133a44ad9e1204d4bb6` |
| CSV aislado | `d9012a0e190f3100e3817fa8980bb16da958ab9ec8eaeae3467429568f4dfc74` |
| `arranque-final.log` | `09af071b90d136edb25c52c96554f99bfaafc2e5a27e6c915d129c503e225138` |

Siguen abiertos el primer acceso con dirección fija (RF-46), la comparación del DHT11 con instrumento de referencia y las verificaciones cruzadas consignadas en la [matriz](../../docs/matriz-verificacion.md).
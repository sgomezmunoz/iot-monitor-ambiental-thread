# Análisis de requerimientos

Versión: 0.4 (propuesta de adaptación al DHT11, revisión del equipo pendiente)

Cada requerimiento tiene un identificador único que se usa en la [matriz de verificación](matriz-verificacion.md). Los marcados como **(curso)** cubren los elementos mínimos que exige el enunciado.

**Prioridad:** **Debe** = sin esto el producto no se entrega · **Debería** = se implementa si el cronograma lo permite; si se recorta, se documenta.
**Verificación:** **P** = prueba (unitaria o de integración, con criterio numérico) · **D** = demostración (se observa el comportamiento) · **I** = inspección (revisión de código, archivos o del montaje) · **A** = análisis (cálculo o medición indirecta).

## 1. Alcance

Incluido: seguimiento del **aire en un solo gabinete documental pequeño** con DHT11; medición de temperatura y humedad relativa, registro histórico, interfaz web local, indicadores LED, bring-up, factory reset, instrumentación y carcasa. Perfil de umbrales **sugerido y editable**: 18–22 °C y 35–50 % HR ([fuentes](criterios-conservacion.md)).

Fuera de alcance: CO₂, presión, calidad del aire, actuadores (ventiladores, relés), nube, aplicación móvil, notificaciones externas, batería, control climático, humedad interna del papel, detección de moho o deterioro y representar diferentes zonas con una única sonda.

**Justificación:** NEDCC 2.1 y Library of Congress sustentan el perfil sugerido; NEDCC 2.2 sustenta la monitorización, sin establecer un intervalo universal. 3 s en modo normal DHT11 V1.3 (RF-01), 60 s de registro (RF-21), 5 lecturas y 0,5 °C / 2 puntos HR de histéresis (RF-24) son **decisiones de ingeniería**, no límites normativos. La tolerancia RNF-07 no permite garantizar condiciones reales cerca del umbral: [criterios-conservacion.md](criterios-conservacion.md).
## 2. Actores y casos de uso

| Actor | Descripción |
|---|---|
| Usuario final | Persona responsable de consultar las condiciones de un gabinete documental sin conocimientos de Linux embebido. |
| Administrador | Quien instala el equipo: hace el bring-up y ajusta los umbrales. Conoce la contraseña. |
| Soporte técnico | Revisa la página de diagnóstico cuando algo falla. |

| ID | Caso de uso | Actor | Resultado | Requerimientos |
|---|---|---|---|---|
| UC-01 | Configurar un equipo nuevo (bring-up) | Administrador | El equipo queda configurado y en funcionamiento normal, siguiendo solo el manual | RF-40 a RF-46 |
| UC-02 | Consultar la medición actual | Usuario final | Ve temperatura, humedad y estado, en la web o en los LED | RF-30, RF-31 |
| UC-03 | Consultar el historial | Usuario final | Ve la gráfica de las últimas horas y días | RF-21, RF-22, RF-30 |
| UC-04 | Enterarse de una alarma | Usuario final | El LED y la web indican que una variable está fuera de rango | RF-23, RF-24, RF-31 |
| UC-05 | Cambiar los umbrales | Administrador | Los nuevos umbrales se aplican sin repetir el bring-up | RF-32 |
| UC-06 | Diagnosticar una falla | Soporte técnico | Identifica si el problema es el sensor, la UART, el STM32 o Linux | RF-60 a RF-64 |
| UC-07 | Restablecer de fábrica | Administrador | El equipo vuelve al bring-up sin configuración ni historial | RF-50 a RF-55 |

## 3. Requerimientos funcionales

**Cambio de sensor (propuesta de revisión):** RF-01/02/03/04/63 y RNF-07 se adaptan al DHT11 disponible. Se mantiene el contrato de campos UART/HTTP; los nuevos tiempos, tolerancias y su aceptación requieren revisión cruzada y ensayos físicos. RF-24 conserva la histéresis definida, cuya utilidad con la resolución real del DHT11 debe comprobarse. RF-25 mantiene 5 s desde la última medición válida; una trama explícitamente inválida invalida de inmediato.

### Sensado y firmware (STM32)

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-01 | El STM32 mide temperatura y humedad relativa con un DHT11 V1.3 cada 3 s (modo normal); modo sintético de ensayo a 1 Hz sin sensor. **(curso)** | Debe | P | PU-02, PI-02 |
| RF-02 | El STM32 verifica la suma de comprobación de los cuatro bytes del DHT11, el formato y el rango; las lecturas inválidas se señalan sin valores numéricos. | Debe | P | PU-01 |
| RF-03 | El STM32 detecta en ≤ 4 s que el sensor no responde, lo reporta (estado ≠ 0) y reintenta la comunicación sin reiniciarse. | Debe | P | PI-05 |
| RF-04 | Al reconectar el sensor, el STM32 vuelve a entregar lecturas válidas en ≤ 7 s, sin intervención del usuario. | Debe | P | PI-05 |
| RF-05 | El STM32 tiene un watchdog independiente (IWDG) que lo reinicia si el lazo principal se bloquea, y reporta la causa del último reset. | Debe | P | PI-06 |
| RF-06 | El STM32 sigue midiendo y transmitiendo aunque no reciba latido de Linux. | Debe | P | PI-12 |
| RF-07 | El STM32 reporta en `STA` su propia instrumentación: tiempo máximo de una iteración del lazo principal y pila libre mínima observada. | Debería | P | PI-16 |

### Comunicación SBC–microcontrolador

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-10 | La Raspberry Pi Zero W y el STM32 se comunican por una UART dedicada según [protocolo-uart.md](protocolo-uart.md). **(curso)** | Debe | P | PU-03, PI-03 |
| RF-11 | Ambos lados validan el checksum de cada trama y descartan las inválidas sin bloquearse. | Debe | P | PU-04, PU-05 |
| RF-12 | Linux detecta tramas perdidas a partir del consecutivo `seq`. | Debe | P | PU-06 |
| RF-13 | Linux envía un latido (`SYS`) cada segundo con el estado del sistema. | Debe | P | PI-04 |

### Servicio Linux, registro y alarmas

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-20 | El servicio Linux (`envmond`) arranca automáticamente y un mecanismo de supervisión compatible con la imagen lo reinicia si termina inesperadamente; un script de inicio simple no basta. | Debe | P | PI-07 |
| RF-21 | El servicio guarda en almacenamiento persistente el promedio, el mínimo y el máximo de cada intervalo de registro (60 s por defecto, configurable entre 60 y 3600 s). | Debe | P | PU-09 |
| RF-22 | Los registros rotan a diario y se conserva una cantidad configurable de días (7 por defecto, de 1 a 30). | Debería | P | PU-11 |
| RF-23 | El servicio compara mediciones válidas con los límites **configurados para el gabinete** y señala una **desviación ambiental** en la web y los LED; no declara daño documental. | Debe | P | PI-09 |
| RF-24 | La alarma se activa cuando la variable lleva 5 lecturas nuevas, válidas y consecutivas fuera de rango (≈12–15 s a 3 s; una interrupción de la racha impide contarla como consecutiva) y se desactiva cuando vuelve al rango con una histéresis de 0,5 °C o 2 % HR, para evitar que parpadee en el límite. | Debería | P | PU-13 |
| RF-25 | Si llega una ENV inválida o no hay una nueva medición válida en los últimos 5 s, la web muestra "sin datos" en lugar del último valor. | Debe | P | PI-05 |

### Interfaz de usuario

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-30 | La interfaz web muestra la medición actual, el historial (gráfica de al menos 24 h) y el estado del dispositivo. **(curso)** | Debe | P | PI-08 |
| RF-31 | Los LED del STM32 indican los estados definidos en el protocolo (§5), con las frecuencias y la prioridad allí definidas. **(curso)** | Debe | P | PI-13 |
| RF-32 | Después del bring-up, el nombre y los umbrales se pueden cambiar en una página de ajustes que pide la contraseña de administrador. Las demás páginas son de solo lectura y no la piden. | Debería | P | PU-15, PI-14 |

### Bring-up (curso)

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-40 | Si no existe configuración, el equipo arranca en modo bring-up y lo indica con el LED verde parpadeando a 1 Hz. | Debe | P | PB-01, PF-05 |
| RF-41 | En bring-up, la web muestra nombre del gabinete/equipo, contraseña, hora/NTP, intervalo y umbrales **editables**; propone como perfil inicial **18–22 °C y 35–50 % HR** para papel. Cualquier otra página redirige a este formulario. | Debe | D | PB-01, PB-03 |
| RF-42 | La configuración se valida antes de guardarla: rangos de cada campo, mínimo < máximo y contraseña de al menos 8 caracteres. Un error se muestra junto al campo que lo causó. | Debe | P | PU-14, PB-02 |
| RF-43 | La configuración se guarda con archivo temporal, `fsync`, `rename` y sincronización del directorio cuando proceda; un corte de energía no debe dejar una configuración truncada en el sistema de archivos validado. | Debe | P | PU-07, PB-04 |
| RF-44 | Al guardar la configuración, el equipo pasa a funcionamiento normal en ≤ 5 s, sin reiniciarse ni reinstalar nada. | Debe | P | PB-03 |
| RF-45 | El manual de usuario describe el bring-up paso a paso para un usuario no experto. | Debe | D | PB-05 |
| RF-46 | La dirección para entrar al bring-up es fija y conocida de antemano: aparece en el manual y en una etiqueta en la carcasa. El usuario no tiene que averiguar la IP del equipo. | Debe | P | PB-06 |

### Factory reset (curso)

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-50 | El factory reset se activa **solo** con el botón físico conectado al STM32, mantenido presionado 10 s. No hay opción de reset en la web. | Debe | P / I | PF-02 |
| RF-51 | Mientras el botón está presionado, los LED parpadean a 5 Hz. Si se suelta antes de 10 s, no ocurre nada. | Debe | P | PU-10, PF-01 |
| RF-52 | El reset borra la configuración y los registros, y el equipo vuelve al modo bring-up (RF-40). | Debe | P | PF-02, PF-05 |
| RF-53 | Antes de confirmar el reset se persiste `reset.pending`; un arranque con ese marcador reanuda el borrado de historial y configuración antes de habilitar la web. Si el corte ocurre antes de persistirlo, se conserva el estado anterior. El mecanismo se verifica en la microSD real. | Debe | P | PU-12, PF-03 |
| RF-54 | Si Linux no confirma el reset (`ACK`) tras 5 intentos, el STM32 lo indica con los LED. | Debe | P | PF-04 |
| RF-55 | Desde que se cumplen los 10 s del botón hasta que el equipo está en bring-up pasan ≤ 30 s. | Debería | P | PF-02 |

### Instrumentación soft (curso)

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RF-60 | La página de diagnóstico muestra el uso de CPU, el uso de memoria y el espacio libre en el almacenamiento, y se actualiza cada ≤ 2 s. | Debe | P | PU-08, PI-10 |
| RF-61 | La página de diagnóstico muestra los bytes de red de entrada y salida por interfaz, y los puertos TCP/UDP en escucha con el proceso que los usa. | Debe | P | PU-08, PI-10 |
| RF-62 | La página de diagnóstico muestra el acceso a periféricos: bytes y tramas UART recibidas y enviadas, errores de checksum y de trama, tramas perdidas y tiempo desde la última trama. | Debe | P | PU-05, PI-10 |
| RF-63 | La página de diagnóstico muestra los datos del STM32: uptime, fallas de comunicación del DHT11 (estados 1 y 2) (campo legado `err_i2c`), causa del último reset, versión de firmware y la instrumentación de RF-07. | Debe | P | PI-10, PI-16 |
| RF-64 | La página de diagnóstico muestra el consumo del propio `envmond`: memoria residente (RSS), CPU y descriptores abiertos. | Debería | P | PI-15 |

## 4. Requerimientos no funcionales

| ID | Requerimiento | Prioridad | Verif. | Pruebas |
|---|---|---|---|---|
| RNF-01 | El software de Linux se escribe en C y lee las métricas directamente de `/proc` y `/sys`, sin intérpretes (Python, Node) ni frameworks pesados. | Debe | I | PS-05 |
| RNF-02 | El firmware se escribe en C para el NUCLEO-L432KC o, como alternativa según disponibilidad, el NUCLEO-L412KB. Se valida la placa elegida. | Debe | I | PS-05 |
| RNF-03 | El servicio Linux no tiene fugas de memoria (verificado con Valgrind en el build de host). | Debe | P | PI-11 |
| RNF-04 | El sistema funciona sin intervención durante al menos 24 h continuas. | Debe | P | PS-01 |
| RNF-05 | El sistema se alimenta con una sola fuente USB de 5 V. *(Confirmar si una fuente alimenta ambas placas o si se usan dos.)* | Debe | A | PS-06 |
| RNF-06 | El calor de las placas no sesga la medición más de 0,5 °C (sensor separado o en zona ventilada); verificar con instrumento de referencia de resolución e incertidumbre adecuadas, no solo con DHT11. | Debe | P | PS-03 |
| RNF-07 | Objetivo de ensayo provisional con DHT11: diferencia absoluta ≤2 °C y ≤5 puntos porcentuales de HR frente a instrumento de referencia, en condiciones de laboratorio documentadas. No es garantía de exactitud a cualquier temperatura o tensión; confirmar referencia, variante y revisión del equipo. | Debe | P | PS-02 |
| RNF-08 | Para reducir el desgaste de la microSD, no se escribe en el almacenamiento persistente más de una vez por minuto en funcionamiento normal. | Debe | A | PS-04 |
| RNF-09 | La carcasa es un prototipo (PLA, madera, cartón u otro material) que deja accesibles el botón de reset, los LED y la alimentación, sin tapar la antena Wi-Fi con metal, y protege el botón de pulsaciones accidentales. **(curso)** | Debe | I | PS-07 |
| RNF-10 | Desde que se conecta la alimentación hasta que la web responde y los LED muestran el estado pasan ≤ 90 s. | Debería | P | PS-08 |
| RNF-11 | En funcionamiento normal, `envmond` usa ≤ 8 MB de memoria residente y ≤ 5 % de CPU en promedio. | Debería | P | PS-09 |
| RNF-12 | La web funciona sin conexión a internet (sin CDN ni recursos externos) y se ve correctamente en el navegador de un celular. | Debe | P | PS-10 |
| RNF-13 | El firmware ocupa ≤ 50 % de la flash y ≤ 50 % de la RAM de la placa seleccionada (L432KC: 256/64 KiB; L412KB: 128/40 KiB). | Debería | A | PS-11 |

## 5. Trazabilidad con los elementos mínimos del curso

| Elemento del enunciado | Requerimientos |
|---|---|
| Comunicación SBC–microcontrolador | RF-10 a RF-13 |
| Sensado de una variable física | RF-01 a RF-04 |
| Bring-up con manual de usuario | RF-40 a RF-46 |
| Factory reset | RF-50 a RF-55 |
| Interfaz: LED + seguimiento web | RF-30, RF-31 |
| Carcasa prototipo | RNF-09 |
| Instrumentación: memoria, periféricos, CPU | RF-07, RF-60, RF-62 a RF-64 |
| Instrumentación de red: datos de entrada/salida, puertos | RF-61 |
| Lenguajes compilados, pocas capas, bajo consumo de recursos | RNF-01, RNF-02, RNF-11, RNF-13 |

## 6. Decisiones abiertas

| Tema | Opciones | Propuesta | Se decide con |
|---|---|---|---|
| Servidor HTTP | Biblioteca embebible en C con licencia compatible con GPL-3.0 o servidor ligero alternativo | **Decidido (Mateo, 2026-11-27; integrado en la Fase C):** CivetWeb (MIT), vendorizado en `linux/third_party/civetweb/` en el commit `3309a6ca` (correcciones de seguridad posteriores a v1.16; `VERSION` explica por qué no la release ni el commit siguiente), compilado sin SSL, CGI ni subida de archivos y con 2 hilos de trabajo dentro de `envmond`. Se descartaron Mongoose (GPLv2/comercial) y un servidor propio. **Medición de desarrollo en la Raspberry Pi Zero W:** la Fase C en `4bbc2a2` registró 2.188 KiB de RSS máximo y 0,624 % de CPU media en una hora con DHT11 real. PS-09 conserva su estado formal ([despliegue de Fase C](../tests/evidencias/fase-c-zero-w-2026-12-01.md)) | Mateo |
| Acceso en el bring-up (RF-46) | Con la **Raspberry Pi Zero W** (sin Ethernet; un solo micro-USB de datos): a) **punto de acceso Wi-Fi propio** en bring-up con IP fija y DHCP para el cliente; b) **red USB** (*gadget* Ethernet con `dtoverlay=dwc2`) con IP fija. Se descartan la Ethernet directa (no hay puerto) y DHCP del router + mDNS (sin SSID ni contraseña el equipo no puede unirse al router) | **Recomendada a)**: funciona con cualquier computador o celular sin drivers ni IP manual (PB-06). b) choca con PB-06 en Windows, que no siempre reconoce el *gadget* RNDIS/ECM sin instalar un driver. **Decisión pendiente con Andrew.** **Pendiente también:** cómo se une el equipo a la red del gabinete tras el bring-up (mantener el AP o agregar SSID y contraseña a la configuración, lo que cambiaría RF-41 e `interfaces.md` §3). Análisis en `guia-envmond.md` §7.5 | Mateo + Andrew; PI-01, PB-06 |
| Hora | La Raspberry Pi Zero W no tiene RTC; NTP o hora del navegador en el bring-up | **Resuelto:** la Zero W no tiene RTC ([tests/evidencias/zero-w-armv6.md](../tests/evidencias/zero-w-armv6.md)); se mantiene NTP si hay red y, si no, la hora del navegador al guardar el formulario. Los registros sin hora válida se marcan | PI-01 |
| Hash de la contraseña | `crypt()` de la libc con SHA-512 (`$6$`) o una biblioteca | **Decidido (Mateo, 2026-11-27):** `crypt()` con SHA-512 (`$6$`) y sal de 16 caracteres obtenida con `getrandom`; no agrega dependencias además de `libcrypt`. **Resuelto:** `crypt` con `$6$` comprobado en la Raspberry Pi Zero W; la integración 83/83, que incluye el bring-up con contraseña, corrió en la placa ([tests/evidencias/zero-w-armv6.md](../tests/evidencias/zero-w-armv6.md)) | Mateo |
| Aviso web → `envmond` | HTTP embebido en `envmond` o servicio separado con IPC | Si corre dentro de `envmond`, el manejador aplica la configuración sin `SIGHUP`; coordinar el contrato con Juan Fernando. | Mateo + Juan Fernando |
| Valgrind y SystemTap en la Raspberry Pi Zero W | Disponibles en la imagen, o solo en el host | **Resuelto:** Valgrind (Memcheck) comprobado en la placa: 30 min con UART virtual sin errores y la integración 38/38 bajo Memcheck ([tests/evidencias/zero-w-armv6.md](../tests/evidencias/zero-w-armv6.md)). SystemTap no se usó. El build de host x86 con puerto serie virtual (`socat`) sigue como verificación principal; en la placa también sirven `/proc/<pid>/status` y `strace` | Juan Fernando |
| Pines de la UART | PL011 de la Raspberry Pi Zero W en GPIO14/TXD0 (pin físico 8) y GPIO15/RXD0 (pin físico 10), y USART1 del NUCLEO (PA10/PA9) | **Resuelto en el banco:** `/dev/serial0 → /dev/ttyAMA0`, 115200 8N1, `root:dialout` `0660`; `enable_uart=1`, `uart_2ndstage=0` y `dtoverlay=disable-bt` en `/boot/firmware/config.txt`, consola serie retirada de `cmdline.txt` y `console=tty1` conservada. Ver [hardware/README.md](../hardware/README.md) y [linux/README.md §6](../linux/README.md#6-servicio-envmond-compilación-pruebas-e-instalación) | PI-01 |
| Alimentación | Una fuente para las dos placas o dos fuentes | Medir el consumo (PS-06) antes de decidir | PS-06 |

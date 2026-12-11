# Guía de estudio de `envmond`

Versión: Fase C (web: `web`, `puente`, `http` con CivetWeb y páginas de bring-up y ajustes) sobre la Fase B (servicio: `uart`, `reset`, `servicio`, `envmond`, systemd) y la Fase A (lógica: `config`, `alarm`, `logger`) · 2026-11-29.

Esta guía explica **qué hace** el servicio Linux `envmond`, **por qué** está hecho así y **qué alternativas** se descartaron, para poder defenderlo en la sustentación. Las fuentes de verdad siguen siendo [requerimientos.md](requerimientos.md), [arquitectura.md](arquitectura.md), [interfaces.md](interfaces.md) y [protocolo-uart.md](protocolo-uart.md); aquí no se define nada nuevo del contrato.

## 1. Qué es `envmond` en una frase

Un único proceso en C que corre en la SBC (**Raspberry Pi Zero W Rev 1.1** con Raspberry Pi OS de 32 bits: ARMv6 de 32 bits hard-float, un núcleo a 1 GHz y 512 MB), con un hilo de servicio (más dos hilos HTTP de CivetWeb, §6.1 y §7): lee las tramas del STM32 por UART, valida cada medición, decide si hay alarma, guarda el historial agregado en la microSD, guarda la configuración del bring-up y la sirve por web.

## 2. Módulos

| Módulo | Estado | Qué hace | Por qué así |
|---|---|---|---|
| `parser` | Integrado (PR #5) | Convierte bytes de la UART en mensajes `ENV`/`STA`/`BTN`, cuenta errores y tramas perdidas por `seq` | No hace E/S ni usa memoria dinámica: se prueba con vectores, sin hardware |
| `metrics` | Integrado (Juan Fernando) | Lee CPU, memoria, red y puertos de `/proc` y `/sys` | RNF-01: sin intérpretes; rutas inyectables para PU-08 |
| `config` | **Fase A** | Valida el formulario, guarda y carga `/etc/envmon/config`, calcula y verifica el hash de la contraseña | El archivo es la única fuente del modo (bring-up o normal); el guardado no puede dejarlo truncado (RF-43) |
| `alarm` | **Fase A** | Decide si la medición es válida y fresca ("sin datos") y si hay alarma de temperatura o de HR | Lógica pura con reloj inyectado: se prueban segundos y minutos en microsegundos |
| `logger` | **Fase A** | Agrega las lecturas por intervalo (promedio, mínimo, máximo) y escribe una fila por intervalo en un CSV diario; aplica la retención | Escribir cada lectura gastaría la microSD (RNF-08) |
| `uart` | **Fase B** | Abre el puerto a 115200 8N1 en modo crudo y no bloqueante; arma `$<carga>*CS\r\n` y encola la salida | `poll` necesita un descriptor que nunca bloquee; la salida se vacía con `POLLOUT` |
| `reset` | **Fase B** | Marcador `reset.pending` durable y borrado idempotente (RF-52, RF-53) | Que un corte en cualquier punto deje un estado coherente (PU-12) |
| `servicio` | **Fase B** | Núcleo: modos bring-up, normal y reset; `SYS` cada 1 s; `BTN`/`ACK`; instantánea para `/api/estado` | Sin E/S directa ni relojes propios: se prueba entero con relojes simulados |
| `envmond.c` | **Fases B y C** | `main`: opciones, `signalfd`, lazo `poll`, reapertura de UART y arranque HTTP | El lazo coordina la E/S, `servicio` mantiene el estado y `puente` comunica con HTTP |
| `web` | **Fase C** | Funciones puras de la API: JSON con escape, formulario urlencoded con límites, `Origin`, límite de intentos, historial desde los CSV | Sin CivetWeb ni hilos: se prueba con CMocka como el resto (13 pruebas) |
| `puente` | **Fase C** | Vista del estado y buzón de pedidos entre el lazo y los hilos HTTP | El lazo sigue siendo el único dueño del estado (§7.2) |
| `http` (CivetWeb) | **Fase C** | Rutas de [interfaces.md §2bis](interfaces.md), redirecciones del bring-up, cabeceras de seguridad | Solo despacha y responde; la lógica está en `web` y `puente` |
| Páginas (`linux/www/`) | **Fase C** | `bringup.html`, `ajustes.html`, el dashboard (`index.*`) y `diagnostico.*` | JS y CSS en archivos propios por la CSP (§7.6); el dashboard parte del diseño de Juan Fernando |

### 2.1 `config`

**Qué guarda.** Las nueve claves de [interfaces.md §3](interfaces.md): nombre, `admin_hash`, ntp, intervalo, cuatro umbrales y retención. Los umbrales se manejan en **centésimas enteras** (igual que el parser): `18.0` → `1800`. Así no hay coma flotante ni dependencia del *locale* (en un *locale* español `strtod` esperaría coma).

**Validación (RF-42, PU-14).** `config_desde_formulario` revisa **todos** los campos y devuelve un motivo por campo, para que la web muestre cada error junto a su campo:

```c
config_motivo_t m[CONFIG_N_CAMPOS];
int errores = config_desde_formulario(&form, &cfg, m);
/* m[CONFIG_CAMPO_TEMP_MAX] == CONFIG_MOTIVO_ORDEN si mín >= máx */
```

| Campo | Regla |
|---|---|
| Nombre | 1 a 40 bytes; letras (incluidas las latinas acentuadas en UTF-8), dígitos, espacio y `-_.()`. Se rechazan `=`, saltos de línea, control y `<>&"'` |
| Contraseña | 8 a 64 bytes, sin caracteres de control |
| NTP | Vacío (sin NTP) o nombre de host válido |
| Intervalo | 60 a 3600 s (RF-21) |
| Temperatura | −20 a 60 °C (rango del DHT11 V1.3); mín < máx y máx − mín ≥ 1,0 °C |
| HR | 5 a 95 % (rango del DHT11 V1.3); mín < máx y máx − mín ≥ 4 puntos |
| Retención | 1 a 30 días (RF-22) |

El error de "mín ≥ máx" (`ORDEN`) y el de rango demasiado estrecho (`ESTRECHO`) se marcan en el campo **máximo**.

**Rango mínimo (decisión de validación de Mateo).** Se exige `máx − mín ≥ 2 × histéresis` de RF-24 (1,0 °C y 4 puntos de HR). Con un rango menor, la banda de desactivación `[mín + h ; máx − h]` queda vacía y la alarma no se apagaría nunca. Ejemplo: con 20,0–20,5 °C haría falta una lectura ≥ 20,5 y ≤ 20,0 a la vez. No es una cifra de conservación; se deriva de la histéresis. Por qué se rechazan `=` y saltos de línea: el archivo es `clave=valor` por línea; un nombre con `\n` permitiría inyectar otra clave. `<>&"'` se rechazan para no tener que escapar el nombre en HTML.

**Carga estricta.** `config_cargar` devuelve `OK`, `NO_EXISTE` (modo bring-up), `INVALIDA` o `ERROR_IO`. Es inválido un archivo que no termina en `\n`, al que le falta una clave, con una clave repetida o desconocida, o con un valor fuera de rango. Con `INVALIDA` el equipo entra en bring-up, **no borra el archivo** y deja el motivo en el log (decisión de Mateo: se conserva la evidencia).

**Hash (RF-32, PU-15).** `crypt()` de la libc con SHA-512: `$6$` + sal de 16 caracteres sacados de `getrandom` + resumen de 86 caracteres. La verificación recalcula `crypt(clave, hash)` y compara en tiempo constante (sin `strcmp`, que se detiene en la primera diferencia).

### 2.2 `alarm`

Recibe cada `ENV` aceptada por el parser y el tiempo monotónico en ms; no lee el reloj ni hace E/S.

- **Activación (RF-24):** cada variable tiene una racha. Una lectura fuera de rango (`v < mín` o `v > máx`; los límites cuentan como dentro) suma 1; con **5** se activa.
- **La racha se interrumpe** con una lectura en rango, una `ENV` inválida (estado 1, 2 o 3) o un hueco de `seq`. Un `seq` repetido no es una lectura nueva y se ignora. El paso 99999999 → 0 es consecutivo.
- **Desactivación con histéresis (RF-24):** la alarma solo se apaga cuando el valor vuelve a `[mín + 0,5 °C ; máx − 0,5 °C]` (o ±2 puntos de HR).

```c
if (v < min || v > max) { if (++racha >= 5) activa = true; }
else { racha = 0; if (activa && v >= min + h && v <= max - h) activa = false; }
```

- **Resolución del DHT11:** el DHT11 entrega grados y porcentajes **enteros**. Con máximo 22 °C, una lectura de 22 °C está en rango pero no supera la histéresis (22 > 21,5), así que la alarma sigue; con 21 °C se apaga. En la práctica los 0,5 °C se comportan como **un escalón entero de 1 °C**, y los 2 puntos de HR como 2 escalones de 1 %. Lo prueba `pu13_resolucion_dht11_escalon_entero`.
- **"Sin datos" (RF-25):** la medición es válida solo si la última `ENV` fue válida **y** llegó hace ≤ `ALARM_FRESCURA_MS` (5000 ms). Una `ENV` inválida da "sin datos" de inmediato. Durante "sin datos" la alarma **conserva** su estado: no se apaga por falta de información.
- **Consecuencia que hay que conocer:** con `ENV` cada 3 s, **una sola trama perdida** deja 6 s sin dato válido y la web muestra "sin datos" entre los 5 y los 6 s. Es lo que pide RF-25 tal como está en `main`; Mateo lo propondrá a Andrew (subir el umbral a ~7 s). Lo documenta la prueba `rf25_una_trama_perdida_da_sin_datos_momentaneo`.
- **Cambio de umbrales** (página de ajustes): las rachas y alarmas se reinician y se evalúan de nuevo con los umbrales nuevos.

### 2.3 `logger`

- **Agregación por tiempo, no por conteo (RF-21, PU-09):** el intervalo (60 s por defecto) se alinea a múltiplos del intervalo en UTC; con `ENV` cada 3 s caben unas 20 lecturas por minuto, pero si se pierden tramas el intervalo sigue durando 60 s.
- Las `ENV` con estado ≠ 0 **no** entran al promedio. Un intervalo sin lecturas válidas se escribe vacío (`n_validas = 0`).
- El promedio se redondea a centésimas con mitades lejos de cero, en enteros.

**Formato del CSV (interno; el contrato con la web será la API JSON de la Fase C):**

```
inicio_utc,hora_ok,n_validas,temp_prom,temp_min,temp_max,hr_prom,hr_min,hr_max
1795770000,1,4,24.55,24.41,24.70,53.15,53.00,53.30
1795770060,1,0,,,,,,
```

- **Rotación diaria (RF-22, PU-11):** el nombre del archivo es la fecha **local** del inicio del intervalo (`AAAA-MM-DD.csv`); al cambiar el día se escribe en otro archivo, sin renombrar nada.
- **Retención:** al arrancar y cada vez que cambia el día local se borran los CSV anteriores a los últimos N días (el día actual cuenta como uno). Con 7 quedan hoy y los 6 anteriores. No toca otros archivos ni fechas futuras.
- **Hora no válida:** si el reloj marca antes del 2026-01-01 (la Pi Zero W no tiene reloj de tiempo real), la fila lleva `hora_ok = 0` y va a un archivo con esa fecha, por ejemplo `1970-01-01.csv`. **La retención no borra los archivos con fecha anterior a 2026-01-01** (decisión de Mateo): se conservan como evidencia y los elimina el factory reset. Si el reloj retrocede, se cierra el intervalo en curso y se abre uno nuevo.
- **Escrituras (RNF-08):** una sola `write` + `fsync` por intervalo, es decir, como máximo una por minuto. Ante un corte se pierde como máximo el intervalo en curso; si quedó una fila a medias, la siguiente empieza en una línea nueva.

## 3. Flujo de una medición, de la UART a la web

1. El STM32 lee el DHT11 cada 3 s y envía `$ENV,00000042,+02450,05310,0*44`.
2. El lazo de `envmond` despierta en `poll()` porque hay bytes en el puerto (por defecto `/dev/serial0`) y los lee sin bloquear.
3. `parser_bloque` encuadra la línea, verifica el XOR, decodifica los campos y actualiza los contadores y las tramas perdidas por `seq`.
4. `servicio_bytes` recibe el mensaje: `alarm_env` actualiza la frescura y las rachas; en modo normal, `logger_muestra` suma la lectura al intervalo en curso. En bring-up solo se actualizan los contadores y la frescura (sin historial ni alarmas).
5. `servicio_tick`, en cada vuelta del lazo: cuando el intervalo termina, `logger_tick` escribe la fila en el CSV del día.
6. Cada 1 s `servicio_tick` envía `SYS,<estado>` (0 bring-up, 1 normal, 2 alarma, 3 reset) y el STM32 pone el LED correspondiente. El plazo de `poll` es justo el tiempo hasta el siguiente `SYS`, así el lazo no gira en vano.
7. En cada vuelta, el lazo publica una copia del estado en el `puente`. `GET /api/estado` la copia bajo el mutex y la devuelve en JSON; `temp_c` y `hr` van en `null` si `valida = false` (trama con estado ≠ 0, o más de 5 s sin una válida).

## 4. Guardado atómico de la configuración (RF-43, PU-07)

El problema: si se escribe `/etc/envmon/config` directamente y se va la luz a la mitad, queda un archivo truncado. La solución estándar en POSIX:

```c
fd = open("config.tmp", O_WRONLY | O_CREAT | O_TRUNC, 0600);
write(fd, ...);  fsync(fd);  close(fd);   /* los datos ya están en la tarjeta */
rename("config.tmp", "config");           /* reemplazo atómico del nombre */
fsync(dir_fd);                            /* el nuevo nombre también es durable */
```

- `rename` dentro del mismo sistema de archivos es **atómico**: cualquier lector ve el archivo viejo completo o el nuevo completo, nunca una mezcla.
- Sin el `fsync` previo, el sistema podría persistir el `rename` antes que los datos y dejar un `config` vacío tras un corte. El `fsync` del directorio hace durable el nuevo nombre.
- `config.tmp` sobrante se ignora al cargar y se sobrescribe en el siguiente guardado. El permiso 0600 se usa porque el archivo contiene el hash.
- **Cómo se prueba:** las cuatro operaciones (`escribir`, `sincronizar`, `renombrar`, `sincronizar_dir`) se pasan como punteros a función. La prueba las sustituye para (a) devolver error en cada paso y (b) simular un corte: un proceso hijo (`fork`) ejecuta el guardado y llama a `_exit` justo en el paso elegido, sin limpiar nada. En todos los casos la carga devuelve la configuración vieja (antes del `rename`) o la nueva completa (después). Además, todos los prefijos posibles del archivo se rechazan como inválidos.
- **Límite:** la prueba unitaria demuestra el orden de las operaciones y la recuperación; la durabilidad real en la microSD la demuestra PB-04 (cortes físicos).

## 5. Factory reset ante cortes de energía (RF-52, RF-53, PU-12)

Según [interfaces.md §4](interfaces.md), al recibir `$BTN,RST`:

```c
if (reset_marcar(dir_config, ops) != 0) return;   /* sin marcador durable: sin ACK */
enviar("ACK,RST");  enviar("SYS,3");
reset_completar(dir_config, dir_datos, ops);       /* historial -> config -> marcador */
```

1. `reset_marcar` crea `/etc/envmon/reset.pending` y sincroniza el archivo y el directorio. Si algo falla, lo retira y **no** se envía `ACK`; el STM32 reintenta y, tras 5 intentos, avisa con los LED (RF-54).
2. Con el marcador durable se envían `ACK,RST` y `SYS,3`. `SYS,3` se mantiene **2 s** (decisión de Mateo) para que se vea el LED a 5 Hz; después llega `SYS,0`.
3. `reset_completar` borra los archivos de `/var/lib/envmon/` (no el directorio, que crea systemd), sincroniza, borra `config` y `config.tmp`, sincroniza, retira el marcador y sincroniza. Si un paso falla, el marcador sigue y se reintenta cada segundo.
4. **Al arrancar**, `servicio_init` mira primero si existe el marcador y, si existe, completa el borrado **antes** de cargar la configuración o servir la web.

- **Corte antes** de que el marcador sea durable: no hubo `ACK` y se conserva todo.
- **Corte después:** el siguiente arranque ve el marcador y termina. Cada paso es idempotente (borrar lo que ya no está no es error), así que repetirlo desde el principio es seguro.
- **`BTN` repetido** (el `ACK` se perdió): vuelve a marcar, responde `ACK` y completa; no causa daño (decisión de Mateo).
- **Orden:** primero el historial y después `config`. Con cualquier corte, nunca queda "configuración borrada con historial viejo".

**Cómo se prueba (PU-12):** las cuatro operaciones (`crear`, `sincronizar`, `sincronizar_dir`, `borrar`) son inyectables. Un proceso hijo ejecuta marcar → `ACK` → completar y hace `_exit` **antes de la operación número N**; el padre simula el arranque siguiente. Se prueba N = 1 … 13, o sea, un corte antes de cada operación. En todos los casos el resultado es "todo intacto" o "bring-up limpio", y si hubo `ACK` siempre es bring-up limpio. Como en PU-07, la durabilidad física en la microSD queda para PF-03.

## 6. Decisiones de diseño y alternativas

| Decisión | Alternativa descartada | Motivo |
|---|---|---|
| Umbrales y valores en centésimas enteras | `double` | Comparaciones exactas en los límites y sin dependencia del *locale* |
| Validación que devuelve un motivo por campo | Devolver solo el primer error | RF-42: el error se muestra junto al campo; el usuario corrige todo de una vez |
| `config.tmp` + `fsync` + `rename` + `fsync(dir)` | Escribir en sitio; SQLite | Es el mecanismo mínimo que garantiza viejo-o-nuevo; SQLite agrega una dependencia |
| Operaciones de archivo inyectables | Probar solo con cortes físicos | Permite fallar en cada paso exacto y de forma repetible (PU-07) |
| `crypt()` SHA-512 con sal de `getrandom` | bcrypt/argon2 con biblioteca externa; SHA-256 sin sal | Viene con la libc (`libcrypt`), tiene sal y miles de rondas; una biblioteca sería otra dependencia que compilar en la placa |
| Alarma con reloj inyectado | Leer `time()` dentro del módulo | Pruebas deterministas de 5 s, 5 lecturas y minutos sin dormir |
| Agregación por tiempo | Cada 20 tramas | Con tramas perdidas un conteo fijo estiraría el intervalo |
| CSV por día con fecha local | Un archivo único; base de datos | Rotación y retención = borrar archivos; legible con cualquier editor |
| `fsync` por fila | Búfer en RAM de varias filas | Se pierde como máximo un intervalo y se cumple RNF-08 |

### 6.1 Decisiones de la Fase B

| Decisión | Alternativa descartada | Motivo |
|---|---|---|
| **Un hilo de servicio + hilos HTTP de CivetWeb con mutex** (decisión de Mateo) | Servidor HTTP propio dentro de `poll`; Mongoose | CivetWeb (MIT) crea sus propios hilos y no se integra en un `poll` ajeno. El hilo del lazo es el único dueño de UART, alarma, historial y reset; los manejadores HTTP solo copian una instantánea o dejan una petición de configuración bajo un mutex corto, con `num_threads` mínimo. El servidor propio agregaba código HTTP a probar y defender, y Mongoose (GPLv2/comercial) plantea dudas de licencia con GPL-3.0 |
| Núcleo `servicio` sin E/S, con `tx` y relojes inyectados | Lógica dentro de `main` | Las transiciones (bring-up → normal → reset → bring-up) se prueban en milisegundos |
| `signalfd` + señales bloqueadas | Manejador de señal con variable global | La señal llega como un descriptor más del `poll`; bloquearla antes de crear hilos evita que la reciba un hilo HTTP |
| Reabrir la UART cada 5 s si falla | Terminar el proceso | Un cable flojo no debe tumbar la web; systemd sigue cubriendo las caídas reales |
| systemd con `Restart=always`, `RestartSec=1`, `StartLimitIntervalSec=0` | Script de inicio; BusyBox `init` | La imagen Debian usa systemd; un script no reinicia tras `kill -9`. Sin `StartLimitIntervalSec=0`, 5 caídas en 10 s detendrían el servicio para siempre |
| Usuario `envmon` (grupo `dialout`), `NoNewPrivileges`, `ProtectSystem=strict` | Correr como root | Un fallo en la web (Fase C) no puede escribir fuera de `/etc/envmon` y `/var/lib/envmon` |

### 6.2 Cómo se comprobó que el servicio puede escribir bajo `ProtectSystem=strict`

En el manual `systemd.exec(5)` de systemd 257 (el instalado en el equipo de desarrollo):

- `ProtectSystem=strict` monta **todo** el sistema de archivos en solo lectura, salvo `/dev`, `/proc` y `/sys`. Lo excluyen las rutas de `ReadWritePaths=` y los directorios de `StateDirectory=`, `ConfigurationDirectory=` y afines.
- `StateDirectory=envmon` crea `/var/lib/envmon` **con dueño `envmon`**.
- `ConfigurationDirectory=envmon` crea `/etc/envmon` y lo deja escribible, pero el manual aclara: *"Except in case of `ConfigurationDirectory=`, the innermost specified directories will be owned by the user and group specified in `User=`"*. Es decir, `/etc/envmon` quedaría de root y `envmon` no podría escribir. Por eso:
  - `envmond.tmpfiles` (`d /etc/envmon 0750 envmon envmon -`) pone el dueño; `tmpfiles.d(5)` dice que `d` ajusta modo y dueño;
  - `ReadWritePaths=/etc/envmon /var/lib/envmon` lo deja explícito.
- `systemd-analyze verify` sobre la unidad no reporta directivas desconocidas.
- **En la Raspberry Pi Zero W** (en el equipo de desarrollo no había `sudo`): Andrew instaló la unidad de sistema de la Fase B con rutas de banco; arrancó sola tras reiniciar la Pi, se comprobó `ProtectSystem=strict` con escritura en esas rutas y, tras `SIGKILL`, reabrió PL011 en 2.792 ms y conservó el histórico ([tests/evidencias/zero-w-armv6.md](../tests/evidencias/zero-w-armv6.md)). **Pendiente:** instalar la Fase C con las rutas definitivas (`/etc/envmon`, `/var/lib/envmon`) y la verificación formal de PI-07.

### 6.3 UART en la Raspberry Pi Zero W

`envmond` abre por defecto `/dev/serial0`, el enlace que Raspberry Pi OS crea hacia la **UART principal** (GPIO14 = TX, pin 8; GPIO15 = RX, pin 10; 3,3 V). En la Zero W el PL011 completo (`ttyAMA0`) lo usa el Bluetooth y a los pines le queda la mini-UART (`ttyS0`), cuya velocidad depende del reloj del núcleo. Para el enlace con el STM32 hay que dejar el PL011 en los pines y sin consola:

1. Respaldar `/boot/firmware/config.txt` y `/boot/firmware/cmdline.txt` y asegurar el acceso por red (SSH por Wi-Fi) antes de cambiar el arranque. En `config.txt` (o `/boot/config.txt` en imágenes antiguas): `enable_uart=1`, `uart_2ndstage=0` y `dtoverlay=disable-bt` (el overlay desactiva el Bluetooth); después, `systemctl disable hciuart`.
2. Quitar `console=serial0,115200` de `/boot/firmware/cmdline.txt` y conservar `console=tty1`; con `raspi-config` → *Interface Options* → *Serial Port*: consola por serie **No**, hardware serie **Sí**.
3. Reiniciar y comprobar que `ls -l /dev/serial0` apunta a `ttyAMA0`, que `/proc/cmdline` no tiene `console=serial0` y que no hay un `serial-getty@ttyAMA0` activo.
4. El dispositivo pertenece al grupo `dialout`, el mismo de la unidad (`SupplementaryGroups=dialout`).

Así quedó el banco de Andrew en la Zero W: `/dev/serial0 → /dev/ttyAMA0`, GPIO14/15 en `TXD0`/`RXD0`, 115200 8N1 y `root:dialout` `0660` ([linux/README.md §6](../linux/README.md#6-servicio-envmond-compilación-pruebas-e-instalación)).

El diseño de la Fase B no cambia con la placa: systemd, usuario `envmon`, `ProtectSystem=strict` y CivetWeb con hilos. Se compila de forma nativa en la Pi con `gcc` (`make -C linux all CC=gcc`); el resultado es un ELF32 ARM EABI5, ARMv6, hard-float.

**Un solo núcleo.** Nada del diseño supone varios núcleos: el hilo de servicio pasa casi todo el tiempo bloqueado en `poll` y los hilos de CivetWeb solo trabajan cuando llega una petición. Con la Fase B se midieron 0,14 % de CPU media y 1,5 MiB de RSS máximo en 1 h ([banco anterior](../tests/evidencias/zero-w-armv6.md)). En la Fase C sobre `4bbc2a2` se midieron 0,624 % y 2.188 KiB en una hora con UART física y consultas periódicas al dashboard y al diagnóstico ([despliegue de Fase C](../tests/evidencias/fase-c-zero-w-2026-12-01.md)). Con un núcleo, el hash de §7.2 comparte la CPU con el lazo en vez de correr en paralelo: no lo bloquea (no hay mutex de por medio y el planificador del kernel reparte el tiempo), pero mientras dura el hash el lazo espera su turno de CPU. Ese retraso no se midió en la placa; el margen es amplio, porque el STM32 solo declara a Linux ausente tras más de 5 s sin `SYS`.

## 7. Fase C: la web dentro de `envmond`

### 7.1 CivetWeb y por qué ese commit

- **Por qué CivetWeb:** licencia MIT (compatible con la GPL-3.0 del repositorio), en C, embebible y compilable sin SSL, CGI, Lua, WebSocket ni subida de archivos (`-DNO_SSL -DNO_CGI -DNO_FILES_UPLOAD`). Las alternativas descartadas están en §6.1 y en `arquitectura.md` D4.
- **Vendorizado:** `linux/third_party/civetweb/` es una copia **sin modificar** de `civetweb.h`, `civetweb.c`, las 5 `.inl` que se incluyen con esas opciones (comprobado con `cc -H`) y `LICENSE.md`. `VERSION` registra la URL, el commit, la fecha y los SHA-256 del tarball y de cada archivo (`sha256sum -c VERSION.sha256`). Vendorizar evita depender de un paquete de la distribución con otra versión u otras opciones.
- **Por qué el commit `3309a6ca` y no la release v1.16 (2023):** después de v1.16 se corrigieron dos desbordamientos de enteros, dos desbordamientos de *heap* en la redirección de URI de directorios y el análisis de formularios urlencoded. Todas esas correcciones son ancestros de `3309a6ca`.
- **Por qué no `588860e3`, el último commit de `master`:** es justo el que deja de aceptar `chunked` junto con `Content-Length`, pero no compila y su propio CI falla. Decisión de Mateo: usar su padre `3309a6ca` y cubrir ese punto en `envmond`, rechazando cualquier `Transfer-Encoding` (§7.3). Cuando CivetWeb publique la corrección, se actualiza el directorio.

### 7.2 El puente entre el lazo y los hilos HTTP

CivetWeb crea un hilo de escucha y `num_threads = 2` trabajadores. El lazo `poll` sigue siendo el único dueño de la UART, la alarma, el historial, la configuración y el reset. El módulo `puente` es lo único que comparten:

1. **Vista:** en cada vuelta del lazo, `puente_publicar` copia la instantánea, el modo, la configuración y los contadores bajo un mutex. Un manejador `GET` hace `puente_leer_vista` (otra copia) y arma el JSON **fuera** del mutex. El mutex solo dura un `memcpy`.
2. **Buzón de pedidos:** un `POST` válido deja la configuración nueva en un buzón de una posición, con un número de turno, y escribe en un `eventfd` que está en el `poll` del lazo. El lazo despierta, comprueba que el modo sigue siendo el pedido, ajusta la hora si corresponde, aplica la configuración (guardado atómico de la Fase A) y responde el turno. El manejador espera con una variable de condición sobre `CLOCK_MONOTONIC` y un plazo de 2 s; si vence, responde 503.
3. **El hash se calcula en el hilo HTTP, fuera del mutex:** `crypt` SHA-512 es lento a propósito (5000 rondas por defecto) y no debe frenar el lazo ni el `SYS` de 1 s. Por eso `config` pasó a `crypt_r` (`crypt` devuelve un búfer estático que dos hilos podrían pisar; lo prueba `pu15_verificacion_concurrente`).
4. **Métricas:** `metrics.c` guarda estado estático, así que solo lo llama el lazo. `/api/diagnostico` pide métricas nuevas por el mismo `eventfd` cuando las que hay tienen más de 2 s.
5. **Modo comprobado dos veces (defensa en profundidad, decisión de Mateo):** el manejador responde 409 si el modo no es el del endpoint antes de leer el cuerpo, y el lazo vuelve a comprobar el modo al aplicar (`modo_requerido`). Así, si dos navegadores envían el bring-up a la vez, el segundo recibe 409, y un factory reset ocurrido mientras se procesaba un ajuste no aplica ese ajuste sobre un equipo que volvió al bring-up. Por eso, en la mutación «permitir `POST /api/bringup` en modo normal», quitar solo la comprobación de `http.c` no cambia ningún resultado (el lazo sigue respondiendo 409): el mutante solo se detecta al quitar **las dos**, y entonces fallan 3 comprobaciones de integración.

### 7.3 Seguridad del formulario

No hay sesión ni cookies: `POST /api/ajustes` lleva la contraseña en cada envío (RF-32), lo que elimina el robo de sesión y la mitad de los problemas de CSRF. Las capas, en el orden en que se aplican:

| Capa | Qué impide |
|---|---|
| Rechazo de cualquier `Transfer-Encoding` (400) y exigencia de `Content-Length` (411) | Un único encuadre del cuerpo: sin contrabando de peticiones (`chunked` + `Content-Length`) y con el límite comprobado antes de leer |
| `Origin` distinto de `Host` → 403 | CSRF desde otra página abierta en el navegador del administrador. Si no viene `Origin` se acepta: los navegadores lo envían en los POST entre orígenes, `curl` no |
| Solo `application/x-www-form-urlencoded` (415) | Cuerpos que el decodificador no espera |
| Cuerpo ≤ 4 KiB (413), ≤ 16 campos, sin `%00`, sin claves repetidas ni desconocidas (400) | Agotar memoria, confusión de parámetros y campos inyectados |
| Validación de todos los campos con un motivo por campo (422) | Configuración inválida guardada (RF-42, PB-02) |
| Contraseña verificada antes de validar el resto; 5 fallos seguidos → bloqueo de 30 s (429 con `Retry-After`) | Probar contraseñas por fuerza bruta |
| La contraseña solo en el cuerpo del POST; búferes borrados con `explicit_bzero`; `admin_hash` nunca en una respuesta | Que la contraseña quede en la URL, en registros o en memoria más tiempo del necesario |
| CSP `default-src 'self'` sin código en línea, `X-Frame-Options: DENY`, `nosniff`, `Referrer-Policy`, sin CORS, `no-store` en la API | Inyección de scripts, *clickjacking*, lectura de la API desde otro origen y respuestas en caché |
| JSON que escapa `"`, `\`, controles y `< > &` | Que un nombre de gabinete se interprete como HTML o rompa el JSON |

### 7.4 Hora del navegador

La Raspberry Pi Zero W no tiene RTC: tras un corte, el reloj arranca en la fecha de la imagen hasta que haya NTP, y en el bring-up puede no haber Internet. Por eso las páginas envían `hora_navegador` (segundos desde la época) en cada POST. `envmond` solo ajusta el reloj si **el reloj del sistema marca antes de 2026-01-01** (`LOGGER_HORA_MINIMA`) **y la hora recibida es posterior**; en cualquier otro caso la ignora. Así un navegador con la hora mal puesta no puede retrasar un reloj que ya es bueno. Lo hace el hilo del lazo con `clock_settime`, y para eso la unidad tiene `CAP_SYS_TIME`: es, junto con `CAP_NET_BIND_SERVICE` (puerto 80), una de las dos únicas capacidades del servicio (decisión de Mateo). Las filas registradas antes del ajuste quedan con `hora_ok = 0` (Fase A).

### 7.5 Análisis de RF-46 con la Raspberry Pi Zero W

RF-46 pide una dirección de bring-up fija y conocida de antemano, y PB-06 la prueba desde un computador que nunca se conectó al equipo, **sin configurar nada en él**. Las opciones de `requerimientos.md` §6 se pensaron para la placa anterior (red USB con IP fija, Ethernet directa). La Zero W cambia el análisis: **no tiene Ethernet** y tiene un solo micro-USB de datos (OTG) además del de alimentación.

| Opción | A favor | En contra |
|---|---|---|
| a) **Punto de acceso Wi-Fi propio** en bring-up (p. ej. `envmon-XXXX`) con IP fija y DHCP para el cliente | Funciona con cualquier computador o celular con Wi-Fi, sin drivers ni IP manual; la dirección (p. ej. `http://192.168.4.1`) va en la etiqueta | Hay que configurar el AP en Raspberry Pi OS (NetworkManager o `hostapd` + `dnsmasq`) y apagarlo o mantenerlo tras el bring-up; sin Internet en ese modo, así que no hay NTP (por eso §7.4) |
| b) **Red por USB** (*gadget* Ethernet con `dtoverlay=dwc2`) con IP fija | No depende de radio | Windows no siempre reconoce el *gadget* RNDIS/ECM sin instalar un driver, lo que choca con PB-06; obliga a usar el puerto de datos y alimentar desde el PC |
| c) DHCP del router + mDNS (`envmon.local`) | Sin red propia | Para unirse al Wi-Fi del router el equipo ya necesita el SSID y la contraseña, que es justo lo que no tiene en el bring-up; descarta RF-46 |
| d) Ethernet directa | — | No hay puerto Ethernet sin un adaptador USB |

**Recomendación (pendiente de decidir con Andrew en PI-01 y probar en PB-06):** a) punto de acceso propio en bring-up. Es la única que cumple PB-06 en Windows y Linux sin configurar nada. Abre una pregunta que el formulario actual no cubre: **cómo pasa el equipo a la red del gabinete después del bring-up** (mantener el AP siempre, o agregar SSID y contraseña de Wi-Fi a la configuración, lo que cambiaría RF-41 e `interfaces.md` §3). `envmond` no depende de esa decisión: escucha en todas las interfaces.

### 7.6 Vistas web y por qué la CSP exige archivos separados

Todas las respuestas llevan `Content-Security-Policy: default-src 'self'; frame-ancestors 'none'` (§7.3). Con `default-src 'self'` el navegador **solo ejecuta scripts y aplica hojas de estilo que vengan como archivos del mismo origen**. Bloquea:

- `<script>…</script>` con código dentro y `<style>…</style>`;
- los atributos de evento (`onclick=`, `onchange=`…), las URL `javascript:` y el atributo `style=`;
- cualquier recurso de otro dominio (CDN, fuentes, imágenes).

Se podría relajar con `'unsafe-inline'`, pero eso anula la protección principal de la CSP: si algún día un texto (por ejemplo, el nombre del gabinete) se inyectara mal en la página, el navegador ejecutaría el código inyectado. Por eso cada página es un trío de archivos:

| Página | HTML | Estilo | Lógica | API |
|---|---|---|---|---|
| Inicio (dashboard) | `index.html` | `index.css` | `index.js` | `/api/estado` cada 2 s; `/api/historial` y `/api/config` cada 60 s |
| Diagnóstico | `diagnostico.html` | `index.css` (compartido) | `diagnostico.js` | `/api/diagnostico` cada 2 s; `/api/estado` solo con el panel JSON abierto |
| Bring-up y ajustes | `bringup.html`, `ajustes.html` | `estilo.css` | `comun.js` + `bringup.js` / `ajustes.js` | `/api/config`, `POST /api/bringup`, `POST /api/ajustes` |

`bringup.html` usa `estilo.css` y no `index.css` porque en bring-up `http.c` solo deja pasar `/bringup.html`, `/estilo.css`, `/comun.js` y `/bringup.js`; todo lo demás redirige al formulario (RF-41).

Reglas que siguen los JS:

- eventos con `addEventListener`;
- DOM con `createElement` y `textContent`, nunca `innerHTML` (así el nombre del gabinete nunca se interpreta como HTML);
- posiciones calculadas con `elemento.style.left = …`. Eso es CSSOM y la CSP lo permite; lo que bloquea es el *atributo* `style=` en el HTML o puesto con `setAttribute`.

El dashboard parte del diseño de Juan Fernando (`docs/disenos/dashboard-v0-fercho.html`, guardado sin cambios). Al adaptarlo se quitaron el simulador de datos y los umbrales fijos. Reglas de lo que muestra:

- **Sin conexión:** si la API no responde, se ve "Sin conexión con el equipo" y "—"; nunca valores inventados ni el último dato viejo.
- **Estado y LED** salen solo de `estado_sistema` y `medicion.estado_sensor`, con la prioridad de `protocolo-uart.md` §5 (reset > falla de sensor > alarma > bring-up > normal).
- **"Sin datos del STM32":** se muestra si `uart.seg_desde_ultima` es `null` o mayor de 7 s. Ese campo es el tiempo desde la última trama *del STM32*, no el latido de Linux; si la página responde, `envmond` está vivo, y el patrón "sin latido de Linux" no se puede deducir desde la web. Por eso los LED se muestran como "desconocido".
- **Alarma frente a lectura fuera del perfil:** la alarma solo se anuncia con `estado_sistema = 2`, que exige 5 lecturas seguidas e histéresis (RF-24). En las tarjetas, la comparación instantánea con los umbrales de `/api/config` se llama "lectura actual fuera del perfil", para no confundirla con la alarma.

Las comprobaciones del caso F de la integración vigilan estas reglas:

- ninguna página tiene contenido en línea ni recursos externos;
- los `<script>` llevan `src`;
- los JS no usan `innerHTML`;
- cada campo con guion bajo que usan los JS existe en `interfaces.md`. Por eso las variables propias van en camelCase.

## 8. Preguntas probables del profesor

1. **¿Qué pasa si se va la luz mientras se guarda la configuración?** Queda la anterior o la nueva, completa, nunca una mezcla: se escribe un temporal, se sincroniza y se renombra de forma atómica. PU-07 lo prueba fallando en cada paso y PB-04 con cortes reales.
2. **¿Por qué la alarma necesita 5 lecturas y no una?** Para no alarmar por una lectura aislada o por ruido; con `ENV` cada 3 s son unos 12 a 15 s. La histéresis evita que la alarma parpadee cuando el valor queda justo en el límite.
3. **¿Cómo guardan la contraseña?** Nunca en claro: se guarda `crypt()` SHA-512 con una sal aleatoria de 16 caracteres; para verificar se recalcula el hash y se compara en tiempo constante. PU-15 comprueba con `grep` que la contraseña no aparece en el archivo.
4. **¿Por qué no escriben cada medición en la microSD?** Serían 28 800 escrituras al día; agregando por minuto son 1440 (20 veces menos), lo que reduce el desgaste (RNF-08) y basta para la gráfica de 24 h.
5. **¿Qué significa "sin datos" y cuándo aparece?** Que la web no muestra un valor viejo como si fuera actual: aparece si la última trama fue inválida o si pasaron más de 5 s sin una válida. Con `ENV` cada 3 s, una sola trama perdida lo produce un momento; está documentado y se propondrá ajustar el umbral.

**Fase B:**

6. **¿Qué pasa si se va la luz durante un factory reset?** Si el corte ocurre antes de que `reset.pending` sea durable, no hubo `ACK` y todo se conserva. Si ocurre después, el siguiente arranque ve el marcador y termina el borrado antes de servir la web. PU-12 corta antes de cada una de las 13 operaciones de archivo.
7. **¿Por qué no se envía el `ACK` apenas llega el `BTN`?** Porque el `ACK` le dice al STM32 que el reset quedó garantizado; si se enviara antes de persistir el marcador y se fuera la luz, el usuario creería que el equipo se restableció sin que fuera así.
8. **¿Cómo atiende el servicio la UART, el latido y la web sin bloquearse?** Con un lazo `poll()`: la UART es no bloqueante y el plazo de `poll` es el tiempo hasta el siguiente `SYS`. La web corre en hilos de CivetWeb que solo leen una copia del estado bajo un mutex corto.
9. **¿Qué pasa si `envmond` se cae?** systemd lo reinicia en 1 s (`Restart=always`, sin límite de reinicios). Mientras tanto, el STM32 sigue midiendo y, a los 5 s sin `SYS`, muestra "sin Linux" (RF-06). PI-07 lo verifica con `kill -9`.
10. **¿Cómo probaron todo sin la placa?** `socat` crea un par de pseudoterminales; `envmond` abre uno y un STM32 simulado en C abre el otro. Con el reloj real se comprueban bring-up, `SYS,1`, la alarma tras 5 lecturas, los contadores, el reset con `ACK` y `SYS,3` durante 2 s, y el arranque con `reset.pending`, también bajo Valgrind.

**Fase C:**

11. **¿Por qué no usan sesiones con cookie para los ajustes?** Porque con la contraseña en cada envío no hay sesión que robar ni que expirar, y RF-32 solo pide una página protegida. A cambio se limitan los intentos: 5 fallos seguidos bloquean 30 s.
12. **¿Qué pasa si dos personas guardan ajustes a la vez?** Los dos hilos HTTP calculan su hash en paralelo, pero el buzón del puente tiene una posición: el lazo aplica un pedido y luego el otro, cada uno con guardado atómico. Gana el último y ninguno queda a medias.
13. **¿Por qué rechazan `Transfer-Encoding`?** Si una petición trae `Content-Length` y `chunked` a la vez, un proxy y el servidor pueden cortar el cuerpo en lugares distintos (contrabando de peticiones). CivetWeb da prioridad a `chunked`, y la corrección está en un commit que no compila (§7.1). Como el formulario siempre cabe en 4 KiB con `Content-Length`, lo más simple es aceptar solo eso.
14. **¿La contraseña viaja cifrada?** No: sin TLS viaja en claro por la red local. Es una limitación conocida (§9); TLS exigiría certificados en un equipo sin nombre de dominio y compilar CivetWeb con OpenSSL.
15. **¿Cómo se comprobó que las pruebas de la web sirven?** Con mutación: se inyectaron a propósito fallos de seguridad (aceptar ajustes sin verificar la contraseña, quitar el bloqueo, no escapar el nombre, permitir el bring-up en modo normal) y se comprobó que las pruebas fallan con cada uno.

## 9. Pendientes y limitaciones conocidas

- **"Sin datos" momentáneo** con una trama perdida (§2.2): pendiente de acordar con Andrew un umbral de ~7 s.
- La **verificación formal** de PU-07, PU-09, PU-11, PU-13, PU-14 y PU-15 corresponde a Juan Fernando (la de PU-07, PU-09, PU-13 y PU-14 se le reasignó el 2026-11-27 por disponibilidad de Andrew). Las pruebas de esta fase son de desarrollo.
- Los archivos sin hora válida no tienen retención: si el equipo funciona mucho tiempo sin NTP ni hora del navegador, crecen sin límite (unos 86 kB por día con intervalo de 60 s).
- Falta confirmar en Raspberry Pi OS que `libcrypt` admite `$6$`.
- **Fase B:** la UART por defecto es `/dev/serial0` (Pi Zero W); se cambia con `--uart` o con `systemctl edit envmond` (`Environment=ENVMOND_UART=…`). Requiere la configuración de §6.3.
- **Cambio de SBC:** la placa final es la Raspberry Pi Zero W (decisión del equipo, 2026-11-30); `arquitectura.md`, `hardware/` y `linux/README.md` ya la describen.
- **Fase B:** la instalación con systemd, los permisos bajo `ProtectSystem=strict` y el reinicio tras `kill -9` (PI-07) no se ejecutaron en este equipo por falta de `sudo`; Andrew probó la unidad de la Fase B en la Raspberry Pi Zero W con rutas de banco (§6.2) y la verificación formal queda para la sesión de banco.
- La verificación formal de PU-12 corresponde a Juan Fernando; la integración en host (`make integracion`) es una prueba de desarrollo y no reemplaza PI-03, PI-04, PF-02 ni PF-03 sobre hardware.
- **Fase C, limitaciones conocidas:**
  - **Sin TLS:** la contraseña de ajustes viaja en claro por la red local.
  - **El bloqueo de intentos es global, no por IP:** quien esté en la red puede bloquear 30 s al administrador fallando 5 veces. Se eligió así porque con el punto de acceso o NAT las IP no identifican a nadie y un límite por IP se evade cambiando de IP.
  - **`Origin` ausente se acepta:** protege contra CSRF desde un navegador, no contra un programa en la red local (para eso está la contraseña).
  - **Un 503 no garantiza que no se aplicó:** si el lazo ya tomó el pedido cuando vence el plazo de 2 s, lo aplica igual y la respuesta se descarta. La página debe volver a leer `/api/config`.
  - **Dos hilos HTTP:** con más de dos peticiones simultáneas las demás esperan en la cola (8 conexiones); sin *keep-alive*.
  - **CivetWeb en un commit de desarrollo**, no en una release; hay que actualizarlo cuando se publique la corrección de `chunked` + `Content-Length`.
  - **Hora del navegador:** solo corrige un reloj anterior a 2026-01-01; un reloj adelantado o atrasado pero posterior a esa fecha no se corrige sin NTP.
  - **RF-61:** `proceso` vale `"desconocido"` para los sockets de otros usuarios (`interfaces.md` §2bis).
  - **Vistas web probadas solo en host:** Chrome headless de escritorio; falta el celular sin internet (PS-10) y la verificación de Andrew en la Raspberry (PI-08, PI-10, PI-15).
  - **RF-46:** falta decidir el acceso al bring-up (§7.5) y cómo se une el equipo a la red después.
  - Las pruebas de la web en host (`make integracion`, casos F y G) son de desarrollo; PI-14, PB-02, PB-03 y PB-06 se verifican formalmente en la placa.

# Interfaces entre subsistemas

Versión: 0.4 (incluye la API HTTP de la Fase C)

Estos contratos separan el trabajo de cada rol. Para cambiar uno se necesita el acuerdo de los dos roles que conecta.

```
 STM32 ──UART──► envmond (estado en RAM) ──HTTP/JSON──► web / diagnóstico
                    ▲
                    └── /etc/envmon/config ◄── formulario de bring-up (web)
```

## 1. UART STM32 ↔ `envmond`

Definido en [protocolo-uart.md](protocolo-uart.md). **Andrew implementa el extremo STM32 y Mateo el extremo Linux**. Ambos acuerdan las modificaciones al contrato antes de cambiar código; Juan Fernando utiliza los vectores para verificar la integración.

## 2. Estado actual: `envmond` → web e instrumentación

`envmond` conserva el último estado en RAM y lo publica con `GET /api/estado`. No se requiere archivo JSON intermedio. Mateo mantiene el formato y los códigos de error de esta API; Mateo construye también las vistas que la consultan (desde el 2026-11-29, por acuerdo del equipo; ver [roles.md](roles.md)). Ejemplo de respuesta:

```json
{
  "ts": 1763045400,
  "estado_sistema": 1,
  "medicion": { "valida": true, "temp_c": 24.50, "hr": 53.10, "estado_sensor": 0, "seq": 42 },
  "uart": { "tramas_ok": 1200, "err_checksum": 0, "err_trama": 0, "desconocidas": 0, "perdidas": 0, "seg_desde_ultima": 0 },
  "stm32": { "uptime_s": 3600, "err_i2c": 0, "causa_reset": 0, "fw": "0.3.0", "lazo_max_us": 850, "pila_libre_b": 2048 },
  "nodos": [ { "nodo": 2, "estado": 0, "temp_c": 24.50, "hr": 53.10, "seq": 42, "seg_desde_ultima": 1 } ],
  "ventilador": { "nodo": 3, "encendido": true, "err": false, "seg_desde_ultima": 0 }
}
```

- `estado_sistema`: mismos valores que `SYS` (0 bring-up, 1 normal, 2 alarma, 3 reset en curso).
- `stm32.err_i2c` conserva el nombre legado del contrato y cuenta fallas de comunicación del sensor DHT11 (estados 1 y 2); mostrar «Errores del sensor» en diagnóstico.
- La frecuencia normal de ENV es 3 s; el resumen histórico se agrega por tiempo, no por conteo fijo de tramas. SYS conserva 1 Hz.
- Cuando `medicion.valida = false`, `temp_c` y `hr` valen `null`.
- El registro histórico del propio `envmond` (Mateo) consume las muestras validadas en memoria y las agrega por minuto, sin leer un archivo JSON.

#### Nodos Thread (Fase 6)

`nodos` y `ventilador` vienen de las tramas `NOD` y `ACT` que el puente IoT (`iot/tools/puente_iot.py --fifo`) escribe en la FIFO de `envmond` (`--fifo-nodos`, por defecto `/run/envmon/nodos`). El formato de esas tramas es la propuesta de [iot/README.md](../iot/README.md) §7 (pendiente de acuerdo; no forma parte de `protocolo-uart.md`). No pasan por la UART ni cambian `medicion`, `uart`, `estado_sistema`, las alarmas ni el historial. El historial y las alarmas del gabinete 2 no están implementados.

- `nodos`: lista con la última `NOD` de cada nodo, ordenada por `nodo` (como máximo 8 nodos; `[]` si no llegó ninguna).
  - `nodo`: número de nodo (`2` es el gabinete 2).
  - `estado`: 0 válida, 1 sin lecturas recientes, 3 fuera de rango, 4 simulada (trae valores, no es medición), 5 nodo caído (60 s sin notificaciones).
  - `temp_c` y `hr`: °C y % con dos decimales, o `null` si la trama no los trajo (siempre `null` en los estados 1 y 5; en el 3 pueden faltar).
  - `seq`: el `seq` de la trama.
  - `seg_desde_ultima`: segundos desde la última `NOD` de ese nodo.
- `ventilador`: la última `ACT` recibida, o `null` si nunca llegó una.
  - `nodo`: número de nodo (`3` es el ventilador).
  - `encendido`: `true` si el estado ordenado es encendido (`v = 1`).
  - `err`: `true` si el nodo no confirmó la orden (`err = 1`); entonces `encendido` es lo ordenado, no lo confirmado.
  - `seg_desde_ultima`: segundos desde la última `ACT`.

## 2bis. API HTTP de `envmond`

Contrato de Mateo para la Fase C, revisado por Juan Fernando en el PR #11. Completa §2 con endpoints, `nombre` y reglas comunes. La unidad de sistema sirve HTTP en el puerto 80 mediante CivetWeb dentro de `envmond`. [Revisión del PR #11](https://github.com/anhenaobe/smart-environmental-monitoring-system/pull/11)

### Reglas comunes

- **API (`/api/*`):** responde `Content-Type: application/json; charset=utf-8` y `Cache-Control: no-store`. Los números de temperatura y HR van en °C y % con dos decimales; los tiempos, en segundos desde la época (UTC).
- **Cabeceras en todas las respuestas:**
  - `X-Content-Type-Options: nosniff`
  - `X-Frame-Options: DENY`
  - `Referrer-Policy: no-referrer`
  - `Content-Security-Policy: default-src 'self'; frame-ancestors 'none'`. Por eso las páginas no llevan JS ni CSS en línea, y ningún recurso es externo (RNF-12).
- **Errores:** cuerpo `{ "error": "<codigo>" }`. Los códigos son:

| HTTP | `error` | Cuándo |
|---|---|---|
| 400 | `mal_formado` | Cuerpo no decodificable, campo repetido o desconocido |
| 400 | `transfer_encoding` | POST con cabecera `Transfer-Encoding` (cualquier valor, también `chunked` o `identity`) |
| 401 | `password` | Contraseña incorrecta o vacía en `POST /api/ajustes` |
| 403 | `origen` | POST con cabecera `Origin` distinta del `Host` (protección CSRF básica) |
| 404 | `no_encontrado` | Ruta de la API inexistente |
| 405 | `metodo` | Método no admitido; incluye `Allow` |
| 409 | `modo` | Operación no válida en el modo actual (bring-up, normal o reset en curso) |
| 411 | `sin_longitud` | POST sin `Content-Length` |
| 413 | `demasiado_grande` | Cuerpo de más de 4 KiB |
| 415 | `tipo` | POST sin `Content-Type: application/x-www-form-urlencoded` |
| 422 | `validacion` | Algún campo no es válido; agrega `errores` (ver abajo) |
| 429 | `bloqueado` | 5 contraseñas incorrectas seguidas: bloqueo de 30 s; agrega `reintentar_en_s` y la cabecera `Retry-After` |
| 503 | `ocupado` | El servicio no atendió la petición en 2 s |

- **Cuerpo de los POST:** solo se acepta con `Content-Length` ≤ 4 KiB. Una petición con `Transfer-Encoding` se rechaza con 400 antes de leer el cuerpo: así hay un único encuadre posible (CivetWeb daría prioridad a `chunked` sobre `Content-Length`) y el límite de 4 KiB se aplica antes de recibir nada. Las comprobaciones van en este orden: `Transfer-Encoding` (400), `Content-Length` (411), `Origin` (403), `Content-Type` (415) y tamaño (413).
- **Redirecciones (RF-41, RF-44):**
  - En **bring-up** (o con un reset en curso), toda petición `GET` que no sea `/bringup.html`, `/estilo.css`, `/comun.js`, `/bringup.js` ni `/api/*` responde `302` con `Location: /bringup.html`.
  - En **normal**, `GET /bringup.html` responde `302` con `Location: /`.
- **Sin sesión:** no hay cookies. `POST /api/ajustes` lleva la contraseña en cada envío (RF-32). La contraseña solo viaja en el cuerpo de un POST, nunca en la URL, y ninguna respuesta incluye la contraseña ni `admin_hash`. Sin TLS, viaja en claro por la red local (limitación conocida).

### `GET /api/estado`

El formato de §2, más `"nombre"` (texto, o `null` en bring-up).

- Mientras no llega una `ENV`, `medicion` vale `{ "valida": false, "temp_c": null, "hr": null, "estado_sensor": null, "seq": null }`.
- Mientras no llega un `STA`, `stm32` vale `null`.
- Mientras no llega ninguna trama, `uart.seg_desde_ultima` vale `null`.
- Mientras no llega ninguna `NOD`, `nodos` vale `[]`; mientras no llega ninguna `ACT`, `ventilador` vale `null`.
- `estado_sistema` vale 3 durante un reset en curso.

### `GET /api/historial?horas=N`

Filas del historial agregado (RF-21, RF-30), en orden cronológico. `N` va de 1 a 168 (7 días); por defecto es 24. Fuera de ese rango, o si no es un número, responde 400.

```json
{ "intervalo_s": 60,
  "filas": [
    { "inicio": 1795770000, "hora_ok": true, "n_validas": 20,
      "temp_c": { "prom": 24.55, "min": 24.41, "max": 24.70 },
      "hr": { "prom": 53.15, "min": 53.00, "max": 53.30 } },
    { "inicio": 1795770060, "hora_ok": true, "n_validas": 0, "temp_c": null, "hr": null } ] }
```

- Solo se incluyen las filas con `inicio ≥ ahora − N·3600`. Las filas sin hora válida (`hora_ok = false`) quedan fuera de esa ventana.
- En bring-up responde `"filas": []`.
- `intervalo_s` es el intervalo de la configuración actual.

### `GET /api/diagnostico`

Datos de RF-60 a RF-64. Las métricas se actualizan cada ≤ 2 s mientras alguien consulta este endpoint.

```json
{ "ts": 1795770000,
  "sistema": { "cpu_pct": 7.5, "mem_total_kb": 424000, "mem_disponible_kb": 250000,
               "disco_total_kb": 14000000, "disco_libre_kb": 9000000 },
  "red": { "interfaces": [ { "nombre": "wlan0", "rx_bytes": 1200, "tx_bytes": 800 } ],
           "puertos": [ { "proto": "tcp", "puerto": 80, "proceso": "envmond" },
                        { "proto": "udp", "puerto": 68, "proceso": "desconocido" } ] },
  "uart": { "bytes_rx": 36000, "bytes_tx": 11000, "tramas_rx_ok": 1200, "tramas_tx": 1210,
            "err_checksum": 0, "err_trama": 0, "desconocidas": 0, "perdidas": 0, "seg_desde_ultima": 0 },
  "stm32": { "uptime_s": 3600, "err_i2c": 0, "causa_reset": 0, "fw": "0.3.0", "lazo_max_us": 850, "pila_libre_b": 2048 },
  "envmond": { "rss_kb": 2100, "cpu_pct": 0.4, "fds": 9 } }
```

- **Limitación de RF-61:** `proceso` vale `"envmond"` para los sockets del propio servicio y `"desconocido"` para los demás. El usuario `envmon` no puede leer `/proc/<pid>/fd` de otros usuarios y el servicio no tiene `CAP_SYS_PTRACE` (decisión de Mateo).
- Mientras no llega un `STA`, `stm32` vale `null`.

### `GET /api/config`

```json
{ "modo": "normal",
  "config": { "nombre": "Gabinete documental A", "ntp": "pool.ntp.org", "intervalo_registro_s": 60,
              "temp_min": 18.0, "temp_max": 22.0, "hr_min": 35.0, "hr_max": 50.0, "retencion_dias": 7 },
  "sugerida": { "...": "mismas claves, con el perfil de criterios-conservacion.md §3" } }
```

- `modo` puede ser `"bringup"`, `"normal"` o `"reset"`.
- `config` vale `null` en bring-up.
- Nunca incluye `admin_hash`.

### `POST /api/bringup`

- **Solo en bring-up**; en cualquier otro modo responde 409.
- **Cuerpo** (`application/x-www-form-urlencoded`): `nombre`, `password`, `ntp`, `intervalo_registro_s`, `temp_min`, `temp_max`, `hr_min`, `hr_max`, `retencion_dias` y, opcionalmente, `hora_navegador` (segundos desde la época).
- **Respuesta correcta:** `200 { "ok": true }`. El equipo pasa a modo normal en ≤ 5 s (RF-44).
- **Respuesta con errores:** `422 { "error": "validacion", "errores": { "<campo>": "<motivo>" } }`.
  - Los campos se nombran como en el cuerpo.
  - Los motivos son `vacio`, `formato`, `rango`, `orden` (mín ≥ máx), `estrecho` (máx − mín < 2 × histéresis), `longitud` o `caracter`.

### `POST /api/ajustes`

- **Solo en modo normal**; en otro modo responde 409.
- **Cuerpo:** `password` (la actual), `nombre`, `temp_min`, `temp_max`, `hr_min`, `hr_max` y, opcionalmente, `hora_navegador`. Según RF-32 solo se editan el nombre y los umbrales; los demás valores se conservan.
- **Respuestas:** `200 { "ok": true }`, 401, 422 (mismo formato que en bring-up) o 429.
- La contraseña se verifica antes de validar el resto de los campos.

### Hora del navegador

Si llega `hora_navegador` en un POST que se acepta, el reloj del sistema marca una fecha anterior al 2026-01-01 y `hora_navegador` es posterior, `envmond` ajusta el reloj con ese valor. Para eso la unidad tiene `CAP_SYS_TIME`. En cualquier otro caso el campo se ignora.

## 3. Configuración: web → `envmond`

Archivo `/etc/envmon/config`, en formato `clave=valor`, una entrada por línea. **Solo `envmond`** lo escribe después de validar los datos enviados por las páginas de bring-up y ajustes (RF-32, con contraseña). Debe usar archivo temporal, `fsync`, `rename` y sincronización del directorio cuando el sistema de archivos lo soporte.

```
nombre=Gabinete documental A
admin_hash=<hash de la contraseña>
ntp=pool.ntp.org
intervalo_registro_s=60
temp_min=18.0
temp_max=22.0
hr_min=35.0
hr_max=50.0
retencion_dias=7
```

- Los umbrales mostrados son un **perfil sugerido editable** para el caso documental, no una condición universal. No cambia el formato ni los endpoints; ver [criterios-conservacion.md](criterios-conservacion.md).
- Si el archivo no existe, el equipo está en modo bring-up.
- Con el HTTP integrado en `envmond`, el manejador aplica la configuración tras guardarla; no necesita `SIGHUP` ni un segundo proceso.

## 4. Factory reset (`envmond`)

Al recibir `$BTN,RST`:

1. Crear y sincronizar `/etc/envmon/reset.pending`. Solo después responder `$ACK,RST` y enviar `$SYS,3`.
2. Borrar registros (`/var/lib/envmon/`) de manera idempotente.
3. Borrar `/etc/envmon/config` y sincronizar el directorio.
4. Retirar el marcador al terminar y pasar a bring-up (`SYS,0`), sin reiniciar la placa.

Al arrancar con `reset.pending`, `envmond` reanuda los pasos 2 a 4 **antes de servir la web**. Sin marcador durable, el reset todavía no se confirma y puede conservarse la configuración previa. Esta propiedad se debe probar sobre la microSD real; no implica protección contra corrupción de la tarjeta.

El servicio web detecta el modo bring-up porque falta el archivo de configuración (o por `estado_sistema = 0`) y muestra el formulario.

## 5. Pendientes

Sigue pendiente acordar la dirección fija de primer acceso (RF-46). Los ajustes del formulario ya llegan al lazo de `envmond` mediante el servidor HTTP integrado. [Decisiones de requerimientos](requerimientos.md#6-decisiones-abiertas)

**Hash de la contraseña (decidido, 2026-11-27):** `admin_hash` guarda el resultado de `crypt()` con SHA-512: `$6$`, una sal de 16 caracteres del alfabeto `./0-9A-Za-z` obtenida con `getrandom` y el resumen de 86 caracteres. El archivo nunca contiene la contraseña en claro.

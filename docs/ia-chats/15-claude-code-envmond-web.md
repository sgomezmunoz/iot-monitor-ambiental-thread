# Registro de asistencia IA #15: web de `envmond` (Fase C)

Fecha: 2026-11-27 a 2026-11-29. Responsable: Mateo. Herramienta: Claude Code (Anthropic, modelo Claude Opus 5.5), en la rama `feat/envmond-web`, creada desde `feat/envmond-servicio` (Fase B). Después de integrarse los PR #9 y #10 se hizo merge de `origin/main` (`5245e47`, sin conflictos).

Este archivo resume las sesiones y no es una exportación completa de la conversación. Continúa el registro #14 (Fase B).

## Decisiones de Mateo

- **Biblioteca HTTP:** CivetWeb (MIT) vendorizado sin modificar en el commit `3309a6ca`, con `VERSION`, `VERSION.sha256` y `LICENSE.md`. No la release v1.16, porque le faltan correcciones de seguridad posteriores. No el commit siguiente, `588860e3`, porque no compila y su CI falla.
- **Rechazo de `Transfer-Encoding`:** en los manejadores de POST, 400 si la petición trae `Transfer-Encoding`; solo se aceptan cuerpos con `Content-Length` ≤ 4 KiB. Cubre en `envmond` lo que `588860e3` iba a corregir en CivetWeb.
- **API:** proponer `interfaces.md` §2bis sin cambiar los campos de §2. Juan Fernando debe aprobarla en la revisión del PR, porque sus vistas dependen de ella.
- **Sin sesión:** la contraseña va en cada POST de ajustes (RF-32), con un límite de 5 intentos y un bloqueo de 30 s.
- **Hora del navegador:** el reloj se ajusta solo si marca antes de 2026-01-01, con `CAP_SYS_TIME`. La unidad tiene solo esa capacidad y `CAP_NET_BIND_SERVICE` (puerto 80).
- **RF-61:** `proceso` vale `"desconocido"` para los sockets de otros usuarios, sin `CAP_SYS_PTRACE`.
- **Páginas:** las de bring-up y ajustes las hace Mateo; `index.html` es provisional y lo reemplaza Juan Fernando.
- **Integración web:** cubrir el bring-up con redirecciones, el 409 tras configurar, los ajustes con contraseña correcta, incorrecta y vacía, el bloqueo con 429, `Transfer-Encoding` y `/api/estado` frente a una trama normal, una con estado ≠ 0 y "sin datos" tras 5 s; todo también con Valgrind.
- **Mutación:** aceptar ajustes sin verificar la contraseña, quitar el bloqueo de intentos, no escapar el nombre en el JSON y permitir `POST /api/bringup` en modo normal.
- **PR:** contra `main`, con Juan Fernando como reviewer y la aprobación de §2bis como punto explícito.

## Trabajo de la herramienta

- **Código:**
  - `web.{c,h}`: JSON con escape, formulario urlencoded con límites, `Origin`, límite de intentos e historial desde los CSV.
  - `puente.{c,h}`: vista bajo un mutex corto, buzón de una posición con `eventfd` y plazo de 2 s, y métricas pedidas al lazo.
  - `http.{c,h}`: rutas, redirecciones, cabeceras de seguridad y CORS desactivado.
  - `config.c`: pasó a `crypt_r` porque `crypt` no es seguro con varios hilos.
  - `envmond.c`: opciones `--http-puerto` y `--www-dir`, y ajuste del reloj.
  - Páginas en `linux/www/` y la unidad systemd.
- **Rechazo de `Transfer-Encoding`:** se leyó en `civetweb.c` (`get_request`) que CivetWeb acepta `chunked`, ignora `Content-Length` si vienen los dos y deja `content_length = -1` sin cabecera. Por eso `leer_formulario` responde 400 `transfer_encoding` con cualquier valor (también `identity`) y **411 `sin_longitud`** si falta `Content-Length` (propuesta de la herramienta, aceptada por Mateo el 2026-11-29). Está documentado en §2bis (tabla de errores y orden de las comprobaciones).
- **Pruebas:**
  - CMocka: 13 de `web`, 6 de `puente` (con un hilo que simula el lazo) y `pu15_verificacion_concurrente` (4 hilos).
  - Integración en host, casos F (web: 44 comprobaciones) y G (`/api/estado` frente a las tramas: 11). En total 83/83 y, bajo Valgrind, 97/97 (0 errores, sin fugas). También pasaron `make -C linux clean all check`, `test` (114 pruebas), `valgrind` y `make -C tests check`.
- **Mutación** (cada mutante sobre una copia de seguridad, restaurada después):

| Mutante | Resultado |
|---|---|
| M1: ajustes sin verificar la contraseña | Detectado: fallan 3 comprobaciones de integración (401, "no cambia nada", 429) |
| M2: sin bloqueo de intentos | Detectado: falla la del 429 con `Retry-After` |
| M3: nombre sin escapar en `/api/estado` y `/api/config` | Detectado: falla `json_estado_sin_datos_y_con_datos` de `test_web` |
| M4a: bring-up en modo normal, quitando solo la comprobación de `http.c` | **No detectado, como se esperaba:** el lazo vuelve a comprobar el modo y responde 409 (defensa en profundidad, aceptada por Mateo y explicada en la guía §7.2) |
| M4b: bring-up en modo normal, quitando también la comprobación del lazo | Detectado: fallan 3 (el segundo bring-up da 200 y cambia la contraseña) |

  M1 y M2 solo los detecta la integración; no hay prueba unitaria de los manejadores HTTP.
- **Documentación:**
  - guía de estudio, §7: CivetWeb y el commit elegido, el puente, la seguridad del formulario, la hora del navegador y el análisis de RF-46 con la Raspberry Pi Zero 2 W; también preguntas 11 a 15 y limitaciones;
  - `requerimientos.md` §6 y `arquitectura.md` §5 y D4, con la biblioteca HTTP decidida;
  - `interfaces.md` §2bis, este registro, la fila 15 de `uso-ia.md` y `roles.md`.

## Pendiente

- Aprobación de `interfaces.md` §2bis por Juan Fernando.
- RF-46: decidir con Andrew el acceso al bring-up. La recomendación es un punto de acceso Wi-Fi propio (guía §7.5 y `requerimientos.md` §6, ya actualizada para la Zero 2 W); falta decidir también cómo se une el equipo a la red después.
- En la Raspberry Pi Zero 2 W: compilación aarch64, RAM de CivetWeb, puerto 80 y `CAP_SYS_TIME` con systemd; verificación formal de PI-14, PB-02, PB-03 y PB-06 por Juan Fernando.
- Actualizar CivetWeb cuando se publique la corrección de `chunked` + `Content-Length`.

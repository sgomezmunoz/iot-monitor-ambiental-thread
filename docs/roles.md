# Roles, actividades y aportes

Se actualiza a lo largo del proyecto. Cada integrante registra sus aportes con enlaces a commits, PR o documentos.

## Roles

El equipo tiene **tres integrantes**: Andrew, Mateo y Juan Fernando. No se unió un cuarto integrante, así que sus tareas se repartieron entre los tres (2026-11-19).

| Integrante | Rol | Responsabilidades |
|---|---|---|
| Andrew | **Firmware, hardware e integración física** | Firmware del STM32 (sensor DHT11, UART, validación, LED, botón y watchdog). Bring-up físico de la Raspberry Pi Zero W (imagen, red Wi-Fi, SSH y UART PL011), cableado, alimentación, montaje y pruebas experimentales. Implementa el extremo STM32 del protocolo; no desarrolla `envmond`. |
| Mateo | **Servicio Linux y datos** | Implementa `envmond` en C: UART Linux, parser, latido, alarmas, configuración, reset y recuperación, registros, API HTTP y supervisión del proceso; construye las páginas de bring-up y ajustes y, desde el 2026-11-29, el dashboard (medición actual e historial) y la página de diagnóstico, sobre el diseño base de Juan Fernando, y redacta el manual de usuario. Coordina la matriz de verificación y la declaración de IA. |
| Juan Fernando (Fercho) | **Interfaz, instrumentación y producto** | Hizo el diseño base del dashboard ([docs/disenos/dashboard-v0-fercho.html](disenos/dashboard-v0-fercho.html)); las vistas web pasaron a Mateo el 2026-11-29 por acuerdo del equipo. Métricas desde `/proc` y `/sys` (módulo `metrics`); soporte de pruebas en host con `socat`, `make test` y Valgrind cuando proceda. Diseña la carcasa junto con Andrew y prepara video y pruebas de aceptación; el manual de usuario pasó a Mateo el 2026-11-29 por acuerdo del equipo. |

La frontera entre los roles está en [interfaces.md](interfaces.md): mientras esos contratos se respeten, cada uno puede avanzar sin esperar a los demás.

## Regla de verificación

Nadie verifica lo que implementó. Propuesta de verificación cruzada:

| Implementa | Verifica |
|---|---|
| Andrew (firmware y hardware) | Juan Fernando (instrumentos) o Mateo (integración funcional) |
| Mateo (`envmond`, configuración y vistas web) | Andrew o Juan Fernando |
| Juan Fernando (métricas de `/proc` y carcasa) | Andrew o Mateo |
| Andrew + Mateo (integración UART y reset) | Juan Fernando |
| Mateo + Juan Fernando (API, métricas y visualización) | Andrew |

Las pruebas de desarrollo propias son válidas, pero la **verificación formal** la realiza alguien que no figure entre sus implementadores.

Participaciones en la matriz (una prueba compartida cuenta para cada implementador; recalculadas el 2026-11-30 sobre la matriz de `main` más el traspaso del manual de usuario): Andrew 26 implementaciones y 7 verificaciones; Mateo 35 y 7; Juan Fernando 7 y 39. **Estos conteos no equivalen a horas de trabajo.**

## Registro de actividades

| Fecha | Integrante | Actividad | Evidencia |
|---|---|---|---|
| 2026-11-13 | Andrew | Definición del alcance, protocolo UART, requerimientos, matriz de verificación y estructura del repositorio | Commit `803936e` |
| 2026-11-13 | Andrew | Definición de roles e interfaces entre subsistemas | Commit `a8aea09` |
| 2026-11-13 | Mateo | Propuesta v0.2 de requerimientos, matriz de verificación, descripción y protocolo | PR #1 |
| 2026-11-19 | Mateo | Arquitectura, índice de documentación y propuesta inicial de reparto | PR #2, primer commit |
| 2026-11-19 | Andrew (asistencia de ChatGPT) | Ajuste de roles, verificación y arquitectura tras auditoría de PR #2 | PR #2, commit de seguimiento; revisión humana pendiente |
| 2026-11-26 | Mateo | Parser UART de envmond y pruebas PU-04, PU-05 y PU-06, con asistencia de Claude Code | Rama feat/parser (PR pendiente de verificación por Juan Fernando) |
| 2026-11-27 | Mateo | Fase A de `envmond`: módulos `config`, `alarm` y `logger` y pruebas PU-07, PU-09, PU-11, PU-13, PU-14 y PU-15, con asistencia de Claude Code; guía de estudio `docs/guia-envmond.md` | Rama `feat/envmond-logica` (PR pendiente de verificación por Juan Fernando) |
| 2026-11-27 | Mateo | Reasignación de la verificación formal de Andrew a Juan Fernando en PU-07, PU-09, PU-13, PU-14, PI-07, PI-14 y PB-02, por disponibilidad de Andrew. Se mantiene la regla: nadie verifica lo que implementa (Mateo implementa esas pruebas; Juan Fernando no figura como implementador) | `docs/matriz-verificacion.md`, columna «Verifica» |
| 2026-11-27 | Mateo | Fase B de `envmond`: UART, factory reset recuperable (PU-12), núcleo del servicio, lazo `poll`, unidad systemd e integración en host con `socat`, con asistencia de Claude Code; decisión de arquitectura: un hilo de servicio + hilos HTTP de CivetWeb con mutex | Rama `feat/envmond-servicio` (PR pendiente de verificación por Juan Fernando; depende del PR #9) |
| 2026-11-29 | Mateo | Fase C de `envmond`: servidor HTTP con CivetWeb `3309a6ca` vendorizado, API de `interfaces.md` §2bis (propuesta pendiente de aprobar por Juan Fernando), páginas de bring-up y ajustes, `index.html` provisional, hora del navegador con `CAP_SYS_TIME` y puerto 80, con asistencia de Claude Code | Rama `feat/envmond-web` (PR pendiente de revisión por Juan Fernando) |
| 2026-11-29 | Mateo | Traspaso de las vistas web (dashboard, historial y diagnóstico) de Juan Fernando a Mateo, por acuerdo del equipo, porque Juan Fernando se dedica a otras tareas. Para mantener la regla (nadie verifica lo que implementa), la verificación formal de PI-10, PI-15 y PS-10 pasa de Mateo a Andrew, que hará las pruebas en la Raspberry Pi Zero 2 W. PI-10 y PI-15 quedan implementadas por Mateo + Juan Fernando (página de Mateo, métricas `metrics` de Juan Fernando); PS-10, por Mateo (y su criterio apunta a `linux/www/`). PI-08 ya tenía a Mateo como implementador y a Andrew como verificador: sin cambio. PU-08 (módulo `metrics`, de Juan Fernando) sigue con Mateo como verificador | `docs/matriz-verificacion.md`, columnas «Implementa» y «Verifica» |
| 2026-11-29 | Mateo | Vistas web de `envmond`: `index.html`/`index.css`/`index.js` (medición actual, estado, LED esperados e historial con gráficas SVG) y `diagnostico.html`/`diagnostico.js` (RF-60 a RF-64), con asistencia de Claude Code. **Crédito:** el diseño base es de Juan Fernando (Fercho), hecho con Gemini, según lo informó Juan Fernando; se conserva sin cambios en `docs/disenos/dashboard-v0-fercho.html` (commit con `Co-Authored-By` de juanfermc31) | Rama `feat/vistas-web`; `docs/uso-ia.md` fila 16 |
| 2026-11-29 | Mateo | Registro de verificaciones ya hechas. **Juan Fernando** verificó al aprobar los PR, con capturas de `make -C linux test` y `valgrind` en su máquina: PU-04, PU-05 y PU-06 (PR #5, revisión del 2026-11-26), PU-07, PU-09, PU-11, PU-13, PU-14 y PU-15 (PR #9, 2026-11-29) y PU-12 (PR #10, 2026-11-29); las 10 pasan a «Aprobada». **Mateo** verificó PU-08 (módulo `metrics`, de Juan Fernando) sobre `main` `241a600`: 2/2 pruebas y Valgrind sin errores, pero queda «En curso» porque la prueba usa datos sintéticos en vez de copias de `/proc` de la placa y no compara la CPU con un valor esperado. No cambia ningún verificador ni responsable. Juan Fernando debe confirmar en la revisión del PR que las verificaciones a su nombre son correctas | `docs/matriz-verificacion.md`, `tests/registro.md` (enlaces a las revisiones), `tests/evidencias/pu08-*.txt`; fila 9 de `docs/uso-ia.md` |
| 2026-11-29 | Mateo | Traspaso del manual de usuario de Juan Fernando a Mateo, por acuerdo del equipo, porque Juan Fernando se dedica a otras tareas. En la matriz, PB-05 (bring-up por una persona externa con el manual impreso) pasa a implementación de Mateo; la verificación sigue a cargo de una persona externa, así que la regla se mantiene. Reescritura de `docs/manual-usuario.md` (v0.4) para la Raspberry Pi Zero 2 W, con asistencia de Claude Code; los pasos de red del primer uso quedan «por confirmar» hasta decidir RF-46 con Andrew | `docs/manual-usuario.md`, `docs/matriz-verificacion.md` (PB-05); `docs/uso-ia.md` fila 17 |
| 2026-11-30 | Mateo | La revisión del PR #12 pasa de Andrew a Juan Fernando por tiempo antes de la entrega | PR #12, revisor `juanfermc31` |
| 2026-11-30 | Mateo | Placa final Raspberry Pi Zero W; actualización de los documentos que nombraban la Milk-V o la Zero 2 W, incluidos documentos de Andrew, por decisión del equipo. RNF-09: se quita «el puerto Ethernet» (la Zero W no lo tiene) y se agrega «sin tapar la antena Wi-Fi con metal», igual que PS-07. Las decisiones de `requerimientos.md` §6 sobre RAM, hora, `crypt` `$6$`, Valgrind y pines de la UART se marcan resueltas con la evidencia de Andrew. En `tests/evidencias/zero-w-armv6.md` (evidencia de Andrew) solo cambia la frase «El diseño conserva la Zero 2 W como SBC de destino» por «La Raspberry Pi Zero W de este banco es la placa final del proyecto (decisión del equipo, 2026-11-30)»; el resto del archivo no se toca. Sin cambios en la matriz, en el manual ni en el código (solo comentarios) | Rama `docs/placa-pi-zero-w`; `tests/evidencias/zero-w-armv6.md`; `docs/uso-ia.md` fila 18 |
| 2026-12-01 | Andrew | Consolidación del despliegue de la Fase C en la Zero W con DHT11 real. Registro de reinicio supervisado, diagnóstico y una hora de CPU y RSS, con asistencia de Codex. Se aclaró la placa de PU-08 conservando la fila histórica | [Evidencia Fase C](../tests/evidencias/fase-c-zero-w-2026-12-01.md) y [registro de ejecuciones](../tests/registro.md) |
| 2026-12-08 | Mateo | Pulido final; se quitan las menciones a la Milk-V de los documentos técnicos (queda la D9), se completa la evidencia multimedia y PB-05/PB-06 vuelven a Pendiente por coherencia con la sección 8 | Rama `docs/pulido-final`; `tests/evidencias/multimedia.md`; `docs/matriz-verificacion.md` (PB-05, PB-06); `docs/uso-ia.md` fila 29 |

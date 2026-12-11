# Registro de asistencia IA #16: vistas web de `envmond`

Fecha: 2026-11-29. Responsable: Mateo. Diseño base: Juan Fernando (Fercho).

Este archivo resume dos usos de IA y no es una exportación completa de ninguna conversación.

## (a) Diseño base de Juan Fernando: Gemini

Juan Fernando hizo un primer diseño del dashboard con Gemini, según lo informó él mismo. Mateo no tiene la transcripción de esa conversación. El archivo resultante se guarda **sin cambios** en [`docs/disenos/dashboard-v0-fercho.html`](../disenos/dashboard-v0-fercho.html), con `Co-Authored-By` de juanfermc31 en su commit, para que el aporte quede trazable.

**Nota sobre la herramienta:** el archivo original trae metadatos que parecen de otra herramienta (`<meta name="artifact-type" content="dashboard">` y `<meta name="design-style" content="carbon">`). Aun así, la fuente que declaró Juan Fernando es Gemini, y así queda registrada.

Qué traía el diseño, según la revisión de Mateo frente a `interfaces.md`:

- Encabezado y franja de aviso.
- Tarjetas de temperatura y humedad con un medidor de rango.
- Tarjeta de estado con un espejo de los LED.
- Cinta de contadores UART y STM32.
- Historial con rangos de 1 a 168 h, resumen, dos gráficas SVG interactivas (ratón, toque y teclado) y una tabla filtrable.
- Sección de "tramas JSON" y nota sobre la CSP.

Usaba los campos del contrato. Los problemas encontrados:

- CSS y JS en línea, más `onclick`/`onchange` y `style=`, que la CSP `default-src 'self'` bloquea.
- Un **simulador** que generaba datos cuando fallaba la API.
- Umbrales fijos de 18–22 °C y 35–50 % HR.
- La prioridad de los LED no coincidía con `protocolo-uart.md` §5: "sin latido" iba antes que la falla de sensor, y lo deducía de `seg_desde_ultima`, que mide el tiempo desde la última trama del STM32, no el latido de Linux.
- `innerHTML` para construir filas y tooltips.

## (b) Adaptación: Claude Code (Anthropic, Claude Opus 5.5)

Rama `feat/vistas-web`, desde `origin/main` (`241a600`).

### Decisiones de Mateo

- Aportes del equipo y créditos:
  - Las vistas pasan de Juan Fernando a Mateo, por acuerdo del equipo.
  - El primer commit guarda el original sin cambios. No se sirve desde `www/`.
- Datos mostrados:
  - **Sin datos inventados:** si la API falla, se muestran "Sin conexión con el equipo" y valores en "—".
  - Estado y LED solo desde `estado_sistema` y `medicion.estado_sensor`, con la prioridad reset > falla de sensor > alarma > bring-up > normal.
  - Con `uart.seg_desde_ultima` nulo o mayor de 7 s: "Sin datos del STM32" y LED "desconocido".
  - La alarma se muestra solo con `estado_sistema = 2`. La comparación instantánea en las tarjetas se llama "lectura actual fuera del perfil".
  - Los umbrales vienen de `GET /api/config` (`config`). Sin config no se compara: no se usan los valores sugeridos.
- Páginas y periodicidad:
  - Estado cada 2 s; historial y perfil cada 60 s.
  - Diagnóstico: `GET /api/diagnostico` cada 2 s. Las tramas JSON de `/api/diagnostico` y `/api/estado` se ven ahí, y `/api/estado` solo se pide con el panel abierto. Sin historial, porque a 168 h son ~10 000 filas.
  - Ajustes conserva `estilo.css` y solo gana la navegación.
- Documentación y matriz:
  - `interfaces.md` §2: solo cambia la línea del rol de las vistas.
  - PI-10, PI-15 y PS-10 pasan a verificación de Andrew, y PS-10 apunta a `linux/www/`. PI-08 no cambia.

### Trabajo de la herramienta

- **`index.css`:** el CSS del diseño sin el panel del simulador, más la navegación, el LED "desconocido", clases para las gráficas SVG y bloques del diagnóstico.
  - Los colores de las gráficas pasan de atributos `fill="var(...)"` a clases, porque los atributos de presentación no aceptan `var()` en todos los navegadores.
  - Se agregó `[hidden] { display: none !important; }`: en el diseño original, las clases con `display` anulaban el atributo `hidden`, así que el estado vacío y las gráficas podían verse a la vez.
- **`index.html` e `index.js`:**
  - Eventos con `addEventListener` y DOM con `createElement`/`textContent`.
  - Posiciones del medidor con `element.style.left` (CSSOM, que la CSP permite, a diferencia del atributo `style=`).
  - El eje X de las gráficas va por tiempo (`inicio`), no por índice, y la serie se corta en los huecos mayores que 1,5 intervalos.
  - Peticiones con un plazo de 5 s y sin solaparse.
  - El espacio de nombres SVG se toma del `<svg>` de la página, para no escribir una URL en el JS.
- **`diagnostico.html` y `diagnostico.js`:** sistema con barras de uso, tablas de interfaces y puertos con su proceso, UART, STM32 (con "Sin STA todavía" si es null; `causa_reset` con su texto de `protocolo-uart.md`; `err_i2c` como "Errores del sensor") y consumo de `envmond`.
- **Redirecciones:** en `http.c` (`antes_de_cada_peticion`), en modo normal no se filtra ningún archivo, así que los recursos nuevos se sirven. En bring-up todo lo que no es el formulario redirige a `/bringup.html`, como manda §2bis. **No hizo falta cambiar `http.c`.**
- **Integración** (caso F, 12 comprobaciones nuevas):
  - En bring-up, `/diagnostico.html` redirige.
  - En normal, `/`, `index.css`, `index.js`, `diagnostico.html`, `diagnostico.js` y `ajustes.html` responden 200.
  - Solo hay recursos locales en `src`/`href`.
  - Todo `<script>` lleva `src`.
  - Sin `innerHTML`, `eval` ni `setAttribute("style")` en los JS.
  - Cada identificador con guion bajo de `index.js` y `diagnostico.js` existe en `interfaces.md`. Las variables propias van en camelCase para que la prueba tenga sentido. Limitación: no cubre campos de una palabra (`ts`, `hr`, `prom`, `fw`).
  - La comprobación de CSP ahora busca cualquier `on…=` y `javascript:`, no solo `onclick=`.
- **Resultados en host:**
  - `make -C linux clean all check`, `test` (114 pruebas) y `valgrind` (0 errores en los 29 informes).
  - `integracion`: 95/95. `integracion-valgrind`: 109/109.
- **Mutación** (sobre una copia de `www/`, restaurada después; los 5 mutantes detectados):

| Mutante | Comprobación que falla |
|---|---|
| `onclick="x()"` en `index.html` | sin scripts ni estilos en línea (CSP) |
| `style="color:red"` en `diagnostico.html` | la misma |
| CSS desde `https://cdn.example` | solo recursos locales; RNF-12 sin URLs externas |
| campo `secuencia_env`, que no está en el contrato | `index.js solo usa campos de interfaces.md (fuera: secuencia_env)` |
| `innerHTML` en `diagnostico.js` | los JS no usan `innerHTML`, `eval` ni atributos `style` |

- **Revisión visual:** Chrome headless contra `envmond` en el host con el simulador del STM32 y 26 h de historial sintético. Se revisaron tres casos (normal, sin API y `envmond` sin STM32) y no hubo errores de consola ni de CSP.
  - Esta revisión llevó a dos ajustes: los puertos ya no muestran separador de miles, y el color de "SYS: n" depende solo del código.
- **Documentación:** la matriz (PI-10, PI-15 y PS-10), `roles.md` (responsabilidades, verificación cruzada, conteos y registro con el crédito a Juan Fernando), `interfaces.md` §2 (rol), la guía §7.6, la fila 16 de `uso-ia.md` y este resumen.

## Pendiente

- Verificación formal de PI-08, PI-10, PI-15 y PS-10 por Andrew en la Raspberry Pi Zero 2 W, incluido el celular sin internet.
- Probar el aspecto en el navegador de un celular real (RNF-12). Hasta ahora solo hay capturas de escritorio en headless.

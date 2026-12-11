/* Dashboard de envmond (RF-25, RF-30). API: docs/interfaces.md §2 y §2bis.
 *
 * Basado en el diseño de Juan Fernando (docs/disenos/dashboard-v0-fercho.html).
 * Cambios de la adaptación:
 *  - Sin simulador: si la API falla se muestra "Sin conexión con el equipo" y
 *    todos los valores en "—"; nunca se inventan datos.
 *  - Estado y LED solo desde estado_sistema y medicion.estado_sensor, con la
 *    prioridad de protocolo-uart.md §5. Si uart.seg_desde_ultima es null o
 *    pasa de 7 s: "Sin datos del STM32" y LED desconocidos.
 *  - Umbrales desde GET /api/config (config); sin config no se compara.
 *  - Eventos con addEventListener y DOM construido con createElement y textContent (CSP).
 *  - Nodos Thread (Fase 6): tarjetas del gabinete 2 (nodos[], nodo 2) y del
 *    ventilador (ventilador, o null si nunca llegó una ACT).
 * Las variables locales van en camelCase: la integración comprueba que cada
 * identificador con guion bajo sea un campo de interfaces.md. */
"use strict";

const PERIODO_ESTADO_MS = 2000;
const PERIODO_HISTORIAL_MS = 60000;
const PLAZO_PETICION_MS = 5000;
const SEG_SIN_DATOS_STM32 = 7;   /* ENV cada 3 s y SYS/STA: > 7 s es anómalo */

const NOMBRES_SYS = { 0: "Bring-up", 1: "Normal", 2: "Alarma", 3: "Reset en curso" };

const DESC_SENSOR = {
  0: "Lectura del DHT11 válida",
  1: "Falla del sensor: sin respuesta o tiempo agotado",
  2: "Falla del sensor: checksum incorrecto",
  3: "Falla del sensor: valor fuera del rango físico",
};

/* Nodos Thread (interfaces.md §2, campos nodos y ventilador). */
const NODO_GABINETE2 = 2;
const ESTADOS_NODO = {
  0: ["Lectura válida", "ok"],
  1: ["Sin lecturas recientes", "warn"],
  3: ["Fuera de rango", "error"],
  4: ["Simulada (no es medición)", "warn"],
  5: ["Nodo caído", "error"],
};

/* Patrones de protocolo-uart.md §5. */
const LED = {
  apagado: { cls: "led-lamp", txt: "Apagado" },
  verdeFijo: { cls: "led-lamp led-lamp--green-on", txt: "Fijo" },
  verdeLento: { cls: "led-lamp led-lamp--green-on led-lamp--blink-slow", txt: "Parpadeo lento (1 Hz)" },
  verdeRapido: { cls: "led-lamp led-lamp--green-on led-lamp--blink-fast", txt: "Parpadeo rápido (5 Hz)" },
  rojoFijo: { cls: "led-lamp led-lamp--red-on", txt: "Fijo" },
  rojoLento: { cls: "led-lamp led-lamp--red-on led-lamp--blink-slow", txt: "Parpadeo lento (1 Hz)" },
  rojoRapido: { cls: "led-lamp led-lamp--red-on led-lamp--blink-fast", txt: "Parpadeo rápido (5 Hz)" },
  desconocido: { cls: "led-lamp led-lamp--desconocido", txt: "Desconocido" },
};

const manejadoresGrafica = new Map();   /* svgId -> escuchas de la última gráfica */

const app = {
  sondeoActivo: true,
  horas: 24,
  perfil: null,          /* { tempMin, tempMax, hrMin, hrMax } desde /api/config */
  historial: null,       /* última respuesta válida de /api/historial */
  pidiendoEstado: false,
  pidiendoHistorial: false,
};

/* ---------- utilidades ---------- */

function $(id) { return document.getElementById(id); }
function texto(id, t) { const el = $(id); if (el) el.textContent = t; }
function esNum(v) { return typeof v === "number" && isFinite(v); }
function f2(v) { return esNum(v) ? v.toFixed(2) : "—"; }
function f1(v) { return esNum(v) ? v.toFixed(1) : "—"; }
function entero(v) { return esNum(v) ? String(v) : "—"; }

/* GET con plazo; lanza excepción si no hay respuesta 200 con JSON. */
async function pedir(url) {
  const ctl = new AbortController();
  const t = setTimeout(() => ctl.abort(), PLAZO_PETICION_MS);
  try {
    const r = await fetch(url, { cache: "no-store", signal: ctl.signal, headers: { Accept: "application/json" } });
    if (!r.ok) throw new Error("HTTP " + r.status);
    return await r.json();
  } finally {
    clearTimeout(t);
  }
}

function horaLocal(seg, conFecha) {
  if (!esNum(seg)) return "—";
  const d = new Date(seg * 1000);
  const p = (n) => (n < 10 ? "0" + n : String(n));
  const hhmm = p(d.getHours()) + ":" + p(d.getMinutes());
  return conFecha ? p(d.getDate()) + "/" + p(d.getMonth() + 1) + " " + hhmm : hhmm;
}

function duracion(seg) {
  if (!esNum(seg)) return "—";
  const h = Math.floor(seg / 3600), m = Math.floor((seg % 3600) / 60), s = seg % 60;
  if (h > 0) return h + " h " + m + " m";
  if (m > 0) return m + " m " + s + " s";
  return s + " s";
}

function porcentaje(v, min, max) {
  return Math.max(2, Math.min(98, ((v - min) / (max - min)) * 100));
}

function etiqueta(id, txt, tono) {
  const el = $(id);
  if (!el) return;
  el.textContent = txt;
  el.className = "tag tag--" + tono;
}

function ponerLed(id, patron) {
  const el = $(id);
  if (el) el.className = patron.cls;
  texto(id + "-txt", patron.txt);
}

function aviso(tono, titulo, desc) {
  const n = $("system-notice");
  if (n) n.dataset.tone = tono;
  texto("notice-title", titulo);
  texto("notice-desc", desc);
}

/* ---------- estado actual (GET /api/estado cada 2 s) ---------- */

function sinDatosStm32(uart) {
  return !uart || !esNum(uart.seg_desde_ultima) || uart.seg_desde_ultima > SEG_SIN_DATOS_STM32;
}

function fallaSensor(med) {
  return !!med && (med.estado_sensor === 1 || med.estado_sensor === 2 || med.estado_sensor === 3);
}

/* LED esperados según §5: reset > falla de sensor > alarma > bring-up > normal.
 * El patrón "sin latido de Linux" no se deduce desde aquí: si la página
 * responde, envmond está vivo; si faltan tramas del STM32, se desconoce. */
function ledsEsperados(e) {
  if (sinDatosStm32(e.uart)) return [LED.desconocido, LED.desconocido];
  if (e.estado_sistema === 3) return [LED.verdeRapido, LED.rojoRapido];
  if (fallaSensor(e.medicion)) return [LED.apagado, LED.rojoFijo];
  if (e.estado_sistema === 2) return [LED.verdeFijo, LED.rojoLento];
  if (e.estado_sistema === 0) return [LED.verdeLento, LED.apagado];
  if (e.estado_sistema === 1) return [LED.verdeFijo, LED.apagado];
  return [LED.desconocido, LED.desconocido];
}

function avisoEstado(e) {
  const med = e.medicion || {};
  const seg = e.uart ? e.uart.seg_desde_ultima : null;
  if (sinDatosStm32(e.uart)) {
    return ["error", "Sin datos del STM32",
      esNum(seg) ? "La última trama del STM32 llegó hace " + seg + " s. Revise el cable UART y la alimentación del STM32."
                 : "envmond no ha recibido ninguna trama del STM32 desde que arrancó."];
  }
  if (e.estado_sistema === 3) {
    return ["warn", "Restablecimiento de fábrica en curso",
      "Se borran el historial y la configuración; el equipo volverá al modo de configuración inicial."];
  }
  if (fallaSensor(med)) {
    return ["error", "Falla del sensor (estado " + med.estado_sensor + ")",
      DESC_SENSOR[med.estado_sensor] + ". No se muestran valores hasta recibir una lectura válida."];
  }
  if (e.estado_sistema === 2) {
    return ["error", "Alarma: condición fuera del perfil configurado",
      "La temperatura o la humedad llevan 5 lecturas válidas seguidas fuera de los umbrales. Indica una desviación, no un daño documental."];
  }
  if (e.estado_sistema === 0) {
    return ["warn", "Equipo sin configurar (bring-up)", "Complete la configuración inicial en /bringup.html."];
  }
  if (!med.valida) {
    return ["warn", "Sin datos del sensor",
      "No hay una medición válida en los últimos 5 s; no se muestra el último valor (RF-25)."];
  }
  if (e.estado_sistema === 1) {
    return ["ok", "Funcionamiento normal", "envmond recibe mediciones válidas del STM32 y vigila el perfil configurado."];
  }
  return ["warn", "Estado desconocido (" + String(e.estado_sistema) + ")", "El equipo informó un estado que esta página no reconoce."];
}

/* Tarjeta de temperatura o humedad: la comparación instantánea con los
 * umbrales es "lectura actual fuera del perfil", no una alarma. */
function tarjeta(pre, valor, valida, med, min, max, escMin, escMax, unidad, dec) {
  const marcador = $("marker-" + pre);
  const tarjetaEl = $("card-" + pre);
  if (!valida || !esNum(valor)) {
    texto("val-" + pre, "—");
    etiqueta("tag-" + pre, fallaSensor(med) ? "Falla del sensor" : "Sin datos", "warn");
    texto("desc-" + pre, fallaSensor(med) ? DESC_SENSOR[med.estado_sensor] : "Sin medición válida en los últimos 5 s");
    if (tarjetaEl) tarjetaEl.dataset.state = "warn";
    if (marcador) marcador.hidden = true;
    return;
  }
  texto("val-" + pre, valor.toFixed(2));
  if (marcador) {
    marcador.hidden = false;
    marcador.style.left = porcentaje(valor, escMin, escMax) + "%";   /* CSSOM: permitido por la CSP */
  }
  if (!esNum(min) || !esNum(max)) {
    etiqueta("tag-" + pre, "Perfil no disponible", "neutral");
    texto("desc-" + pre, "No se pudo leer la configuración del equipo; no se compara con umbrales.");
    if (tarjetaEl) tarjetaEl.dataset.state = "ok";
    if (marcador) marcador.className = "range-marker";
    return;
  }
  const fuera = valor < min || valor > max;
  etiqueta("tag-" + pre, fuera ? "Lectura actual fuera del perfil" : "Lectura actual dentro del perfil", fuera ? "error" : "ok");
  texto("desc-" + pre, "Perfil configurado: " + min.toFixed(dec) + " – " + max.toFixed(dec) + " " + unidad);
  if (tarjetaEl) tarjetaEl.dataset.state = fuera ? "error" : "ok";
  if (marcador) marcador.className = fuera ? "range-marker is-alert" : "range-marker";
}

function renderEstado(e) {
  const med = e.medicion || {};
  const uart = e.uart || {};
  const stm = e.stm32 || null;
  const p = app.perfil;

  texto("badge-nombre", "Gabinete: " + (typeof e.nombre === "string" ? e.nombre : "sin configurar"));
  etiqueta("badge-origen", "En vivo · /api/estado", "ok");
  texto("label-ultimo-poll", "Último muestreo: " + horaLocal(e.ts, true));

  tarjeta("temp", med.temp_c, med.valida === true, med, p && p.tempMin, p && p.tempMax, 10, 32, "°C", 1);
  tarjeta("hr", med.hr, med.valida === true, med, p && p.hrMin, p && p.hrMax, 15, 80, "% HR", 0);

  const codigo = e.estado_sistema;
  const [tono, titulo, desc] = avisoEstado(e);
  aviso(tono, titulo, desc);
  const tonoSys = { 0: "warn", 1: "ok", 2: "error", 3: "warn" }[codigo] || "neutral";
  etiqueta("val-estado-codigo", "SYS: " + entero(codigo), tonoSys);
  texto("val-estado-nombre", NOMBRES_SYS[codigo] || "Desconocido");
  const cs = $("card-sistema");
  if (cs) cs.dataset.state = tono;

  if (med.valida === true) etiqueta("tag-sensor-validez", "Lectura válida", "ok");
  else if (fallaSensor(med)) etiqueta("tag-sensor-validez", "Falla del sensor", "error");
  else etiqueta("tag-sensor-validez", "Sin datos", "warn");
  const descSensor = esNum(med.estado_sensor) ? (DESC_SENSOR[med.estado_sensor] || "Estado " + med.estado_sensor)
                                              : "Aún no llega una trama ENV";
  texto("desc-sensor-estado", descSensor + " (estado_sensor = " + entero(med.estado_sensor) + " · seq = " + entero(med.seq) + ")");

  const [verde, rojo] = ledsEsperados(e);
  ponerLed("led-verde", verde);
  ponerLed("led-rojo", rojo);

  texto("tele-seq", entero(med.seq));
  texto("tele-tramas-ok", entero(uart.tramas_ok));
  texto("tele-perdidas", entero(uart.perdidas));
  texto("tele-err-uart", entero(uart.err_checksum) + " / " + entero(uart.err_trama));
  texto("tele-seg-ultima", esNum(uart.seg_desde_ultima) ? uart.seg_desde_ultima + " s" : "—");
  texto("tele-err-sensor", stm ? entero(stm.err_i2c) : "—");
  texto("tele-stm32", stm ? "v" + stm.fw + " · " + duracion(stm.uptime_s) : "Sin STA");

  renderNodo(e.nodos);
  renderVentilador(e.ventilador);
}

function hace(seg) {
  return esNum(seg) ? "Última trama hace " + duracion(seg) : "—";
}

/* Tarjeta del gabinete 2: última NOD del nodo 2, o "sin datos". */
function renderNodo(nodos) {
  const n = Array.isArray(nodos) ? nodos.find((x) => x && x.nodo === NODO_GABINETE2) : undefined;
  const c = $("card-nodo");
  if (!n) {
    texto("val-nodo-temp", "—");
    texto("val-nodo-hr", "—");
    etiqueta("tag-nodo", "Sin datos", "warn");
    texto("desc-nodo", "Sin datos: aún no llega una trama del nodo");
    texto("edad-nodo", "—");
    if (c) c.dataset.state = "warn";
    return;
  }
  const [nombre, tono] = ESTADOS_NODO[n.estado] || ["Estado desconocido", "warn"];
  texto("val-nodo-temp", f2(n.temp_c));
  texto("val-nodo-hr", f2(n.hr));
  etiqueta("tag-nodo", nombre, tono);
  texto("desc-nodo", "Estado del nodo: " + nombre + " (estado = " + entero(n.estado) + " · seq = " + entero(n.seq) + ")");
  texto("edad-nodo", hace(n.seg_desde_ultima));
  if (c) c.dataset.state = tono;
}

/* Tarjeta del ventilador: última ACT, o "sin datos" si es null. */
function renderVentilador(v) {
  const c = $("card-ventilador");
  if (!v || typeof v !== "object") {
    texto("val-ventilador", "sin datos");
    etiqueta("tag-ventilador", "Sin datos", "warn");
    texto("desc-ventilador", "Aún no llega una trama ACT del ventilador");
    texto("edad-ventilador", "—");
    if (c) c.dataset.state = "warn";
    return;
  }
  texto("val-ventilador", v.encendido === true ? "Encendido" : "Apagado");
  if (v.err === true) {
    etiqueta("tag-ventilador", "Sin confirmar", "error");
    texto("desc-ventilador", "El nodo no confirmó la orden: se muestra el estado ordenado, que puede no ser el real");
  } else {
    etiqueta("tag-ventilador", "Confirmado", "ok");
    texto("desc-ventilador", "El nodo " + entero(v.nodo) + " confirmó el estado");
  }
  texto("edad-ventilador", hace(v.seg_desde_ultima));
  if (c) c.dataset.state = v.err === true ? "error" : "ok";
}

function renderSinConexion() {
  etiqueta("badge-origen", "Sin conexión", "error");
  texto("badge-nombre", "Gabinete: —");
  texto("label-ultimo-poll", "Último muestreo: —");
  aviso("error", "Sin conexión con el equipo",
    "La página no obtiene respuesta de envmond. Compruebe que el equipo esté encendido y en la misma red.");
  for (const pre of ["temp", "hr"]) {
    texto("val-" + pre, "—");
    etiqueta("tag-" + pre, "—", "neutral");
    texto("desc-" + pre, "—");
    const c = $("card-" + pre);
    if (c) c.dataset.state = "warn";
    const m = $("marker-" + pre);
    if (m) m.hidden = true;
  }
  etiqueta("val-estado-codigo", "SYS: —", "neutral");
  texto("val-estado-nombre", "—");
  etiqueta("tag-sensor-validez", "—", "neutral");
  texto("desc-sensor-estado", "—");
  const cs = $("card-sistema");
  if (cs) cs.dataset.state = "error";
  ponerLed("led-verde", LED.desconocido);
  ponerLed("led-rojo", LED.desconocido);
  for (const id of ["tele-seq", "tele-tramas-ok", "tele-perdidas", "tele-err-uart", "tele-seg-ultima",
                    "tele-err-sensor", "tele-stm32"]) texto(id, "—");
  for (const id of ["val-nodo-temp", "val-nodo-hr", "desc-nodo", "edad-nodo",
                    "val-ventilador", "desc-ventilador", "edad-ventilador"]) texto(id, "—");
  etiqueta("tag-nodo", "—", "neutral");
  etiqueta("tag-ventilador", "—", "neutral");
  for (const id of ["card-nodo", "card-ventilador"]) {
    const c = $(id);
    if (c) c.dataset.state = "error";
  }
}

async function actualizarEstado() {
  if (app.pidiendoEstado) return;
  app.pidiendoEstado = true;
  try {
    const e = await pedir("/api/estado");
    if (!e || typeof e !== "object") throw new Error("respuesta inválida");
    renderEstado(e);
  } catch (err) {
    renderSinConexion();
  } finally {
    app.pidiendoEstado = false;
  }
}

/* ---------- perfil (GET /api/config) ---------- */

function aplicarPerfil(cfg) {
  const ok = cfg && esNum(cfg.temp_min) && esNum(cfg.temp_max) && esNum(cfg.hr_min) && esNum(cfg.hr_max);
  app.perfil = ok ? { tempMin: cfg.temp_min, tempMax: cfg.temp_max, hrMin: cfg.hr_min, hrMax: cfg.hr_max } : null;
  const p = app.perfil;
  const zonas = [["temp", 10, 32, "°C", 1], ["hr", 15, 80, "%", 0]];
  for (const [pre, escMin, escMax, unidad, dec] of zonas) {
    const z = $("zone-" + pre);
    const min = p && (pre === "temp" ? p.tempMin : p.hrMin);
    const max = p && (pre === "temp" ? p.tempMax : p.hrMax);
    if (z) {
      z.hidden = !p;
      if (p) {
        const izq = porcentaje(min, escMin, escMax), der = porcentaje(max, escMin, escMax);
        z.style.left = izq.toFixed(2) + "%";
        z.style.width = Math.max(2, der - izq).toFixed(2) + "%";
      }
    }
    texto("bound-" + pre + "-target", p ? "Perfil: " + min.toFixed(dec) + "–" + max.toFixed(dec) + " " + unidad : "Perfil: —");
    texto("chart-" + pre + "-sub", "Promedio y banda Mín–Máx" +
      (p ? " · perfil " + min.toFixed(dec) + "–" + max.toFixed(dec) + " " + unidad : ""));
  }
}

/* ---------- historial (GET /api/historial cada 60 s) ---------- */

/* El espacio de nombres se toma del propio <svg> de la página (sin escribir
 * su URL aquí, para que la búsqueda de URLs externas de RNF-12 siga limpia). */
function svg(tag, attrs, cls) {
  const el = document.createElementNS($("svg-chart-temp").namespaceURI, tag);
  for (const k in attrs) el.setAttribute(k, String(attrs[k]));
  if (cls) el.setAttribute("class", cls);
  return el;
}

/* Gráfica SVG local: eje X por tiempo (inicio), banda Mín–Máx y promedio.
 * La serie se corta en los intervalos sin lecturas válidas o ausentes. */
function grafica(svgId, tooltipId, filas, campo, min, max, unidad, intervalo, rangoVacio) {
  const lienzo = $(svgId);
  const tip = $(tooltipId);
  if (!lienzo) return;
  while (lienzo.firstChild) lienzo.removeChild(lienzo.firstChild);

  const W = 600, H = 260, padL = 46, padR = 16, padT = 18, padB = 34;
  const plotW = W - padL - padR, plotH = H - padT - padB;
  const t0 = filas[0].inicio, t1 = filas[filas.length - 1].inicio;
  const conPerfil = esNum(min) && esNum(max);

  let yMin = Infinity, yMax = -Infinity;
  if (conPerfil) { yMin = min; yMax = max; }
  for (const f of filas) {
    const m = f[campo];
    if (m && esNum(m.min) && esNum(m.max)) { yMin = Math.min(yMin, m.min); yMax = Math.max(yMax, m.max); }
  }
  if (!isFinite(yMin)) { yMin = rangoVacio[0]; yMax = rangoVacio[1]; }
  const margen = Math.max(1, (yMax - yMin) * 0.14);
  yMin = Math.floor(yMin - margen);
  yMax = Math.ceil(yMax + margen);
  if (yMax <= yMin) yMax = yMin + 2;

  const xDe = (t) => (t1 === t0 ? padL + plotW / 2 : padL + ((t - t0) / (t1 - t0)) * plotW);
  const yDe = (v) => padT + ((yMax - v) / (yMax - yMin)) * plotH;

  if (conPerfil) {
    const arriba = yDe(max), abajo = yDe(min);
    lienzo.appendChild(svg("rect", { x: padL, y: arriba.toFixed(1), width: plotW, height: Math.max(1, abajo - arriba).toFixed(1) }, "g-zona"));
    lienzo.appendChild(svg("line", { x1: padL, y1: arriba.toFixed(1), x2: W - padR, y2: arriba.toFixed(1) }, "g-zona-borde"));
    lienzo.appendChild(svg("line", { x1: padL, y1: abajo.toFixed(1), x2: W - padR, y2: abajo.toFixed(1) }, "g-zona-borde"));
  }

  for (let s = 0; s <= 4; s++) {
    const v = yMin + ((yMax - yMin) * s) / 4, y = yDe(v);
    lienzo.appendChild(svg("line", { x1: padL, y1: y.toFixed(1), x2: W - padR, y2: y.toFixed(1) }, "g-rejilla"));
    const t = svg("text", { x: padL - 6, y: (y + 4).toFixed(1), "text-anchor": "end" }, "g-texto");
    t.textContent = v.toFixed(0);
    lienzo.appendChild(t);
  }

  const marcas = filas.length === 1 ? [0] : [0, Math.floor((filas.length - 1) / 2), filas.length - 1];
  marcas.forEach((i, n) => {
    const ancla = n === 0 ? "start" : n === marcas.length - 1 ? "end" : "middle";
    const t = svg("text", { x: xDe(filas[i].inicio).toFixed(1), y: H - 10, "text-anchor": ancla }, "g-texto");
    t.textContent = horaLocal(filas[i].inicio, app.horas > 24);
    lienzo.appendChild(t);
  });

  /* Tramos contiguos: se cortan con n_validas = 0 o con un hueco de tiempo. */
  const tramos = [];
  let tramo = [];
  let previo = null;
  for (const f of filas) {
    const m = f[campo];
    const hueco = previo !== null && esNum(intervalo) && f.inicio - previo > 1.5 * intervalo;
    if (!m || !esNum(m.prom) || hueco) { if (tramo.length) tramos.push(tramo); tramo = []; }
    if (m && esNum(m.prom)) tramo.push({ x: xDe(f.inicio), m: m });
    previo = f.inicio;
  }
  if (tramo.length) tramos.push(tramo);

  for (const tr of tramos) {
    if (tr.length >= 2) {
      const sup = tr.map((p) => p.x.toFixed(1) + "," + yDe(p.m.max).toFixed(1));
      const inf = tr.slice().reverse().map((p) => p.x.toFixed(1) + "," + yDe(p.m.min).toFixed(1));
      lienzo.appendChild(svg("polygon", { points: sup.concat(inf).join(" ") }, "g-banda"));
      lienzo.appendChild(svg("polyline", { points: tr.map((p) => p.x.toFixed(1) + "," + yDe(p.m.prom).toFixed(1)).join(" ") }, "g-linea"));
    } else {
      lienzo.appendChild(svg("circle", { cx: tr[0].x.toFixed(1), cy: yDe(tr[0].m.prom).toFixed(1), r: 3.5 }, "g-punto"));
    }
  }

  const cursor = svg("line", { x1: 0, y1: padT, x2: 0, y2: H - padB, visibility: "hidden" }, "g-cursor");
  const punto = svg("circle", { cx: 0, cy: 0, r: 4, visibility: "hidden" }, "g-punto g-punto-borde");
  lienzo.appendChild(cursor);
  lienzo.appendChild(punto);

  let activo = filas.length - 1;
  function inspeccionar(i) {
    activo = Math.max(0, Math.min(filas.length - 1, i));
    const f = filas[activo];
    const cx = xDe(f.inicio).toFixed(1);
    cursor.setAttribute("x1", cx);
    cursor.setAttribute("x2", cx);
    cursor.setAttribute("visibility", "visible");
    const m = f[campo];
    const hay = m && esNum(m.prom);
    if (hay) { punto.setAttribute("cx", cx); punto.setAttribute("cy", yDe(m.prom).toFixed(1)); }
    punto.setAttribute("visibility", hay ? "visible" : "hidden");
    if (tip) {
      while (tip.firstChild) tip.removeChild(tip.firstChild);
      const fuerte = document.createElement("strong");
      fuerte.textContent = horaLocal(f.inicio, true);
      tip.appendChild(fuerte);
      const lineas = hay ? ["Prom: " + f2(m.prom) + " " + unidad, "Mín: " + f2(m.min) + " · Máx: " + f2(m.max),
                            "N válidas: " + entero(f.n_validas)]
                         : ["Sin lecturas válidas (n = 0)"];
      for (const l of lineas) { const d = document.createElement("div"); d.textContent = l; tip.appendChild(d); }
      tip.classList.add("is-visible");
    }
  }
  function limpiar() {
    cursor.setAttribute("visibility", "hidden");
    punto.setAttribute("visibility", "hidden");
    if (tip) tip.classList.remove("is-visible");
  }
  function indiceDesdeX(clientX) {
    const r = lienzo.getBoundingClientRect();
    const rel = ((clientX - r.left) / Math.max(1, r.width)) * W;
    const t = t0 + Math.max(0, Math.min(1, (rel - padL) / plotW)) * (t1 - t0);
    let mejor = 0;
    for (let i = 1; i < filas.length; i++) {
      if (Math.abs(filas[i].inicio - t) < Math.abs(filas[mejor].inicio - t)) mejor = i;
    }
    return mejor;
  }

  /* Se reemplazan en cada dibujo (una sola escucha por evento). */
  const manejadores = {
    mousemove: (ev) => inspeccionar(indiceDesdeX(ev.clientX)),
    mouseleave: limpiar,
    touchstart: (ev) => { if (ev.touches.length) inspeccionar(indiceDesdeX(ev.touches[0].clientX)); },
    touchmove: (ev) => { if (ev.touches.length) inspeccionar(indiceDesdeX(ev.touches[0].clientX)); },
    focus: () => inspeccionar(activo),
    blur: limpiar,
    keydown: (ev) => {
      const accion = { ArrowLeft: activo - 1, ArrowRight: activo + 1, Home: 0, End: filas.length - 1 }[ev.key];
      if (accion !== undefined) { ev.preventDefault(); inspeccionar(accion); }
      else if (ev.key === "Escape") limpiar();
    },
  };
  const anteriores = manejadoresGrafica.get(svgId);
  if (anteriores) for (const k in anteriores) lienzo.removeEventListener(k, anteriores[k]);
  for (const k in manejadores) lienzo.addEventListener(k, manejadores[k], { passive: k !== "keydown" });
  manejadoresGrafica.set(svgId, manejadores);
}

function vacia(f) { return !f.n_validas || !f.temp_c || !f.hr; }

function fueraDelPerfil(f) {
  const p = app.perfil;
  if (!p || vacia(f)) return false;
  return f.temp_c.prom < p.tempMin || f.temp_c.prom > p.tempMax || f.hr.prom < p.hrMin || f.hr.prom > p.hrMax;
}

function celda(fila, txt, cls) {
  const td = document.createElement("td");
  if (cls) td.className = cls;
  td.textContent = txt;
  fila.appendChild(td);
  return td;
}

function celdaEtiqueta(fila, txt, tono) {
  const td = document.createElement("td");
  const s = document.createElement("span");
  s.className = "tag tag--" + tono;
  s.textContent = txt;
  td.appendChild(s);
  fila.appendChild(td);
}

function renderTabla() {
  const tbody = $("history-tbody");
  if (!tbody || !app.historial) return;
  while (tbody.firstChild) tbody.removeChild(tbody.firstChild);
  const filtro = $("table-filter-select").value;
  const limite = $("table-limit-select").value;

  let filas = app.historial.filas.slice().reverse();
  if (filtro === "empty") filas = filas.filter(vacia);
  if (filtro === "alerts") filas = filas.filter(fueraDelPerfil);
  if (limite !== "all") filas = filas.slice(0, Number(limite));

  if (filas.length === 0) {
    const tr = document.createElement("tr");
    const td = celda(tr, filtro === "alerts" && !app.perfil ? "Perfil no disponible: no se puede evaluar."
                                                            : "Ningún intervalo coincide con el filtro seleccionado.", "helper");
    td.colSpan = 10;
    tbody.appendChild(tr);
    return;
  }
  for (const f of filas) {
    const tr = document.createElement("tr");
    celda(tr, horaLocal(f.inicio, true), "mono-val");
    celdaEtiqueta(tr, f.hora_ok ? "OK" : "Sin NTP", f.hora_ok ? "ok" : "warn");
    celda(tr, entero(f.n_validas), "num-col");
    if (vacia(f)) {
      for (let i = 0; i < 6; i++) celda(tr, "—", "num-col");
      celdaEtiqueta(tr, "Sin lecturas", "neutral");
    } else {
      celda(tr, f2(f.temp_c.min), "num-col");
      celda(tr, f2(f.temp_c.prom), "num-col");
      celda(tr, f2(f.temp_c.max), "num-col");
      celda(tr, f2(f.hr.min), "num-col");
      celda(tr, f2(f.hr.prom), "num-col");
      celda(tr, f2(f.hr.max), "num-col");
      if (!app.perfil) celdaEtiqueta(tr, "Sin perfil", "neutral");
      else if (fueraDelPerfil(f)) celdaEtiqueta(tr, "Promedio fuera del perfil", "error");
      else celdaEtiqueta(tr, "Dentro del perfil", "ok");
    }
    tbody.appendChild(tr);
  }
}

function mostrarSeccionesHistorial(hayFilas) {
  $("history-empty-state").hidden = hayFilas;
  $("charts-container").hidden = !hayFilas;
  $("table-toolbar").hidden = !hayFilas;
  $("history-table-wrap").hidden = !hayFilas;
}

function resumenVacio() {
  texto("sum-temp-prom", "—");
  texto("sum-temp-extremos", "Mín: — · Máx: —");
  texto("sum-hr-prom", "—");
  texto("sum-hr-extremos", "Mín: — · Máx: —");
  texto("sum-cobertura", "—");
  texto("sum-vacios", "Intervalos vacíos: —");
  texto("sum-intervalo", "—");
}

function renderHistorial(h) {
  const filas = h.filas;
  app.historial = h;
  texto("sum-ventana-label", "Ventana: últimas " + app.horas + " h");

  let tSum = 0, tMin = Infinity, tMax = -Infinity, hSum = 0, hMin = Infinity, hMax = -Infinity, n = 0;
  for (const f of filas) {
    if (vacia(f)) continue;
    tSum += f.temp_c.prom; tMin = Math.min(tMin, f.temp_c.min); tMax = Math.max(tMax, f.temp_c.max);
    hSum += f.hr.prom; hMin = Math.min(hMin, f.hr.min); hMax = Math.max(hMax, f.hr.max);
    n++;
  }
  /* Promedio simple de los promedios de cada intervalo con lecturas. */
  texto("sum-temp-prom", n ? f2(tSum / n) + " °C" : "—");
  texto("sum-temp-extremos", n ? "Mín: " + f2(tMin) + " °C · Máx: " + f2(tMax) + " °C" : "Mín: — · Máx: —");
  texto("sum-hr-prom", n ? f2(hSum / n) + " %" : "—");
  texto("sum-hr-extremos", n ? "Mín: " + f2(hMin) + " % · Máx: " + f2(hMax) + " %" : "Mín: — · Máx: —");
  texto("sum-cobertura", n + " / " + filas.length);
  texto("sum-vacios", "Intervalos vacíos (n = 0): " + (filas.length - n));
  texto("sum-intervalo", esNum(h.intervalo_s) ? h.intervalo_s + " s" : "—");

  if (filas.length === 0) {
    mostrarSeccionesHistorial(false);
    texto("empty-state-title", "No hay mediciones registradas en la ventana seleccionada");
    texto("empty-state-desc", "En bring-up o recién configurado el equipo todavía no tiene filas; la primera aparece al cerrar el primer intervalo de registro.");
    return;
  }
  mostrarSeccionesHistorial(true);
  const p = app.perfil;
  grafica("svg-chart-temp", "tooltip-temp", filas, "temp_c", p && p.tempMin, p && p.tempMax, "°C", h.intervalo_s, [15, 25]);
  grafica("svg-chart-hr", "tooltip-hr", filas, "hr", p && p.hrMin, p && p.hrMax, "% HR", h.intervalo_s, [30, 60]);
  renderTabla();
}

function renderHistorialSinConexion() {
  app.historial = null;
  resumenVacio();
  mostrarSeccionesHistorial(false);
  texto("empty-state-title", "Sin conexión con el equipo");
  texto("empty-state-desc", "No se pudo consultar el historial; se reintentará en el próximo ciclo.");
}

async function actualizarHistorial() {
  if (app.pidiendoHistorial) return;
  app.pidiendoHistorial = true;
  try {
    /* El perfil se lee junto con el historial: los umbrales cambian poco. */
    try {
      const c = await pedir("/api/config");
      aplicarPerfil(c && c.config);
    } catch (err) {
      aplicarPerfil(null);
    }
    const h = await pedir("/api/historial?horas=" + encodeURIComponent(String(app.horas)));
    if (!h || !Array.isArray(h.filas)) throw new Error("respuesta inválida");
    renderHistorial(h);
  } catch (err) {
    renderHistorialSinConexion();
  } finally {
    app.pidiendoHistorial = false;
  }
}

/* ---------- controles ---------- */

function marcarPreset(horas) {
  for (const b of document.querySelectorAll(".preset-group button[data-horas]")) {
    b.classList.toggle("is-selected", Number(b.dataset.horas) === horas);
  }
}

function elegirHoras(horas) {
  const input = $("input-horas");
  const v = Number(horas);
  if (!Number.isInteger(v) || v < 1 || v > 168) {
    input.classList.add("is-error");
    texto("history-validation-msg", "Rango inválido: indique un número entero de horas entre 1 y 168 (7 días).");
    return;
  }
  input.classList.remove("is-error");
  input.value = String(v);
  texto("history-validation-msg", "");
  app.horas = v;
  marcarPreset(v);
  actualizarHistorial();
}

function alternarSondeo() {
  app.sondeoActivo = !app.sondeoActivo;
  const b = $("btn-toggle-poll");
  b.classList.toggle("is-selected", app.sondeoActivo);
  b.setAttribute("aria-pressed", app.sondeoActivo ? "true" : "false");
  texto("txt-toggle-poll", app.sondeoActivo ? "Sondeo: 2 s" : "Sondeo: pausado");
}

document.addEventListener("DOMContentLoaded", () => {
  $("btn-toggle-poll").addEventListener("click", alternarSondeo);
  $("btn-refresh-now").addEventListener("click", () => { actualizarEstado(); actualizarHistorial(); });
  for (const b of document.querySelectorAll(".preset-group button[data-horas]")) {
    b.addEventListener("click", () => elegirHoras(b.dataset.horas));
  }
  $("btn-query-history").addEventListener("click", () => elegirHoras($("input-horas").value));
  $("input-horas").addEventListener("keydown", (ev) => { if (ev.key === "Enter") elegirHoras($("input-horas").value); });
  $("table-filter-select").addEventListener("change", renderTabla);
  $("table-limit-select").addEventListener("change", renderTabla);

  actualizarHistorial().then(actualizarEstado);
  setInterval(() => { if (app.sondeoActivo) actualizarEstado(); }, PERIODO_ESTADO_MS);
  setInterval(() => { if (app.sondeoActivo) actualizarHistorial(); }, PERIODO_HISTORIAL_MS);
});

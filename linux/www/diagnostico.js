/* Diagnóstico de envmond (RF-60 a RF-64). GET /api/diagnostico cada 2 s;
 * GET /api/estado solo mientras el panel de tramas JSON está abierto.
 * API: docs/interfaces.md §2bis. Si la API falla: "Sin conexión con el
 * equipo" y valores en "—"; nunca datos inventados. Variables en camelCase
 * (la integración comprueba que cada identificador con guion bajo sea un
 * campo del contrato). */
"use strict";

const PERIODO_MS = 2000;
const PLAZO_PETICION_MS = 5000;
const SEG_SIN_DATOS_STM32 = 7;

/* protocolo-uart.md §3 (STA): causa del último reset, leída de RCC_CSR. */
const CAUSAS_RESET = { 0: "Encendido / BOR", 1: "Pin NRST", 2: "Watchdog IWDG", 3: "Software", 4: "Otra" };

const app = { pidiendo: false, panelAbierto: false };

function $(id) { return document.getElementById(id); }
function texto(id, t) { const el = $(id); if (el) el.textContent = t; }
function esNum(v) { return typeof v === "number" && isFinite(v); }
function entero(v) { return esNum(v) ? v.toLocaleString("es-CO") : "—"; }
function pct(v) { return esNum(v) ? v.toFixed(1) + " %" : "—"; }

function tamano(kb) {
  if (!esNum(kb)) return "—";
  if (kb >= 1048576) return (kb / 1048576).toFixed(2) + " GiB";
  if (kb >= 1024) return (kb / 1024).toFixed(1) + " MiB";
  return kb + " KiB";
}

function duracion(seg) {
  if (!esNum(seg)) return "—";
  const d = Math.floor(seg / 86400), h = Math.floor((seg % 86400) / 3600), m = Math.floor((seg % 3600) / 60);
  if (d > 0) return d + " d " + h + " h";
  if (h > 0) return h + " h " + m + " m";
  return m + " m " + (seg % 60) + " s";
}

function etiqueta(id, txt, tono) {
  const el = $(id);
  if (!el) return;
  el.textContent = txt;
  el.className = "tag tag--" + tono;
}

function aviso(tono, titulo, desc) {
  $("system-notice").dataset.tone = tono;
  texto("notice-title", titulo);
  texto("notice-desc", desc);
}

function barra(id, fraccion) {
  const el = $(id);
  if (el) el.style.width = (esNum(fraccion) ? Math.max(0, Math.min(1, fraccion)) * 100 : 0) + "%";  /* CSSOM */
}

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

function vaciar(tbody) { while (tbody.firstChild) tbody.removeChild(tbody.firstChild); }

function filaTabla(tbody, celdas) {
  const tr = document.createElement("tr");
  for (const [txt, cls] of celdas) {
    const td = document.createElement("td");
    if (cls) td.className = cls;
    td.textContent = txt;
    tr.appendChild(td);
  }
  tbody.appendChild(tr);
}

function filaVacia(tbody, txt) {
  const tr = document.createElement("tr");
  const td = document.createElement("td");
  td.colSpan = 3;
  td.className = "helper";
  td.textContent = txt;
  tr.appendChild(td);
  tbody.appendChild(tr);
}

/* ---------- render ---------- */

function renderSistema(s) {
  s = s || {};
  texto("sis-cpu", pct(s.cpu_pct));
  barra("barra-cpu", esNum(s.cpu_pct) ? s.cpu_pct / 100 : null);
  const memOk = esNum(s.mem_total_kb) && esNum(s.mem_disponible_kb) && s.mem_total_kb > 0;
  const usoMem = memOk ? 1 - s.mem_disponible_kb / s.mem_total_kb : null;
  texto("sis-mem", memOk ? pct(usoMem * 100) : "—");
  barra("barra-mem", usoMem);
  texto("sis-mem-det", "Disponible: " + tamano(s.mem_disponible_kb) + " de " + tamano(s.mem_total_kb));
  const discoOk = esNum(s.disco_total_kb) && esNum(s.disco_libre_kb) && s.disco_total_kb > 0;
  const usoDisco = discoOk ? 1 - s.disco_libre_kb / s.disco_total_kb : null;
  texto("sis-disco", discoOk ? pct(usoDisco * 100) : "—");
  barra("barra-disco", usoDisco);
  texto("sis-disco-det", "Libre: " + tamano(s.disco_libre_kb) + " de " + tamano(s.disco_total_kb));
}

function renderRed(red) {
  const ti = $("tabla-interfaces"), tp = $("tabla-puertos");
  vaciar(ti);
  vaciar(tp);
  if (!red) { filaVacia(ti, "—"); filaVacia(tp, "—"); return; }
  const ifs = Array.isArray(red.interfaces) ? red.interfaces : [];
  const pts = Array.isArray(red.puertos) ? red.puertos : [];
  if (!ifs.length) filaVacia(ti, "Sin interfaces informadas.");
  for (const i of ifs) filaTabla(ti, [[String(i.nombre), "mono-val"], [entero(i.rx_bytes), "num-col"], [entero(i.tx_bytes), "num-col"]]);
  if (!pts.length) filaVacia(tp, "Sin puertos en escucha informados.");
  for (const p of pts) filaTabla(tp, [[String(p.proto).toUpperCase(), "mono-val"], [esNum(p.puerto) ? String(p.puerto) : "—", "num-col"], [String(p.proceso), ""]]);
}

function renderUart(u) {
  u = u || {};
  texto("u-bytes-rx", entero(u.bytes_rx));
  texto("u-bytes-tx", entero(u.bytes_tx));
  texto("u-tramas-rx", entero(u.tramas_rx_ok));
  texto("u-tramas-tx", entero(u.tramas_tx));
  texto("u-err-checksum", entero(u.err_checksum));
  texto("u-err-trama", entero(u.err_trama));
  texto("u-desconocidas", entero(u.desconocidas));
  texto("u-perdidas", entero(u.perdidas));
  texto("u-seg", esNum(u.seg_desde_ultima) ? u.seg_desde_ultima + " s" : "—");
}

function renderStm32(s, conectado) {
  if (!conectado) etiqueta("tag-stm32", "—", "neutral");
  else if (s === null) etiqueta("tag-stm32", "Sin STA todavía", "warn");
  else etiqueta("tag-stm32", "STA recibido", "ok");
  s = s || {};
  texto("s-uptime", duracion(s.uptime_s));
  texto("s-err-sensor", entero(s.err_i2c));   /* campo legado: fallas del DHT11 (estados 1 y 2) */
  texto("s-causa", esNum(s.causa_reset) ? s.causa_reset + " · " + (CAUSAS_RESET[s.causa_reset] || "?") : "—");
  texto("s-fw", typeof s.fw === "string" ? "v" + s.fw : "—");
  texto("s-lazo", esNum(s.lazo_max_us) ? entero(s.lazo_max_us) + " µs" : "—");
  texto("s-pila", esNum(s.pila_libre_b) ? entero(s.pila_libre_b) + " B" : "—");
}

function renderEnvmond(e) {
  e = e || {};
  texto("e-rss", tamano(e.rss_kb));
  texto("e-cpu", pct(e.cpu_pct));
  texto("e-fds", entero(e.fds));
}

function render(d) {
  etiqueta("badge-origen", "En vivo · /api/diagnostico", "ok");
  texto("label-ts", "Datos de: " + (esNum(d.ts) ? new Date(d.ts * 1000).toLocaleString("es-CO") : "—"));
  const u = d.uart || {};
  if (!esNum(u.seg_desde_ultima) || u.seg_desde_ultima > SEG_SIN_DATOS_STM32) {
    aviso("error", "Sin datos del STM32",
      esNum(u.seg_desde_ultima) ? "La última trama del STM32 llegó hace " + u.seg_desde_ultima + " s."
                                : "envmond no ha recibido ninguna trama del STM32 desde que arrancó.");
  } else {
    aviso("ok", "envmond responde y recibe tramas del STM32", "Los valores se actualizan cada 2 s.");
  }
  renderSistema(d.sistema);
  renderRed(d.red);
  renderUart(d.uart);
  renderStm32(d.stm32 === undefined ? null : d.stm32, true);
  renderEnvmond(d.envmond);
  if (app.panelAbierto) texto("raw-diagnostico-json", JSON.stringify(d, null, 2));
}

function renderSinConexion() {
  etiqueta("badge-origen", "Sin conexión", "error");
  texto("label-ts", "Datos de: —");
  aviso("error", "Sin conexión con el equipo",
    "La página no obtiene respuesta de envmond. Compruebe que el equipo esté encendido y en la misma red.");
  renderSistema(null);
  renderRed(null);
  renderUart(null);
  renderStm32(null, false);
  renderEnvmond(null);
  texto("raw-diagnostico-json", "—");
  texto("raw-estado-json", "—");
}

async function actualizar() {
  if (app.pidiendo) return;
  app.pidiendo = true;
  try {
    const d = await pedir("/api/diagnostico");
    if (!d || typeof d !== "object") throw new Error("respuesta inválida");
    render(d);
    if (app.panelAbierto) {
      try {
        texto("raw-estado-json", JSON.stringify(await pedir("/api/estado"), null, 2));
      } catch (err) {
        texto("raw-estado-json", "—");
      }
    }
  } catch (err) {
    renderSinConexion();
  } finally {
    app.pidiendo = false;
  }
}

function alternarPanel() {
  const panel = $("raw-json-panel"), b = $("btn-toggle-json");
  app.panelAbierto = panel.hidden;
  panel.hidden = !app.panelAbierto;
  b.setAttribute("aria-expanded", app.panelAbierto ? "true" : "false");
  b.textContent = app.panelAbierto ? "Ocultar tramas JSON" : "Ver tramas JSON activas";
  if (app.panelAbierto) actualizar();
}

document.addEventListener("DOMContentLoaded", () => {
  $("btn-toggle-json").addEventListener("click", alternarPanel);
  actualizar();
  setInterval(actualizar, PERIODO_MS);
});

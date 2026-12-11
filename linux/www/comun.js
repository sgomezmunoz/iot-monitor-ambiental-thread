/* Funciones comunes de las paginas de envmond (bring-up y ajustes).
 * Sin bibliotecas ni recursos externos (RNF-12). API: docs/interfaces.md §2bis. */
"use strict";

const MOTIVOS = {
  vacio: "Este campo es obligatorio.",
  formato: "El formato no es válido.",
  rango: "El valor está fuera del rango permitido.",
  orden: "El máximo debe ser mayor que el mínimo.",
  estrecho: "El rango es demasiado estrecho para la histéresis de la alarma (mínimo 1,0 °C o 4 puntos de HR).",
  longitud: "La longitud no es válida.",
  caracter: "Contiene caracteres no permitidos.",
};

async function pedirJSON(url) {
  const r = await fetch(url, { cache: "no-store" });
  return { estado: r.status, datos: await r.json().catch(() => null) };
}

/* Envía el formulario como application/x-www-form-urlencoded. La contraseña
 * solo viaja en el cuerpo del POST, nunca en la URL. */
async function enviarFormulario(url, campos) {
  const cuerpo = new URLSearchParams(campos);
  cuerpo.set("hora_navegador", String(Math.floor(Date.now() / 1000)));
  const r = await fetch(url, {
    method: "POST",
    headers: { "Content-Type": "application/x-www-form-urlencoded" },
    body: cuerpo.toString(),
    cache: "no-store",
  });
  return { estado: r.status, datos: await r.json().catch(() => null) };
}

function limpiarErrores(form) {
  for (const p of form.querySelectorAll(".error")) p.textContent = "";
  for (const i of form.querySelectorAll("input")) i.removeAttribute("aria-invalid");
}

/* RF-42: cada error se muestra junto al campo que lo causó. */
function mostrarErrores(form, errores) {
  let primero = null;
  for (const [campo, motivo] of Object.entries(errores || {})) {
    const input = form.elements[campo];
    const caja = document.getElementById("error-" + campo);
    if (caja) caja.textContent = MOTIVOS[motivo] || motivo;
    if (input) {
      input.setAttribute("aria-invalid", "true");
      if (!primero) primero = input;
    }
  }
  if (primero) primero.focus();
}

function mensaje(texto, ok) {
  const m = document.getElementById("mensaje");
  m.textContent = texto;
  m.className = ok ? "ok" : "mal";
}

function rellenar(form, valores) {
  for (const [k, v] of Object.entries(valores || {})) {
    if (form.elements[k] && v !== null && v !== undefined) form.elements[k].value = v;
  }
}

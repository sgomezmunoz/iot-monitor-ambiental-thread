/* Página de ajustes (RF-32): nombre y umbrales, con contraseña en cada POST. */
"use strict";

const CAMPOS = ["nombre", "temp_min", "temp_max", "hr_min", "hr_max"];

document.addEventListener("DOMContentLoaded", async () => {
  const form = document.getElementById("formulario");
  const r = await pedirJSON("/api/config").catch(() => null);
  if (r && r.datos) {
    if (r.datos.modo !== "normal") { location.replace("/bringup.html"); return; }
    rellenar(form, r.datos.config);
  }

  form.addEventListener("submit", async (ev) => {
    ev.preventDefault();
    limpiarErrores(form);
    mensaje("", true);
    const campos = {};
    for (const c of CAMPOS) campos[c] = form.elements[c].value.trim();
    campos.password = form.elements.password.value;
    const boton = document.getElementById("guardar");
    boton.disabled = true;
    try {
      const res = await enviarFormulario("/api/ajustes", campos);
      form.elements.password.value = "";  /* nunca queda en la página */
      if (res.estado === 200) { mensaje("Ajustes guardados.", true); return; }
      if (res.estado === 401) {
        document.getElementById("error-password").textContent = "Contraseña incorrecta.";
        form.elements.password.setAttribute("aria-invalid", "true");
        form.elements.password.focus();
      } else if (res.estado === 429 && res.datos) {
        mensaje("Demasiados intentos. Espere " + res.datos.reintentar_en_s + " s.", false);
      } else if (res.estado === 422 && res.datos) {
        mostrarErrores(form, res.datos.errores);
      } else {
        mensaje("No se pudo guardar (" + res.estado + ").", false);
      }
    } catch (e) {
      mensaje("No hay conexión con el equipo.", false);
    } finally {
      boton.disabled = false;
    }
  });
});

/* Formulario de bring-up (RF-41, RF-42, RF-44). POST /api/bringup. */
"use strict";

const CAMPOS = ["nombre", "password", "ntp", "intervalo_registro_s", "temp_min", "temp_max",
                "hr_min", "hr_max", "retencion_dias"];

document.addEventListener("DOMContentLoaded", async () => {
  const form = document.getElementById("formulario");
  const r = await pedirJSON("/api/config").catch(() => null);
  if (r && r.datos) {
    if (r.datos.modo === "normal") { location.replace("/"); return; }
    rellenar(form, r.datos.sugerida);
  }

  form.addEventListener("submit", async (ev) => {
    ev.preventDefault();
    limpiarErrores(form);
    mensaje("", true);
    if (form.elements.password.value !== document.getElementById("password2").value) {
      mostrarErrores(form, {});
      document.getElementById("error-password2").textContent = "Las contraseñas no coinciden.";
      document.getElementById("password2").setAttribute("aria-invalid", "true");
      return;
    }
    const campos = {};
    for (const c of CAMPOS) campos[c] = form.elements[c].value.trim();
    campos.password = form.elements.password.value;  /* sin recortar */
    const boton = document.getElementById("guardar");
    boton.disabled = true;
    try {
      const res = await enviarFormulario("/api/bringup", campos);
      if (res.estado === 200) {
        form.elements.password.value = "";
        document.getElementById("password2").value = "";
        mensaje("Configuración guardada. El equipo pasa a funcionamiento normal.", true);
        setTimeout(() => location.replace("/"), 2000);
        return;
      }
      if (res.estado === 422 && res.datos) mostrarErrores(form, res.datos.errores);
      else if (res.estado === 409) { mensaje("El equipo ya está configurado.", false); setTimeout(() => location.replace("/"), 1500); }
      else mensaje("No se pudo guardar (" + res.estado + "). Intente de nuevo.", false);
    } catch (e) {
      mensaje("No hay conexión con el equipo.", false);
    } finally {
      boton.disabled = false;
    }
  });
});

# Registro de asistencia IA #17: manual de usuario

Fecha: 2026-11-29. Responsable: Mateo. Herramienta: Claude Code (Anthropic, modelo Claude Opus 5.5), en la rama `docs/manual-usuario`, creada desde `origin/main` (`241a600`).

Este archivo resume la sesión y no es una exportación completa de la conversación.

## Contexto

El manual de usuario pasó de Juan Fernando a Mateo por acuerdo del equipo. La versión 0.3 describía la Milk-V Duo S con Ethernet. El equipo actual usa la Raspberry Pi Zero 2 W, que no tiene Ethernet, y el acceso para el primer uso (RF-46) todavía no está decidido.

## Decisiones de Mateo

- Público: un usuario no experto (RF-45) que vigila un gabinete con libros y documentos. Sin jerga en el cuerpo; lo técnico va a un anexo corto.
- Contenido: qué es y para qué sirve; qué trae y cómo se conecta; primer uso; luces; cómo leer el inicio, el historial y el diagnóstico (vistas del PR #12); ajustes; alarma y «sin datos»; vuelta a fábrica; límites honestos; problemas frecuentes.
- Pasos de red del primer uso y del uso diario marcados **«por confirmar»** hasta decidir RF-46 con Andrew. También queda por confirmar si se usa una fuente de alimentación o dos (RNF-05).
- PB-05 pasa a implementación de Mateo; la verificación sigue a cargo de una persona externa.

## Trabajo de la herramienta

Redacción del manual v0.4. Cada dato se contrastó con su fuente en el repositorio:

| Tema del manual | Fuente |
|---|---|
| Luces, significado y prioridad | `protocolo-uart.md` §5 |
| Campos del formulario: nombre de 1 a 40 caracteres con `- _ . ( )`, contraseña de 8 a 64, intervalo de 60 a 3600 s, retención de 1 a 30 días, margen mínimo de 1 °C y 4 puntos | `linux/src/config.c`, `linux/www/bringup.html`, `comun.js` |
| Hora del navegador sin NTP | `interfaces.md` §2bis y guía §7.4 |
| Medición cada 3 s, resumen por minuto, alarma tras 5 lecturas con histéresis, «sin datos» a los 5 s, normal en ≤ 5 s, reset en ≤ 30 s, arranque en ≤ 90 s | RF-01, RF-21, RF-22, RF-24, RF-25, RF-44, RF-55, RNF-10 |
| Mensajes de la web («Lectura actual fuera del perfil», «Sin datos del STM32», «Sin conexión con el equipo») | `linux/www/index.js` y `diagnostico.js` del PR #12 |
| Ajustes: solo nombre y límites, bloqueo tras 5 contraseñas incorrectas | RF-32 e `interfaces.md` §2bis |
| Reset solo con el botón, corte durante el borrado | RF-50 a RF-55 |
| DHT11 ±2 °C / ±5 puntos de HR, perfil sugerido, alcance de una sola sonda | `criterios-conservacion.md` |

Ajustes de redacción hechos durante la revisión:

- El corte de energía durante el reset se explicó según RF-53: si ocurre antes de guardar el marcador, no se borra nada.
- La lista de navegadores se cambió por «navegador web actualizado», porque solo se probó Chrome.

## Pendiente

- PB-05: bring-up hecho por una persona externa con el manual impreso, y corrección de los puntos confusos.
- Completar los pasos «por confirmar» cuando se decidan RF-46 (acceso a la red) y RNF-05 (alimentación).
- El manual describe las vistas del PR #12; si ese PR cambia, hay que revisar la sección 5.

# Registro de asistencia IA #29: pulido final

Fecha: 2026-12-08. Responsable: Mateo. Herramienta: Claude Code (Anthropic, modelo Claude Opus 5.5), en la rama `docs/pulido-final`, creada desde `origin/main` (`d5cab52`).

Este archivo resume la sesión y no es una exportación completa de la conversación.

## Decisiones de Mateo

- Quitar las menciones a la Milk-V Duo S de los documentos técnicos; queda una sola, la fila D9 de `docs/arquitectura.md`.
- Fuera de la búsqueda: `linux/third_party/`, `.git`, `docs/ia-chats/`, `docs/uso-ia.md` y las filas fechadas de `docs/roles.md` y `tests/registro.md`.
- Borrar la sección «Histórico: Milk-V Duo S» de `linux/README.md` y de `docs/bringup-v0.md`, la nota «Historia» de `docs/descripcion-sistema.md` y el archivo `linux/milkv_readonly_probe.sh` (no estaba en el `Makefile`).
- En los riesgos de `descripcion-sistema.md` y en la D1 de `arquitectura.md`, nombrar la placa como «la SBC del reto anterior».
- Comentario de `env_protocol.h`: conversiones heredadas del sensor anterior, sin uso en el firmware DHT11; sin cambios de código.
- Conservar «sin Ethernet» (cierto en la Zero W) y `err_i2c` (nombre legado del protocolo).
- Agregar cuatro videos a `tests/evidencias/multimedia.md` (PI-02, PI-08, PF-02, PI-09); quedan pendientes los patrones de LED (PI-13) y la carcasa (PS-07).
- PB-05 y PB-06 vuelven a «Pendiente» en la matriz, como ya decía la sección 8; no tienen fila en `tests/registro.md`.
- En `tests/registro.md`, los enlaces de PB-01 a PB-04 a `pb01.txt`…`pb04.txt`, que no existen, apuntan a `tests/evidencias/multimedia.md`.

## Trabajo de la herramienta

- Búsqueda de «Milk», «milkv», «Duo S», «Duo», «SG2000», «RISC-V», «riscv», «Zero 2», «SHT31», «J3», «J4» y «pinmux», ediciones y búsqueda repetida.
- Donde la frase ya empieza con «En el reto anterior», se escribió «de la SBC» / «en la SBC» para no repetir «del reto anterior».
- En `docs/guia-envmond.md` (RF-46) también se cambió «Las opciones de `requerimientos.md` §6 eran de la Duo S» por «se pensaron para la placa anterior».

## Verificación

- `make -C linux clean all check` y `make -C tests check` aprobados en el PC de Mateo.
- Búsqueda repetida: en los documentos técnicos solo queda la D9 («pinmux PL011» de `firmware/README.md` pasó a «UART PL011»). También aparecen coincidencias binarias en dos JPG de `tests/evidencias/fotos/`, que no son texto.

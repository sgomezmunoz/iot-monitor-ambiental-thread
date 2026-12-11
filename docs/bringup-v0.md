# Bring-up v0.3 · STM32 + Raspberry Pi Zero W

**Objetivo:** dejar el subsistema de adquisición y el enlace bidireccional listos para ensayar en clase con cualquiera de las dos Nucleo. Los ensayos sobre host no demuestran que las placas, sus pines, el sensor ni las temporizaciones físicas funcionen. No integrar en `main` hasta revisión y evidencia.

## 1. Identificar las placas antes de energizar

- STM32: comprobar referencia **NUCLEO-L432KC** o **NUCLEO-L412KB** impresa en la tarjeta y elegir exclusivamente su target. Estas instrucciones suponen Nucleo-32 con ST-LINK, no el MCU desnudo.
- Raspberry Pi Zero W Rev 1.1: ARMv6 de 32 bits hard-float, un núcleo a 1 GHz, 512 MB, Raspberry Pi OS de 32 bits, Wi-Fi de 2,4 GHz, sin Ethernet y sin RTC. En el banco de Andrew: Raspberry Pi OS 13 de 32 bits, kernel `6.18.50+rpt-rpi-v6` y GCC 14.2.0 ([evidencia](../tests/evidencias/zero-w-armv6.md)). Comprobar con `uname -m` (`armv6l`) y `cat /etc/os-release`.
- DHT11 a 3,3 V solo si la revisión lo admite, DATA PB5/D11 con pull-up a 3,3 V y GND común. Confirmar el pinout y la tensión del módulo; no conectar DATA a 5 V directamente.
- Cablear con fuentes desconectadas, alimentación independiente y GND común, sin unir 3V3 ni 5V entre placas. UART TTL de 3,3 V, **no** RS-232. Cableado: pin físico 8 (GPIO14/TXD0) → PA10/D0, pin físico 10 (GPIO15/RXD0) ← PA9/D1 y pin físico 6 (GND) → GND, según [hardware/README.md](../hardware/README.md).

## 2. Compilar y verificar offline

En el PC con GCC, Make, Python 3 y PlatformIO:

```sh
make -C tests check
make -C linux check
python -m pip install platformio==6.1.18
pio run -d firmware -e nucleo_l432kc
pio run -d firmware -e nucleo_l412kb
```

Los targets, pin DATA del DHT11, pinout y variantes especiales se detallan en [firmware/README.md](../firmware/README.md). Para pruebas físicas, cargar **solo** el binario de la placa identificada; primero modo sintético para aislar la UART del sensor. No instalar una variante de prueba como firmware final: utilizar el target normal al finalizar.

## 3. Verificar primero la Raspberry Pi Zero W (PI-01)

Por SSH sobre Wi-Fi, copiar solamente el repositorio de este monitor a un directorio nuevo y ejecutar:

```sh
make -C linux clean all CC=gcc
file linux/uart_probe        # ELF32 ARM EABI5, ARMv6, hard-float
```

Configurar el PL011 en GPIO14/15 como en [linux/README.md §2 y §6](../linux/README.md): respaldar `config.txt` y `cmdline.txt` y asegurar el acceso por red; `enable_uart=1`, `uart_2ndstage=0` y `dtoverlay=disable-bt` en `/boot/firmware/config.txt`; retirar la consola serie de `cmdline.txt` y conservar `console=tty1`. Tras reiniciar, comprobar `/dev/serial0 → /dev/ttyAMA0` con `root:dialout` `0660`, revisar que nadie use el puerto y hacer el loopback físico entre los pines 8 y 10 **sin STM32 conectada** (linux/README.md §3).

## 4. Ensayos por etapas

| Paso | Qué hace Andrew | Qué observar / guardar |
|---|---|---|
| PI-02 parcial | Programar target normal y alimentar STM32 con sensor; conectar UART al adaptador TTL 3,3 V separado de la consola de depuración | Cada 3 s `ENV,...,0` con lecturas plausibles; comparar contra termohigrómetro. `STA` al arranque y cada 10 s. |
| PI-03 | Programar target sintético y conectar la UART PL011 ya verificada de la Raspberry Pi Zero W | 600 muestras ENV consecutivas a 1 Hz sin errores ni saltos, medir baudrate ±2 % con analizador. No almacenar mediciones ficticias en el servicio real. |
| PI-04 / PI-13 | Ejecutar el probe con SYS 0, 1, 2, 3 en sesiones distintas y observar LED | Patrones del §5 del protocolo, medir 1 Hz y 5 Hz ±10 %. |
| PI-05 parcial | Volver al firmware físico; desconectar/reconectar sensor de modo controlado | En ≤4 s estado 1 con campos vacíos, luego retorno a estado 0 en ≤7 s y uptime sin reinicio. La parte HTTP exige envmond real. |
| PI-12 parcial | Detener solo el probe; observar LED y TX con analizador/terminal pasiva | Ausencia de latido en ≤6 s, señalización sin Linux (si sensor sano), STM32 continúa ENV cada 3 s durante 2 min. Volver a lanzar probe. |
| PF-01 / PF-04 parcial | Probar pulsador externo 3 s, 9 s y 10 s sostenidos; probe sin ACK | Ningún BTN en las dos primeras; cinco BTN separados por 1 s y señal de fallo sin ACK. Soltar para rearmar. |
| PF-02 parcial | Ejecutar probe con ACK simulado habilitado, en montaje de laboratorio aislado | BTN y ACK de prueba; comprobar cese de reintentos. **No** hay marcador persistente ni borrado: la prueba real de factory reset queda pendiente con envmond. |
| PI-06 | Programar exclusivamente la variante de prueba de watchdog indicada en firmware/README | Reinicio tras bloqueo intencional y `STA` causa 2. Reprogramar target normal al terminar. |
| PI-16 | Medir tiempo de lazo y verificar la marca de pila mediante debug/analizador | Comparar métricas de STA con medición real; no asumir precisión por compilación. |

## 5. Criterio de entrega de esta etapa

El monitor se considera candidato a integración tras compilar ambos targets, registrar la placa real utilizada, verificar sensor, UART, latidos, LED, botón y watchdog bajo supervisión física. Las alarmas ambientales configurables, persistencia del historial, interfaz HTTP y reset persistente corresponden a `envmond`, no al firmware ni al probe de laboratorio. Los estados de la [matriz](matriz-verificacion.md) siguen pendientes hasta contar con verificación independiente.

Anotar resultados y enlazar evidencias en [tests/registro.md](../tests/registro.md). Si algo falla, guardar la salida de la prueba antes de cambiar firmware o cableado.

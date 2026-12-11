# Monitor ambiental IoT con red Thread de ESP32-C6

> **Proyecto de Desarrollo de IoT.** Parte del monitor ambiental del curso de Linux embebido
> y le agrega una red Thread de tres ESP32-C6: un coordinador conectado por USB
> a la Raspberry Pi, un gabinete 2 inalámbrico con DHT22 y un ventilador simulado con un LED.
> Firmware, puente y guía: [iot/README.md](iot/README.md). El resto de este documento describe el
> proyecto base (gabinete 1: STM32 + DHT11 por UART), que no cambia.

## Proyecto base: Smart Environmental Monitoring System

Prototipo de **vigilancia microclimática para conservación preventiva de documentos en papel**, usando **STM32 (NUCLEO-L432KC o NUCLEO-L412KB)** y **Raspberry Pi Zero** en el curso de Linux embebido. Monitoriza un **gabinete documental pequeño**, no una bodega completa.

**Evidencia en video y fotos:** [tests/evidencias/multimedia.md](tests/evidencias/multimedia.md) · [carpeta en Drive](https://drive.google.com/drive/folders/1EOd8l2yUUf5ZKwgIBFw3-Nt7O4wKV4NT)

## Problema que resuelve

Las inspecciones ocasionales de temperatura y humedad no revelan qué ocurrió fuera del horario de atención. Registramos el aire próximo a una colección documental y señalamos desviaciones respecto a los límites **configurados**. No controlamos el clima ni diagnosticamos daño del papel.

**Perfil inicial sugerido, editable:** **18–22 °C** y **35–50 % HR**. No son valores universales: consultar [fundamentación, cifras y limitaciones](docs/criterios-conservacion.md), basada en NEDCC 2.1/2.2, Library of Congress y CCI. La instalación en el gabinete y la exactitud con un instrumento de referencia siguen pendientes. El DHT11 es un sensor de bajo costo: su precisión y resolución limitan la interpretación cerca de los umbrales.
## Funcionamiento

1. Un sensor DHT11 (bus digital de un hilo propio del fabricante) mide la temperatura y la humedad.
2. El STM32 adquiere y valida las mediciones cada 3 segundos (modo normal, DHT11 V1.3).
3. El STM32 envía los datos a la Raspberry Pi por UART con un [protocolo de texto verificable](docs/protocolo-uart.md).
4. La Raspberry Pi registra las mediciones, evalúa las alarmas y sirve una interfaz web en la red local.
5. El usuario consulta los valores actuales, el historial y el diagnóstico del sistema desde el navegador. Los LED del equipo muestran el estado sin necesidad de abrir la web.

```
┌──────────┐  DATA   ┌──────────────┐  UART 115200 8N1  ┌──────────────┐  Red local ┌───────────┐
│  DHT11   │◄───────►│ NUCLEO-L432KC│◄─────────────────►│ Raspberry Pi │◄──────────►│ Navegador │
└──────────┘         │  LED + botón │                   │ servicio + web│            └───────────┘
                     └──────────────┘                   └──────────────┘
```

## Elementos del curso

| Requisito | Cómo se cumple |
|---|---|
| Comunicación SBC–microcontrolador | UART, ver [protocolo-uart.md](docs/protocolo-uart.md) |
| Sensado de una variable física | Temperatura y humedad relativa |
| Bring-up | Configuración inicial por web en el primer arranque, ver [manual-usuario.md](docs/manual-usuario.md) |
| Factory reset | Botón físico sostenido 10 s → regreso al bring-up |
| Interfaz de usuario | LED de estado + interfaz web de seguimiento |
| Carcasa | Prototipo ventilado, ver [hardware/](hardware/) |
| Instrumentación soft | Página de diagnóstico: CPU, memoria, almacenamiento, red, puertos, UART, estado del STM32 |

## Estructura del repositorio

```
docs/       Documentación: descripción, requerimientos, arquitectura, protocolo, manual, uso de IA
firmware/   Firmware STM32 (NUCLEO-L432KC / NUCLEO-L412KB)
linux/      Servicio en C para la Raspberry Pi (src/, tests/)
web/        Páginas estáticas de la interfaz web
hardware/   Conexionado, lista de materiales, fotos y carcasa
```

## Documentación

Índice completo y orden de lectura en [docs/README.md](docs/README.md). Los tres documentos principales:

1. [Descripción del sistema](docs/descripcion-sistema.md): qué problema resuelve y para quién.
   - [Criterios ambientales](docs/criterios-conservacion.md): fuentes, intervalos, incertidumbre y decisiones de diseño.
2. [Análisis de requerimientos](docs/requerimientos.md): qué debe hacer, con criterios medibles.
3. [Arquitectura de la solución](docs/arquitectura.md): cómo está construido.

## Equipo

| Integrante | Correo |
|---|---|
| Samuel Elias Gomez Munoz | sgomezmu@unal.edu.co |
| Juan Fernando Martinez Cabrera | jumartinezcab@unal.edu.co |

## Plan de trabajo

El hardware se valida antes de construir el resto del software:

1. Prueba independiente de la Raspberry Pi (arranque, consola, red y UART).
2. Prueba independiente del STM32 + sensor.
3. Comunicación entre placas con datos ficticios.
4. Integración del sensor real.
5. Funcionamiento continuo y pruebas de fallas.
6. Integración final: web, carcasa, instrumentación, bring-up y factory reset.

## Pruebas de firmware y enlace

Ver [la guía de bring-up](docs/bringup-v0.md), [firmware/](firmware/) y [linux/](linux/). La utilidad de laboratorio `uart_probe` no reemplaza a `envmond`. No se deben utilizar datos sintéticos como mediciones del gabinete.

## Estado

La placa final es la Raspberry Pi Zero W Rev 1.1 (ARMv6, Raspberry Pi OS de 32 bits, Wi-Fi de 2,4 GHz, sin Ethernet), con una NUCLEO-L432KC. Las pruebas de banco se hicieron en esa misma placa. [Banco ARMv6 y revisiones probadas](tests/evidencias/zero-w-armv6.md) · [Despliegue de la Fase C con DHT11 real](tests/evidencias/fase-c-zero-w-2026-12-01.md) · [Decisiones abiertas](docs/requerimientos.md#6-decisiones-abiertas)

# Arquitectura de la solución

Versión 0.4 — Raspberry Pi, DHT11 y alcance de las pruebas de desarrollo

Este documento describe **cómo** se construye el sistema. El **qué** está en [requerimientos.md](requerimientos.md) y el **para qué** en [descripcion-sistema.md](descripcion-sistema.md). Los contratos entre partes están en [protocolo-uart.md](protocolo-uart.md) e [interfaces.md](interfaces.md).

Los diagramas están en Mermaid y GitHub los muestra directamente.

> **Aplicación:** supervisión de un gabinete documental pequeño para conservación preventiva del papel. El perfil sugerido de **18–22 °C y 35–50 % HR** es editable; ver [criterios-conservacion.md](criterios-conservacion.md). La aplicación es de vigilancia. [Alcance de las pruebas de banco](../tests/evidencias/zero-w-armv6.md)

## 1. Vistas

| Vista | Pregunta que responde | Sección |
|---|---|---|
| Lógica | ¿Qué bloques hay y qué hace cada uno? | §2 |
| Física | ¿Qué hardware hay y cómo se conecta? | §3 |
| Firmware | ¿Cómo está organizado el programa del STM32? | §4 |
| Software Linux | ¿Qué procesos, módulos y archivos hay en la SBC? | §5 |
| Comportamiento | ¿Cómo interactúan las partes en el tiempo? | §6 |
| Decisiones | ¿Por qué se eligió cada cosa? | §7 |

## 2. Vista lógica

```mermaid
flowchart LR
    S["Sensor DHT11<br/>temperatura y humedad"] -- DATA --> F
    subgraph F["STM32 · tiempo real"]
        F1[Adquisición y validación]
        F2[Protocolo UART]
        F3[LED y botón]
        F4[Watchdog e instrumentación]
    end
    F <-- "UART · tramas ENV/STA/BTN y SYS/ACK" --> L
    subgraph L["Raspberry Pi · Linux · envmond"]
        L1[Recepción y validación]
        L2[Registro e historial]
        L3[Alarmas]
        L4[Configuración, bring-up y reset]
        L5[Métricas del sistema]
        L6[Servidor HTTP + JSON]
    end
    L6 <-- "HTTP · red local" --> U[Navegador del usuario]
    F3 --> V[LED en la carcasa]
```

**Regla de reparto.** Lo que depende del tiempo real o del hardware vive en el STM32 y sigue funcionando sin Linux (RF-06). Lo que necesita almacenamiento, red o interfaz gráfica vive en Linux. El STM32 no guarda configuración: toda la configuración está en Linux, así el factory reset solo tiene que borrar archivos en un lugar.

| Bloque | Dueño | Requerimientos |
|---|---|---|
| Adquisición y validación | Andrew | RF-01 a RF-05 |
| UART en STM32 y enlace físico | Andrew | RF-10, RF-11 |
| UART en Linux, parser, secuencia y latido `SYS` | Mateo | RF-10 a RF-13 |
| LED, botón, watchdog, instrumentación del STM32 | Andrew | RF-05, RF-07, RF-31, RF-50, RF-51, RF-54 |
| Servicio Linux, historial, configuración, HTTP/API y supervisión | Mateo | RF-20 a RF-25, RF-40 a RF-44 |
| Páginas de bring-up y ajustes | Mateo | RF-32, RF-41, RF-42 |
| Dashboard, historial y página de diagnóstico | Juan Fernando | RF-30, RF-60 a RF-64 |
| Pulsador físico, solicitud de reset y LED | Andrew | RF-31, RF-50, RF-51, RF-54 |
| Alarmas y recuperación del factory reset en Linux | Mateo | RF-23, RF-24, RF-52, RF-53 |
| Métricas del sistema y página de diagnóstico | Juan Fernando | RF-60 a RF-64 |

## 3. Vista física

La SBC final es la **Raspberry Pi Zero W Rev 1.1**: ARMv6 de 32 bits hard-float, un núcleo a 1 GHz, 512 MB de RAM, Raspberry Pi OS de 32 bits, Wi-Fi de 2,4 GHz, sin Ethernet y sin RTC. La UART PL011 queda en GPIO14/15 (`/dev/serial0`) con el Bluetooth desactivado por `dtoverlay=disable-bt`. El banco usó esa misma placa con una NUCLEO-L432KC.

```mermaid
flowchart LR
    USB1["USB 5 V"] --> PI
    USB2["USB 5 V"] --> MCU
    PI["Pi Zero W · microSD y Wi-Fi"] <-- "PL011 ↔ USART1 · 3,3 V" --> MCU["NUCLEO-L432KC"]
    PI --- GND((GND común)) --- MCU
    MCU <-- "PB5/D11 · DATA" --> DHT[DHT11]
    MCU --- IO["LED y pulsador de reset"]
```

| Señal | NUCLEO-L432KC | Raspberry Pi Zero W |
|---|---|---|
| UART STM32 TX → Linux RX | PA9/D1 | GPIO15/RXD0, pin físico 10 |
| UART Linux TX → STM32 RX | PA10/D0 | GPIO14/TXD0, pin físico 8 |
| Masa común | GND | Pin físico 6 |
| DHT11 | PB5/D11 para DATA, 3,3 V si la variante lo admite | — |
| LED y pulsador | LD3/PB3, PB0/D3 para LED externo, PA12/D2 para reset | — |

Las placas se alimentaron por USB de forma independiente. El servicio abre `/dev/serial0`, enlazado a `/dev/ttyAMA0` en el banco. [Cableado y alimentación](../hardware/README.md) · [Ensayos por revisión](../tests/evidencias/zero-w-armv6.md)

## 4. Firmware del STM32

Lazo principal cooperativo (*superloop*) sin RTOS, con una base de tiempo de 1 ms (SysTick). Cada tarea revisa si le toca y retorna; las operaciones GPIO de DHT11 y UART tienen tiempos de espera acotados. No se espera indefinidamente a Linux ni a la conversión del sensor.

```mermaid
flowchart TB
    START([Arranque]) --> INIT["Reloj, GPIO, DWT, USART1,<br/>leer RCC_CSR, rellenar pila, IWDG"]
    INIT --> LOOP{Lazo principal}
    LOOP --> T1["sensor_tarea · cada 3 s<br/>pulso de inicio → temporizar 40 bits → validar checksum"]
    LOOP --> T2["uart_rx_tarea · siempre<br/>bytes del búfer circular → parser → SYS / ACK"]
    LOOP --> T3["boton_tarea · cada 10 ms<br/>antirrebote y conteo de 10 s"]
    LOOP --> T4["leds_tarea · cada 10 ms<br/>patrón del estado de mayor prioridad"]
    LOOP --> T5["tx_tarea · ENV cada 3 s (1 s sintético), STA cada 10 s, BTN"]
    LOOP --> T6["instrumentación<br/>medir duración del lazo"]
    LOOP --> WD["Refrescar IWDG"]
```

| Decisión | Motivo |
|---|---|
| Recepción UART por interrupción a un búfer circular | Permite recibir `SYS` aunque el lazo esté ocupado leyendo el sensor; verificar pérdida y temporización en hardware |
| Transmisión HAL síncrona con plazo máximo de 20 ms | Una trama de 33 bytes tarda ~2,9 ms a 115200 baudios; se evita transmitir STA/BTN durante el pulso de inicio del DHT11. Migrar a interrupción/DMA solo si las medidas de lazo lo requieren |
| DHT11 con pulso de inicio no bloqueante (20 ms) y captura de microsegundos acotada | El bus es sensible a la temporización; mantener el intervalo entre adquisiciones y acotar cada espera de flanco |
| IWDG de ~4 s refrescado solo en el lazo | Si cualquier tarea se cuelga, el lazo deja de refrescar y el STM32 se reinicia (RF-05) |
| Lógica pura separada de la HAL (`dht11`, `env_protocol`, `env_control`) | Se prueba en el PC con C y assert (PU-01, PU-02, PU-03, PU-10) |

## 5. Software en la Raspberry Pi

### Procesos

Un único proceso propio, `envmond`, escrito en C, con servidor HTTP embebido. **Biblioteca HTTP: CivetWeb** (licencia MIT, compatible con GPL-3.0), vendorizada como fuente en el commit `3309a6ca` y compilada sin SSL, CGI, Lua ni WebSocket (decisión de Mateo; integrada en la Fase C, ver D4).

`envmond` tiene **un hilo de servicio + hilos HTTP de CivetWeb con mutex** (decisión de Mateo, 2026-11-27):

- El **hilo de servicio** ejecuta un lazo `poll()`: lee la UART sin bloquear, atiende `SIGTERM`/`SIGINT` por `signalfd` y cumple los temporizadores de 1 s (`SYS`) y del intervalo de registro. Es el **único dueño** de la UART, la alarma, el historial, la configuración y el reset.
- CivetWeb crea sus propios hilos (uno de escucha y el mínimo de trabajadores, `num_threads` 1 o 2). Sus manejadores **solo** leen una instantánea del estado o piden aplicar una configuración; ambas operaciones pasan por un mutex que se mantiene muy poco tiempo (copiar una estructura o dejar una petición). Ningún manejador escribe archivos ni toca la UART.
- Se descartó **un servidor HTTP mínimo propio dentro de `poll`** (mantendría un solo hilo, pero agrega código HTTP propio que habría que probar y defender en seguridad) y **Mongoose** (sí se integra en un lazo propio, pero su licencia GPLv2/comercial plantea dudas de compatibilidad con la GPL-3.0 del repositorio). CivetWeb no se integra en un `poll` ajeno: por eso se acepta el mutex.

```mermaid
flowchart LR
    subgraph envmond["envmond (un proceso, un hilo)"]
        direction TB
        EV["Lazo de eventos"]
        UART[uart] --> PARSER[parser]
        PARSER --> ESTADO[(Estado en memoria)]
        ESTADO --> LOGGER[logger]
        ESTADO --> ALARM[alarm]
        ALARM --> UARTTX["uart: enviar SYS"]
        CONFIG[config] --> ALARM
        RESET[reset] --> CONFIG
        METRICS[metrics] --> HTTP
        ESTADO --> HTTP[http + páginas]
        HTTP --> CONFIG
        EV -.-> UART
        EV -.-> HTTP
        EV -.-> LOGGER
    end
    PROC["/proc, /sys"] --> METRICS
    LOGGER --> CSV["/var/lib/envmon/*.csv"]
    CONFIG <--> CFG["/etc/envmon/config"]
```

| Módulo | Dueño | Prueba unitaria |
|---|---|---|
| `uart`, `parser`, `alarm`, `reset` | Mateo | PU-04, PU-05, PU-06, PU-12, PU-13 |
| `config`, `logger`, `http`/API y páginas de bring-up/ajustes | Mateo | PU-07, PU-09, PU-11, PU-14, PU-15 |
| `metrics` y páginas de consulta y diagnóstico | Juan Fernando | PU-08, PI-08, PI-10 |

### Archivos en la Raspberry Pi

| Ruta | Contenido | Dónde vive | Lo borra el factory reset |
|---|---|---|---|
| `/usr/bin/envmond` | Binario del servicio | microSD | No |
| `/usr/share/envmon/www/` | Páginas web estáticas | microSD | No |
| `/lib/systemd/system/envmond.service` (+ `sysusers.d`, `tmpfiles.d`) | Arranque automático y reinicio tras caída de `envmond` con `Restart=always` (RF-20) | microSD | No |
| `/etc/envmon/config` | Configuración del bring-up | microSD | Sí, durante el reset |
| `/etc/envmon/reset.pending` | Marcador durable de restablecimiento pendiente | microSD | Se elimina al finalizar el reset |
| `/var/lib/envmon/AAAA-MM-DD.csv` | Historial agregado | microSD | Sí |

La Raspberry Pi usa Raspberry Pi OS con systemd. La unidad configura el usuario `envmon`, `Restart=always`, `RestartSec=1` y `ProtectSystem=strict`. El estado vive en memoria y se expone mediante HTTP/JSON. El arranque y la recuperación en hardware se ensayaron con la unidad de la Fase B. [Unidad de servicio](../linux/systemd/envmond.service) · [Revisiones probadas](../tests/evidencias/zero-w-armv6.md)

### Compilación

| Objetivo | Comando previsto | Para qué |
|---|---|---|
| Raspberry Pi Zero W (ARMv6 hard-float) | `make -C linux all CC=gcc` en Raspberry Pi OS de 32 bits | Compilación nativa en la Pi con gcc, para el banco y el despliegue |
| Host (x86) | `make host` | Correr el servicio en el PC con un puerto serie virtual (`socat`) y Valgrind |
| Pruebas | `make test` | Pruebas unitarias (Unity o CMocka) |
| Firmware | PlatformIO o STM32CubeIDE + `arm-none-eabi-size` | Binario del STM32 y verificación de tamaño (RNF-13) |

## 6. Comportamiento

### 6.1 Estados del sistema

```mermaid
stateDiagram-v2
    [*] --> Arranque
    Arranque --> FactoryReset: existe reset.pending (reanudar)
    Arranque --> BringUp: no existe config ni reset.pending
    Arranque --> Normal: config válida, sin reset.pending
    BringUp --> Normal: formulario guardado (≤ 5 s)
    Normal --> Alarma: 5 lecturas fuera de rango
    Alarma --> Normal: vuelve al rango con histéresis
    Normal --> FactoryReset: botón 10 s
    Alarma --> FactoryReset: botón 10 s
    FactoryReset --> BringUp: registros y configuración borrados (≤ 30 s)
```

### 6.2 Funcionamiento normal (ENV cada 3 s; SYS cada 1 s)

```mermaid
sequenceDiagram
    participant S as DHT11
    participant M as STM32
    participant L as envmond
    participant W as Navegador
    M->>S: pulso LOW de inicio (DATA)
    Note over M: liberar línea, temporizar pulsos
    S-->>M: 40 bits + validación de suma
    M->>L: $ENV,seq,temp,hr,estado*CS
    L->>L: validar, actualizar estado, evaluar alarma
    L->>M: $SYS,1*CS (latido)
    M->>M: LED verde fijo
    W->>L: GET /api/estado (cada 1–2 s)
    L-->>W: JSON con la medición
```

### 6.3 Bring-up

```mermaid
sequenceDiagram
    participant A as Administrador
    participant W as Navegador
    participant L as envmond
    participant M as STM32
    L->>L: no existe /etc/envmon/config
    L->>M: $SYS,0 (cada 1 s)
    M->>M: LED verde a 1 Hz
    A->>W: abre la dirección de la etiqueta
    W->>L: GET /
    L-->>W: formulario de configuración
    A->>W: completa y pulsa Guardar
    W->>L: POST /api/bringup
    L->>L: validar → archivo temporal → fsync → rename → fsync directorio
    L-->>W: OK, redirige al inicio
    L->>M: $SYS,1
    M->>M: LED verde fijo
```

### 6.4 Factory reset

```mermaid
sequenceDiagram
    participant U as Usuario
    participant M as STM32
    participant L as envmond
    U->>M: mantiene el botón
    M->>M: LED a 5 Hz
    Note over M: 10 s sostenido
    M->>L: $BTN,RST
    L->>L: persistir reset.pending y fsync
    L->>M: $ACK,RST
    L->>M: $SYS,3
    L->>L: borrar historial (repetible)
    L->>L: borrar config y sincronizar directorio
    L->>L: retirar reset.pending al terminar
    L->>M: $SYS,0
    M->>M: LED verde a 1 Hz (bring-up)
    Note over M,L: Sin marcador durable, Linux no envía ACK.<br/>Tras 5 intentos sin ACK, STM32 indica el error.
```

**Recuperación tras apagado:** si existe `/etc/envmon/reset.pending`, `envmond` completa el borrado idempotente antes de habilitar la interfaz web. Si el apagado ocurrió antes de que el marcador fuera durable, permanece la configuración anterior. La recuperación debe validarse con la microSD y la imagen Linux utilizadas; no protege frente a daños físicos o corrupción del sistema de archivos.

### 6.5 Linux no responde

```mermaid
sequenceDiagram
    participant M as STM32
    participant L as envmond
    L--xM: (sin $SYS durante 5 s)
    M->>M: LED "sin Linux"
    loop cada 3 s
        M->>L: $ENV (sigue midiendo y transmitiendo, RF-06)
    end
    Note over L: un supervisor probado reinicia envmond
    L->>M: $SYS,1
    M->>M: vuelve el patrón normal
```

## 7. Decisiones de arquitectura

| # | Decisión | Alternativas descartadas | Motivo | Estado |
|---|---|---|---|---|
| D1 | UART entre placas | SPI, I²C | En el reto anterior el SPI de la SBC no estuvo disponible; la UART se depura con cualquier terminal y basta para las tramas previstas (incluido ensayo a 1 Hz) | Decidida |
| D2 | Protocolo de texto con checksum XOR | Binario con CRC | Legible en la terminal; 33 bytes/s están muy lejos del límite de 115200 baudios | Decidida |
| D3 | C en el firmware y en Linux | Python, Node | Recomendación del curso: compilado, nativo y con menos recursos (RNF-01, RNF-02) | Decidida |
| D4 | Un proceso: un hilo de servicio (lazo `poll`, dueño único del estado) + hilos HTTP de CivetWeb con un mutex corto | Servicio HTTP separado y CGI; servidor HTTP propio en el lazo; Mongoose | CivetWeb (MIT) es compatible con GPL-3.0 y compila sin SSL, CGI ni Lua, pero usa sus propios hilos; el mutex se limita a copiar una instantánea o dejar una petición de configuración (módulo `puente`). El servidor propio agregaba código HTTP a probar y Mongoose tenía dudas de licencia. **Biblioteca HTTP decidida e integrada en la Fase C:** CivetWeb vendorizado en el commit `3309a6ca` (`linux/third_party/civetweb/VERSION`), `num_threads=2`, puerto 80 con `CAP_NET_BIND_SERVICE`; API en `interfaces.md` §2bis | Decidida (Mateo, 2026-11-27) e integrada (Fase C). En la Raspberry Pi Zero W (un núcleo, 512 MB): la Fase C compila de forma nativa como ELF32 ARM EABI5, ARMv6, hard-float. En la regresión por UART virtual se registraron 83/83 comprobaciones ([banco anterior](../tests/evidencias/zero-w-armv6.md)). En una hora de operación con el DHT11 físico (`4bbc2a2`), la CPU media fue de 0,624 % y el RSS máximo de 2.188 KiB ([despliegue de Fase C](../tests/evidencias/fase-c-zero-w-2026-12-01.md)). El diseño no depende de varios núcleos: el hilo de servicio pasa casi todo el tiempo bloqueado en `poll` |
| D5 | Botón de reset en el STM32 | Botón en un GPIO de Linux; opción en la web | Funciona aunque la web no responda; evita resets accidentales desde la red | Decidida |
| D6 | Configuración solo en Linux y reset recuperable mediante `reset.pending` | Configuración también en STM32; borrado sin marcador | Permite reanudar el reset tras corte de alimentación, sujeto a ensayos reales (RF-53) | Propuesta, pendiente validar |
| D7 | Estado en RAM dentro de `envmond` e historial persistente por intervalo | Escribir cada medición en microSD o duplicar estado en archivo JSON | Menos E/S y menos componentes que mantener (RNF-08) | Propuesta |
| D8 | Acceso al bring-up por dirección fija | DHCP + buscar la IP en el router | Un usuario no experto no sabe encontrar la IP (RF-46) | Propuesta (punto de acceso Wi-Fi propio de la Raspberry Pi Zero W en bring-up, ver RF-46 en `requerimientos.md` §6; se decide en PI-01) |
| D9 | SBC final: Raspberry Pi Zero W Rev 1.1 | Raspberry Pi Zero 2 W | La Milk-V Duo S se perdió el 2026-11-27 y se reemplazó por la Raspberry Pi Zero W. | Decidida (equipo, 2026-11-30) |

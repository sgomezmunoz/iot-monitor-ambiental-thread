# Hardware

## Lista de materiales

| Elemento | Banco de desarrollo y placa final | Pendiente |
|---|---|---|
| SBC y microSD | Raspberry Pi Zero W Rev 1.1, Raspberry Pi OS de 32 bits | — |
| MCU | NUCLEO-L432KC | NUCLEO-L412KB como alternativa con su propio binario |
| Sensor | Módulo DHT11 con DATA en PB5/D11 | Exactitud y revisión comercial del módulo por verificar |
| LED y pulsador | LD3 de placa y acceso a PA12/D2 para el ensayo de reset | LED rojo externo en PB0/D3 y pulsador para la carcasa |
| Alimentación | USB de 5 V independiente para cada placa | Configuración final por verificar |

## Conexionado del banco

| Raspberry Pi Zero W | NUCLEO-L432KC |
|---|---|
| Pin físico 8, GPIO14/TXD0 | CN3.2, D0/PA10 (RX USART1) |
| Pin físico 10, GPIO15/RXD0 | CN3.1, D1/PA9 (TX USART1) |
| Pin físico 6, GND | CN3.4, GND |

El enlace usa 3,3 V y 115200 8N1. Se comparte GND y las placas mantienen sus fuentes USB independientes. El USB de ST-LINK sirve para programar y depurar la NUCLEO. [Pinout de ST](https://www.st.com/resource/en/user_manual/um1956-stm32-nucleo32-boards-mb1180-stmicroelectronics.pdf) · [Configuración Linux de PL011](../linux/README.md#6-servicio-envmond-compilación-pruebas-e-instalación)

## Sensor DHT11

Conectar DATA a PB5/D11 del NUCLEO, GND a GND y VCC a 3,3 V **solo si la variante admite esa tensión**. Usar pull-up de 4,7 kΩ a 3,3 V si no está incorporado; identificar el orden de pines impreso (no asumir que los módulos de tres pines tienen el mismo pinout). Cable corto. Si la variante requiere 5 V, verificar el circuito y adaptar niveles antes de conectar DATA; no llevar 5 V directamente al GPIO por defecto. No se utiliza I²C. La revisión antigua puede requerir un periodo superior a 5 s para máxima exactitud; el firmware de este PR adopta 3 s para V1.3. Ver [fuente y limitaciones](../docs/criterios-conservacion.md).

## Aplicación documental y posición del sensor

El elemento sensible DHT11 debe estar en el aire próximo a los documentos de **un gabinete pequeño**, separado térmicamente de las placas Raspberry Pi y STM32. Evitar puerta, rejilla, sol, calefacción y condensación. Registrar la ubicación y verificar sesgo térmico (PS-03), exactitud (PS-02) y representatividad antes de afirmar que el punto caracteriza todo el compartimento. Un sensor no caracteriza una bodega completa.

[Fundamentación y recomendaciones de colocación](../docs/criterios-conservacion.md).

## Carcasa

Prototipo ventilado. El sensor queda separado de las placas o en la zona ventilada. Quedan accesibles: botón de reset, LED y alimentación.

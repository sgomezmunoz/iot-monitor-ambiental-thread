# Documentación

## Orden de lectura (y de presentación)

| # | Documento | Pregunta que responde |
|---|---|---|
| 1 | [Descripción del sistema](descripcion-sistema.md) | ¿Qué problema resuelve y para quién? |
| 1a | [Criterios ambientales de conservación](criterios-conservacion.md) | ¿Qué números están sustentados por bibliografía y cuáles son decisiones de diseño? |
| 2 | [Requerimientos](requerimientos.md) | ¿Qué debe hacer, con qué criterio medible? |
| 3 | [Arquitectura](arquitectura.md) | ¿Cómo está construido y por qué? |

## Contratos entre partes

| Documento | Conecta |
|---|---|
| [Protocolo UART](protocolo-uart.md) | STM32 ↔ `envmond` |
| [Interfaces](interfaces.md) | `envmond` ↔ web, configuración y diagnóstico |

## Pruebas de desarrollo

- [Bring-up STM32 + Raspberry Pi Zero W](bringup-v0.md): instalación, cableado, diagnóstico y ensayos físicos pendientes.
- [Registro de ejecuciones](../tests/registro.md): resultados offline y formato para evidencia de laboratorio.
- [Banco Raspberry Pi Zero W ARMv6](../tests/evidencias/zero-w-armv6.md) con las revisiones y resultados de desarrollo.
- [Despliegue de la Fase C con DHT11 real](../tests/evidencias/fase-c-zero-w-2026-12-01.md), incluida la medición de recursos de una hora.

## Producto y gestión

| Documento | Contenido |
|---|---|
| [Manual de usuario](manual-usuario.md) | Bring-up, uso diario, LED y factory reset para un usuario no experto |
| [Uso de IA](uso-ia.md) | Declaración de uso de IA |

## Convenciones

- Cada documento lleva un número de versión al inicio.
- Los requerimientos (`RF-`, `RNF-`) y las pruebas (`PU-`, `PI-`, `PB-`, `PF-`, `PS-`) tienen IDs fijos: no se renumeran; si uno se elimina, se marca como retirado.
- Los cambios entran a `main` por pull request revisado por un integrante distinto del autor.

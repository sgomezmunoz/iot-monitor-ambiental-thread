# Evidencia de la fase 5: puente de punta a punta en la Pi

Fecha: 2026-12-11, 09:45–09:48. `iot/tools/puente_iot.py` corriendo en la Raspberry Pi Zero W con el coordinador C6 #1 en `/dev/ttyACM0`:

```
python3 iot/tools/puente_iot.py --puerto /dev/ttyACM0 \
  --gabinete fd4e:f649:6e94:4db7:b32b:ef20:79bb:cd94 \
  --ventilador fd4e:f649:6e94:4db7:d6c3:2c33:fa13:62b7 \
  --salida evidencia-fase5.log -v
```

| Prueba | Resultado |
|---|---|
| Pruebas del puente en la Pi (`python3 -m unittest discover -s iot/tools/tests`) | ✅ 39 OK |
| Abrir el puerto sin reiniciar el coordinador | ✅ conectado en ~2 s |
| Gabinete → trama `NOD` | ✅ 4 tramas `$NOD,02,…` cada 45 s, 20,00 °C y 80,8–81,2 %HR, estado 0 |
| Regla del ventilador (HR > 50 %) | ✅ `$ACT,03,1,0`; el nodo confirma con `a1617601` y su LED queda blanco con GPIO10 encendido (visto en la placa) |
| Reafirmación del ventilador | ✅ `con 1` cada 30 s con respuesta |
| Cierre con SIGINT | ✅ `EVENTO fin` |

Log: [`fase5-punta-a-punta-2026-12-11.log`](fase5-punta-a-punta-2026-12-11.log).

Pendiente: las pruebas de falla de [README §6](../../README.md#6-pruebas-de-falla-evidencia-con---salida) (sensor desconectado, nodo caído, ventilador caído, regla bajando de 47 %HR, latencia).

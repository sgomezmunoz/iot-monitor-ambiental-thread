# Manual de usuario: monitor ambiental para gabinetes de documentos

Versión: 0.4 (borrador para la Raspberry Pi Zero W, pendiente de las pruebas PB-05 y PB-06)

> **Partes por confirmar.** Este manual describe el prototipo actual. Los pasos marcados como **«por confirmar»** dependen de una decisión pendiente: cómo se conecta el computador o el celular al equipo la primera vez (RF-46). Se completarán cuando el equipo la tome.

## Contenido

1. [Qué es y para qué sirve](#1-qué-es-y-para-qué-sirve)
2. [Qué trae y cómo se conecta](#2-qué-trae-y-cómo-se-conecta)
3. [Primer uso: configurar el equipo](#3-primer-uso-configurar-el-equipo)
4. [Qué significan las luces](#4-qué-significan-las-luces)
5. [Cómo leer las páginas del equipo](#5-cómo-leer-las-páginas-del-equipo)
6. [Cambiar el nombre o los límites](#6-cambiar-el-nombre-o-los-límites)
7. [Qué hacer ante una alarma o «sin datos»](#7-qué-hacer-ante-una-alarma-o-sin-datos)
8. [Volver a la configuración de fábrica](#8-volver-a-la-configuración-de-fábrica)
9. [Dónde colocar el sensor](#9-dónde-colocar-el-sensor)
10. [Lo que el equipo puede y no puede hacer](#10-lo-que-el-equipo-puede-y-no-puede-hacer)
11. [Problemas frecuentes](#11-problemas-frecuentes)
12. [Anexo técnico](#anexo-técnico)

## 1. Qué es y para qué sirve

Es un equipo pequeño que **vigila la temperatura y la humedad del aire** dentro de un gabinete, armario o vitrina donde se guardan libros, cartas, carpetas u otros documentos en papel.

- Mide cada 3 segundos y guarda un resumen cada minuto: promedio, mínimo y máximo.
- Muestra los valores en una página web, que se abre desde un computador o un celular. No hace falta instalar ningún programa.
- Avisa con una luz y en la página cuando la temperatura o la humedad se salen, durante un rato, de los límites que usted eligió.
- Guarda el historial de los últimos días, 7 si no se cambia.

**No enfría, no seca el aire ni revisa el estado de los documentos.** Solo observa y avisa. Lo que haga con esa información depende de usted o de la persona encargada de la colección.

## 2. Qué trae y cómo se conecta

### Partes

| Parte | Para qué sirve |
|---|---|
| Caja del equipo, con dos luces (verde y roja) y un botón hundido | Contiene las dos tarjetas electrónicas: la que mide y la que guarda los datos y muestra la página web |
| Sensor de temperatura y humedad, unido a la caja por un cable | Es la parte que va **dentro** del gabinete |
| Fuente de alimentación USB de 5 V y su cable | Da energía al equipo. **Por confirmar:** si es una sola fuente o dos, según la medición de consumo |
| Etiqueta en la caja | Trae el nombre de la red y la dirección de la página para el primer uso (**por confirmar**, ver la sección 3) |

El botón está hundido a propósito, para que no se presione por accidente. Solo se usa para volver a la configuración de fábrica (sección 8).

### Conexión

1. Coloque el **sensor** dentro del gabinete, en el aire, sin tocar los documentos (vea la sección 9).
2. Deje la **caja** fuera del gabinete o lejos del sensor: las tarjetas se calientan un poco y podrían alterar la medición.
3. Conecte la fuente USB a un tomacorriente y el cable al equipo.
4. Espere hasta **un minuto y medio**: el equipo arranca solo y no tiene botón de encendido.

## 3. Primer uso: configurar el equipo

La primera vez, y también después de volver a fábrica, el equipo no tiene nombre ni límites. Lo indica con la **luz verde parpadeando despacio** (una vez por segundo).

Necesita un computador o un celular con Wi-Fi y un navegador web actualizado.

1. **Conéctese al equipo.** **Por confirmar:**
   - Lo previsto es que, mientras no esté configurado, el equipo cree su propia red Wi-Fi, con el nombre que trae la etiqueta (por ejemplo, `envmon-XXXX`).
   - Conecte el computador o el celular a esa red.
   - Esta red no da acceso a internet. Es normal que el celular lo advierta: elija **quedarse conectado**.
2. **Abra la página de configuración.**
   - Escriba en el navegador la dirección de la etiqueta. **Por confirmar**; lo previsto es `http://192.168.4.1`.
   - No hace falta buscar la dirección del equipo ni configurar nada más en el computador.
   - Mientras el equipo no esté configurado, cualquier página lleva a este formulario.
3. **Llene el formulario.** Si un dato no es válido, el mensaje aparece **junto a ese campo**.
   - **Nombre del gabinete o del equipo.** Por ejemplo, «Gabinete documental A». Hasta 40 caracteres: letras, números, espacios y `- _ . ( )`.
   - **Contraseña de administrador.** Entre 8 y 64 caracteres; escríbala dos veces. **Guárdela en un lugar seguro:** se pide cada vez que cambie el nombre o los límites. Si la pierde, la única forma de cambiarla es volver a la configuración de fábrica, y eso **borra el historial** (sección 8).
   - **Servidor de hora.** Si el equipo tendrá internet, deje el que aparece. Si no, déjelo vacío: al guardar, el equipo toma la hora del computador o celular que está usando. Revise antes que ese aparato tenga la hora correcta.
   - **Intervalo del historial.** Cada cuántos segundos se guarda un resumen. 60 s está bien para casi todos los casos; acepta de 60 a 3600.
   - **Días de historial.** Cuántos días se guardan, de 1 a 30. Los más viejos se borran solos.
   - **Límites de temperatura y humedad.** El formulario propone **18–22 °C y 35–50 % de humedad**, un perfil sugerido para papel (sección 10). **Puede cambiarlos** según su colección o lo que le indique un especialista. El mínimo debe ser menor que el máximo y con un margen suficiente: al menos 1 °C para la temperatura y 4 puntos para la humedad.
4. Pulse **Guardar**.
   - En pocos segundos aparece la página de inicio y la **luz verde queda fija**: el equipo ya está vigilando.
   - No hace falta reiniciarlo.
5. **Cómo entrar después.** **Por confirmar:** depende de si el equipo mantiene su propia red Wi-Fi o se une a la red de la institución. Este punto se completará cuando el equipo tome la decisión.

## 4. Qué significan las luces

Las luces funcionan aunque nadie esté mirando la página.

| Luz verde | Luz roja | Qué significa | Qué hacer |
|---|---|---|---|
| Fija | Apagada | Todo funciona y los valores están dentro de los límites | Nada |
| Parpadea despacio | Apagada | El equipo no está configurado | Siga la sección 3 |
| Fija | Parpadea despacio | **Alarma:** la temperatura o la humedad llevan un rato fuera de los límites | Vea la sección 7 |
| Apagada | Fija | **Falla del sensor:** no responde o sus lecturas no son válidas | Revise el cable del sensor (sección 11) |
| Apagada | Dos destellos cada 2 segundos | La parte que guarda los datos y muestra la página no responde. Es normal durante el arranque | Espere 2 minutos; si sigue, desconecte y vuelva a conectar la alimentación |
| Parpadeo rápido | Parpadeo rápido | Se está presionando el botón de fábrica, o se están borrando los datos | Espere (sección 8) |
| Apagada | Tres destellos | Se pidió volver a fábrica, pero el equipo no lo pudo confirmar | Desconecte y vuelva a conectar la alimentación, espere 2 minutos y repita la sección 8 |

Si pasan dos cosas a la vez, las luces muestran la más importante, en este orden:

1. volver a fábrica;
2. falla del sensor;
3. la parte de datos no responde;
4. alarma;
5. sin configurar;
6. normal.

## 5. Cómo leer las páginas del equipo

Arriba de cada página están los enlaces **Inicio**, **Diagnóstico** y **Ajustes**. La página se actualiza sola; no hace falta recargarla.

### Inicio: la medición de ahora

- **La franja de aviso** dice, en una frase, cómo está el equipo. Puede decir:
  - «Funcionamiento normal»;
  - «Alarma: condición fuera del perfil configurado»;
  - «Falla del sensor»;
  - «Sin datos del sensor»;
  - «Sin datos del STM32» (la tarjeta que mide no envía datos);
  - «Sin conexión con el equipo».
- **Temperatura y humedad** muestran el último valor medido, con una barra que marca dónde está ese valor y la zona de sus límites (en verde). Al lado aparece una de estas etiquetas:
  - **«Lectura actual dentro del perfil»:** el valor de ahora está dentro de sus límites.
  - **«Lectura actual fuera del perfil»:** el valor de ahora está fuera, pero **todavía no es una alarma**. La alarma solo se da si el valor sigue fuera durante unos 15 segundos seguidos (5 mediciones). Así una puerta abierta un instante no la dispara.
  - **«Sin datos»:** no llegó una medición válida en los últimos 5 segundos. La página **no muestra un valor viejo**; pone «—».
- **Estado del sistema y sensor** muestra el estado general (Normal, Alarma, Bring-up o Reset en curso) y **cómo deberían estar las luces de la caja**. Si la página no puede saberlo, dice «Desconocido».
- **La franja de números pequeños** es para soporte técnico (vea el anexo).

### Inicio: el historial

Más abajo de la misma página está el historial. Se actualiza cada minuto.

- Elija cuántas horas quiere ver con los botones (**1 h, 6 h, 24 h, 72 h, 168 h = 7 días**) o escriba un número de 1 a 168 y pulse **Consultar**.
- **El resumen** muestra el promedio, el mínimo y el máximo de ese periodo, y cuántos minutos tienen datos.
- **Las gráficas** tienen una línea (el promedio de cada minuto) y una banda alrededor (el mínimo y el máximo). La franja verde son sus límites.
  - Si la línea se corta, en ese tiempo no hubo datos: equipo apagado o sensor desconectado.
  - Toque la gráfica, o pase el ratón por encima, para ver el valor de un momento. Con el teclado: flechas izquierda y derecha.
- **La tabla** lista cada minuto. Puede filtrarla para ver solo los minutos con el promedio fuera de sus límites, o los minutos sin datos.

### Diagnóstico

Es una página **para soporte técnico**. Muestra:

- cuánto trabajo, memoria y espacio usa el equipo;
- su conexión de red;
- la comunicación con la tarjeta que mide;
- los datos internos de esa tarjeta.

No necesita entenderla para el uso diario. Si pide ayuda, una captura de esta página es muy útil.

## 6. Cambiar el nombre o los límites

1. Entre en **Ajustes**.
2. Cambie el nombre o los límites de temperatura y humedad. El resto de la configuración (hora, intervalo y días de historial) solo se cambia volviendo a fábrica.
3. Escriba la **contraseña de administrador** y pulse **Guardar**. Los límites nuevos se aplican en pocos segundos.

Si la contraseña es incorrecta, no se guarda nada. Después de **5 intentos fallados seguidos**, el equipo pide esperar unos 30 segundos.

## 7. Qué hacer ante una alarma o «sin datos»

**Alarma** (luz verde fija y roja parpadeando despacio; aviso rojo en la página):

1. Mire en la página **qué valor** está fuera (temperatura o humedad) y en el historial **desde cuándo**.
2. Busque una causa en el entorno: una puerta abierta, sol directo, una fuga, un aire acondicionado o una calefacción cerca, mucha gente en el cuarto.
3. Si puede, compárelo con otro termómetro o higrómetro confiable.
4. Avise a la persona encargada de la colección. La alarma indica una **desviación respecto de los límites que usted eligió**, no que los documentos ya estén dañados.
5. La alarma se apaga sola cuando el valor vuelve a estar dentro de los límites con un pequeño margen.

**«Sin datos»** o **falla del sensor** (luz roja fija):

1. Revise que el cable del sensor esté bien conectado y no esté roto.
2. Si el sensor se mojó o hay condensación, desconecte la alimentación y deje secar.
3. Al reconectarlo, las mediciones vuelven en pocos segundos, sin reiniciar.

**«Sin datos del STM32»:** la tarjeta que mide no está enviando datos. Desconecte y vuelva a conectar la alimentación. Si sigue igual, pida ayuda técnica.

**«Sin conexión con el equipo»:** el computador o celular no llega al equipo. Revise que esté conectado a la red correcta (sección 3) y que el equipo tenga alimentación.

## 8. Volver a la configuración de fábrica

**Borra toda la configuración (nombre, contraseña y límites) y todo el historial.** No se puede deshacer. No hay forma de hacerlo desde la página web: solo con el botón.

1. Con el equipo encendido, presione el botón hundido con un clip o la punta de un lápiz y **manténgalo presionado 10 segundos**. Mientras lo presiona, las dos luces parpadean rápido.
2. Suéltelo. En **menos de 30 segundos** la luz verde vuelve a parpadear despacio: el equipo está otra vez sin configurar.
3. Configúrelo de nuevo (sección 3).

**Si suelta el botón antes de 10 segundos, no pasa nada.**

**Si se va la luz durante el borrado,** el equipo lo termina al volver la energía, antes de mostrar la página. Si se fue justo al soltar el botón, puede que no se haya borrado nada: en ese caso la luz verde vuelve a quedar fija, y basta con repetir el paso 1.

## 9. Dónde colocar el sensor

- Póngalo **en el aire del gabinete**, a una altura parecida a la de los documentos, **sin tocarlos** y sin apoyarlo en el piso.
- Lejos de puertas, ventanas, rejillas de aire, calefactores, lámparas y lugares con goteo o condensación.
- Deje la **caja del equipo fuera del gabinete**, o al menos separada del sensor, y sin tapar sus ranuras de ventilación.
- Anote dónde lo puso y la fecha. De vez en cuando compare la medición con un termohigrómetro confiable.
- **Un solo sensor representa el aire de ese punto**, no todo un cuarto, una bodega ni varias cajas distintas.

## 10. Lo que el equipo puede y no puede hacer

- **Es un prototipo de vigilancia**, no un instrumento de laboratorio ni un equipo certificado.
- **El sensor (DHT11) tiene un margen de error de unos ±2 °C y ±5 puntos de humedad.**
  - Si la página dice 50 % de humedad, la real puede estar entre 45 % y 55 %.
  - Por eso, cerca de un límite, el equipo **no puede asegurar** de qué lado está el valor real.
  - Los dos decimales de la página no significan esa precisión.
- **Los límites 18–22 °C y 35–50 % son un punto de partida sugerido para papel**, tomado de guías de conservación. **No son una regla universal.** Otros materiales (fotografías, películas, pergaminos) necesitan otros valores. Si cuenta con un especialista en conservación, siga su criterio.
- **No enfría, no seca el aire ni detecta moho o daño.** No mide la humedad del papel, solo la del aire.
- **El historial guarda un resumen por minuto.** Una variación de pocos segundos se refleja en el mínimo o el máximo de ese minuto, pero no se sabe cuánto duró exactamente.
- **Sin internet**, la hora sale del aparato con el que se configuró. Si esa hora estaba mal, el historial queda con la hora corrida.

Las fuentes y el detalle están en [criterios-conservacion.md](criterios-conservacion.md).

## 11. Problemas frecuentes

| Lo que pasa | Causa probable | Qué hacer |
|---|---|---|
| Ninguna luz encendida | Sin alimentación | Revise la fuente, el cable y el tomacorriente |
| Luz roja con dos destellos durante varios minutos | El equipo no terminó de arrancar | Desconecte y vuelva a conectar la alimentación; espere 2 minutos |
| No encuentro la red del equipo, o la dirección no abre | **Por confirmar** (depende de RF-46) | Revise el nombre de la red y la dirección en la etiqueta; acérquese al equipo; desactive los datos móviles del celular mientras configura |
| El formulario no guarda y marca un campo | Ese dato no es válido | Lea el mensaje junto al campo y corríjalo |
| «Contraseña incorrecta» en Ajustes | Contraseña equivocada | Revise mayúsculas y minúsculas. Si la perdió, solo queda volver a fábrica (sección 8), que borra el historial |
| «Demasiados intentos. Espere…» | 5 contraseñas incorrectas seguidas | Espere el tiempo indicado e intente de nuevo |
| Luz roja fija o «Falla del sensor» | Sensor desconectado, cable dañado o sensor mojado | Revise el cable y el sensor (sección 7) |
| «Sin datos del STM32» | La tarjeta que mide no envía datos | Desconecte y vuelva a conectar la alimentación; si sigue, pida ayuda técnica |
| «Sin conexión con el equipo» | El computador o celular perdió la conexión | Revise la red y la alimentación del equipo |
| El historial está vacío | El equipo se acaba de configurar o de volver a fábrica | Espere: el primer resumen aparece al cabo de un minuto |
| La hora del historial está corrida | Se configuró sin internet con un aparato que tenía la hora mal | Vuelva a fábrica y configure de nuevo con la hora correcta. **Esto borra el historial** |
| Los valores no coinciden con otro termómetro | Margen de error del sensor, o calor de la caja cerca del sensor | Diferencias de hasta unos 2 °C o 5 puntos de humedad son esperables (sección 10); aleje la caja del sensor |

## Anexo técnico

Para soporte técnico. Los detalles completos están en los documentos enlazados.

- **Componentes:**
  - Sensor DHT11 V1.3, leído por un microcontrolador STM32 (NUCLEO-L432KC o L412KB);
  - Raspberry Pi Zero W con Raspberry Pi OS y el servicio `envmond`, en C;
  - comunicación entre las dos tarjetas por UART a 115200 baudios ([protocolo-uart.md](protocolo-uart.md)).
- **Tiempos:**
  - una medición cada 3 s;
  - resumen de historial cada 60 s (configurable de 60 a 3600 s);
  - historial de 7 días (configurable de 1 a 30);
  - la alarma se activa tras 5 lecturas válidas seguidas fuera de los límites y se apaga con una histéresis de 0,5 °C o 2 puntos de HR;
  - «sin datos» se muestra a los 5 s sin una medición válida;
  - la página consulta el estado cada 2 s y el historial cada 60 s.
- **Páginas y API** (todas en el puerto 80, sin recursos de internet):
  - `/` (inicio), `/diagnostico.html` y `/ajustes.html`; en bring-up, todo redirige a `/bringup.html`;
  - API JSON: `GET /api/estado`, `/api/historial?horas=N`, `/api/diagnostico` y `/api/config`, y `POST /api/bringup` y `/api/ajustes` ([interfaces.md](interfaces.md) §2 y §2bis).
- **Números de la página de inicio:** secuencia de la última trama `ENV`, tramas recibidas, perdidas y con error, segundos desde la última trama del STM32, errores del sensor, versión de firmware y tiempo encendido del STM32. Más de 7 s sin tramas se muestra como «Sin datos del STM32».
- **Diagnóstico:**
  - CPU, memoria y almacenamiento;
  - bytes por interfaz de red;
  - puertos en escucha con su proceso (los de otros usuarios figuran como «desconocido»);
  - contadores de la UART;
  - datos del STM32: tiempo encendido, errores del sensor, causa del último reinicio (0 = encendido, 1 = pin de reset, 2 = watchdog, 3 = software, 4 = otra), versión, duración máxima del lazo y pila libre;
  - consumo de `envmond`: memoria residente, CPU y descriptores abiertos.
- **Archivos en la Raspberry:**
  - configuración en `/etc/envmon/config` (la contraseña se guarda solo como hash SHA-512);
  - historial en `/var/lib/envmon/` (un CSV por día);
  - durante un reset existe el marcador `/etc/envmon/reset.pending`.
- **Por confirmar:**
  - el acceso para el primer uso y el uso diario (RF-46; recomendación: punto de acceso Wi-Fi propio, [guia-envmond.md](guia-envmond.md) §7.5);
  - si la alimentación es una sola fuente o dos (RNF-05, PS-06).

#!/usr/bin/env python3
"""Puente IoT: coordinador Thread (ESP32-C6 #1) -> tramas NOD/ACT para envmond.

El coordinador expone el shell de OpenThread por USB-Serial-JTAG. El puente:

* abre el puerto con DTR y RTS en bajo (no reinicia la placa) y se reconecta
  cada 2 s si el puerto desaparece (reenumeración USB);
* inicia CoAP y observa ``env/air`` del gabinete 2 (C6 #2);
* traduce cada notificación CBOR {"t", "h"[, "s"]} a una trama
  ``$NOD,02,<seq>,<temp>,<hr>,<estado>*CS``;
* decide el ventilador en el borde (enciende con hr > 80,00 %, apaga con
  hr < 77,00 %) y lo ordena con un PUT CON al C6 #3; la respuesta del nodo se
  publica como ``$ACT,03,<v>,<err>*CS``.

Formato de tramas: docs/protocolo-uart.md (§2) y la propuesta NOD/ACT para la
v0.4. Solo usa la biblioteca estándar y pyserial (python3-serial de Debian); la
lógica (análisis de líneas, CBOR, tramas, regla del ventilador y temporizadores
con reloj inyectable) no necesita pyserial ni un puerto serie.
"""
from __future__ import annotations

import argparse
import errno
import ipaddress
import math
import os
import re
import signal
import stat
import struct
import sys
import threading
import time
from collections import deque
from datetime import datetime
from decimal import ROUND_HALF_UP, Decimal, localcontext

# --------------------------------------------------------------------------
# Tramas (docs/protocolo-uart.md §2)
# --------------------------------------------------------------------------

LARGO_MAX = 64            # bytes, incluidos '$' y '\r\n'
SEQ_MOD = 100_000_000     # seq de 8 dígitos
NODO_GABINETE = 2
NODO_VENTILADOR = 3

# Estados NOD (propuesta v0.4)
NOD_VALIDA = 0
NOD_SIN_LECTURA = 1
NOD_FUERA_RANGO = 3
NOD_SIMULADA = 4
NOD_CAIDO = 5

# Rango admitido de la lectura (DHT22)
T_MIN, T_MAX = -40.0, 85.0
H_MIN, H_MAX = 0.0, 100.0

# Regla del ventilador, en centésimas de %HR (valor ya redondeado de la trama)
HR_ENCENDER = 8000        # enciende cuando hr > 80,00 %
HR_APAGAR = 7700          # apaga cuando hr < 77,00 %

CARGA_SIN_LECTURA = "no fresh reading"   # carga de texto de un 5.03


def checksum(carga: str) -> int:
    """XOR de todos los bytes entre '$' y '*' (esquema NMEA 0183)."""
    cs = 0
    for b in carga.encode("ascii"):
        cs ^= b
    return cs


def formatear(carga: str) -> str:
    """Equivalente de uart_formatear(): '$<carga>*<CS>\\r\\n' (≤ 64 bytes)."""
    if not carga:
        raise ValueError("carga vacía")
    for ch in carga:
        o = ord(ch)
        if o < 0x20 or o > 0x7E or ch in "$*":
            raise ValueError("carácter no admitido en la carga: %r" % ch)
    trama = "$%s*%02X\r\n" % (carga, checksum(carga))
    if len(trama) > LARGO_MAX:
        raise ValueError("trama de %d bytes supera %d" % (len(trama), LARGO_MAX))
    return trama


def centesimas(x: float) -> int:
    """Redondea x·100 al entero más cercano; los empates se alejan de cero."""
    if isinstance(x, bool) or not isinstance(x, (int, float)) or not math.isfinite(x):
        raise ValueError("valor no numérico o no finito: %r" % (x,))
    with localcontext() as ctx:
        ctx.prec = 400    # exacto para cualquier double
        return int((Decimal(x) * 100).quantize(Decimal(1), rounding=ROUND_HALF_UP))


def campo_temp(c: int) -> str:
    """Temperatura en centésimas de °C: signo + 5 dígitos (+02450, -00500)."""
    if not -99999 <= c <= 99999:
        raise ValueError("temperatura fuera del formato: %d" % c)
    return "%s%05d" % ("-" if c < 0 else "+", abs(c))


def campo_hr(c: int) -> str:
    """Humedad en centésimas de %: 5 dígitos, ≤ 10000."""
    if not 0 <= c <= 10000:
        raise ValueError("humedad fuera del formato: %d" % c)
    return "%05d" % c


def trama_nod(seq: int, estado: int, temp_c: int | None = None,
              hr_c: int | None = None, nodo: int = NODO_GABINETE) -> str:
    """$NOD,<nodo 2d>,<seq 8d>,<temp>,<hr>,<estado>*CS\\r\\n (vacíos si None)."""
    if (temp_c is None) != (hr_c is None):
        raise ValueError("temp y hr van juntos o vacíos")
    if not 0 <= estado <= 9:
        raise ValueError("estado inválido: %r" % (estado,))
    t = "" if temp_c is None else campo_temp(temp_c)
    h = "" if hr_c is None else campo_hr(hr_c)
    return formatear("NOD,%02d,%08d,%s,%s,%d" % (nodo, seq % SEQ_MOD, t, h, estado))


def trama_act(v: int, err: int, nodo: int = NODO_VENTILADOR) -> str:
    """$ACT,<nodo 2d>,<v 0|1>,<err 0|1>*CS\\r\\n."""
    if v not in (0, 1) or err not in (0, 1):
        raise ValueError("v y err deben ser 0 o 1")
    return formatear("ACT,%02d,%d,%d" % (nodo, int(v), int(err)))


# --------------------------------------------------------------------------
# CBOR mínimo (RFC 8949): mapas/arreglos definidos, textos, enteros, flotantes
# --------------------------------------------------------------------------

class ErrorCBOR(ValueError):
    pass


def decodificar_cbor(datos: bytes):
    valor, pos = _cbor_item(bytes(datos), 0, 0)
    if pos != len(datos):
        raise ErrorCBOR("bytes sobrantes tras el primer elemento")
    return valor


def _cbor_arg(datos: bytes, pos: int, info: int):
    if info < 24:
        return info, pos
    n = {24: 1, 25: 2, 26: 4, 27: 8}.get(info)
    if n is None:
        raise ErrorCBOR("longitud indefinida o reservada (info %d)" % info)
    if pos + n > len(datos):
        raise ErrorCBOR("CBOR truncado")
    return int.from_bytes(datos[pos:pos + n], "big"), pos + n


def _cbor_item(datos: bytes, pos: int, prof: int):
    if prof > 8:
        raise ErrorCBOR("anidamiento excesivo")
    if pos >= len(datos):
        raise ErrorCBOR("CBOR truncado")
    ib = datos[pos]
    pos += 1
    mayor, info = ib >> 5, ib & 0x1F
    if mayor == 7:
        formatos = {25: (">e", 2), 26: (">f", 4), 27: (">d", 8)}
        if info in formatos:
            fmt, n = formatos[info]
            if pos + n > len(datos):
                raise ErrorCBOR("CBOR truncado")
            return struct.unpack(fmt, datos[pos:pos + n])[0], pos + n
        simples = {20: False, 21: True, 22: None}
        if info in simples:
            return simples[info], pos
        raise ErrorCBOR("valor simple no admitido (info %d)" % info)
    val, pos = _cbor_arg(datos, pos, info)
    if mayor == 0:
        return val, pos
    if mayor == 1:
        return -1 - val, pos
    if mayor in (2, 3):
        if pos + val > len(datos):
            raise ErrorCBOR("CBOR truncado")
        crudo = datos[pos:pos + val]
        if mayor == 2:
            return crudo, pos + val
        try:
            return crudo.decode("utf-8"), pos + val
        except UnicodeDecodeError as e:
            raise ErrorCBOR("texto UTF-8 inválido") from e
    if mayor == 4:
        lista = []
        for _ in range(val):
            item, pos = _cbor_item(datos, pos, prof + 1)
            lista.append(item)
        return lista, pos
    if mayor == 5:
        mapa = {}
        for _ in range(val):
            clave, pos = _cbor_item(datos, pos, prof + 1)
            if not isinstance(clave, (str, int)):
                raise ErrorCBOR("clave de mapa no admitida")
            mapa[clave], pos = _cbor_item(datos, pos, prof + 1)
        return mapa, pos
    raise ErrorCBOR("tipo mayor %d no admitido" % mayor)


# --------------------------------------------------------------------------
# Líneas del shell de OpenThread (cli_coap.cpp)
# --------------------------------------------------------------------------

_ANSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]|\x1b[@-Z\\-_]")
_CONTROL = re.compile(r"[\x00-\x1f\x7f]")
_PROMPT = re.compile(r"uart:~\$ ?")
_RESPUESTA = re.compile(
    r"coap response from ([0-9A-Fa-f:.]+)(?: OBS=(\d+))?(?: with payload: ([0-9A-Fa-f]*))?\s*$")
_ERROR = re.compile(r"coap receive response error (-?\d+)(?::\s*(.*))?$")


class Respuesta:
    """`coap response from <ipv6>[ OBS=<n>][ with payload: <hex>]`."""

    def __init__(self, direccion, obs, carga):
        self.direccion = direccion      # ipaddress.IPv6Address
        self.obs = obs                  # int o None
        self.carga = carga              # bytes

    def __repr__(self):
        return "Respuesta(%s, obs=%r, carga=%s)" % (self.direccion, self.obs, self.carga.hex())


class ErrorRespuesta:
    """`coap receive response error <n>: <texto>` (no trae dirección)."""

    def __init__(self, codigo, texto):
        self.codigo = codigo
        self.texto = texto

    def __repr__(self):
        return "ErrorRespuesta(%d, %r)" % (self.codigo, self.texto)


def limpiar_linea(linea: str) -> str:
    """Quita secuencias ANSI, caracteres de control y prompts del shell."""
    linea = _ANSI.sub("", linea)
    linea = _CONTROL.sub("", linea)
    linea = _PROMPT.sub("", linea)
    return linea.strip()


def analizar_linea(linea: str):
    """Devuelve Respuesta, ErrorRespuesta o None (eco, prompt, log, ruido)."""
    limpia = limpiar_linea(linea)
    m = _RESPUESTA.search(limpia)
    if m:
        try:
            direccion = ipaddress.IPv6Address(m.group(1))
            carga = bytes.fromhex(m.group(3) or "")
        except ValueError:
            return None
        obs = int(m.group(2)) if m.group(2) is not None else None
        return Respuesta(direccion, obs, carga)
    m = _ERROR.search(limpia)
    if m:
        return ErrorRespuesta(int(m.group(1)), (m.group(2) or "").strip())
    return None


def es_sin_lectura(carga: bytes) -> bool:
    """La CLI no imprime el código CoAP: un 5.03 se reconoce por su texto."""
    try:
        return carga.decode("ascii").strip() == CARGA_SIN_LECTURA
    except UnicodeDecodeError:
        return False


def _es_numero(x) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def clasificar_lectura(mapa) -> tuple[int, int | None, int | None]:
    """{"t","h"[,"s"]} -> (estado, temp_c, hr_c).

    Estado 4 si "s": 1 (simulada), 3 si t ∉ [-40, 85] o h ∉ [0, 100], si no 0.
    Los valores se incluyen salvo que no quepan en el formato de la trama
    (temp ±999,99 °C, hr 0..100,00 %), en cuyo caso ambos van vacíos.
    Lanza ValueError si falta "t" o "h" o no son números.
    """
    if not isinstance(mapa, dict):
        raise ValueError("la carga no es un mapa CBOR")
    t, h = mapa.get("t"), mapa.get("h")
    if not _es_numero(t) or not _es_numero(h):
        raise ValueError("faltan \"t\" o \"h\" numéricos")
    s = mapa.get("s")
    simulada = _es_numero(s) and s == 1
    finitos = math.isfinite(t) and math.isfinite(h)
    en_rango = finitos and T_MIN <= t <= T_MAX and H_MIN <= h <= H_MAX
    estado = NOD_SIMULADA if simulada else (NOD_VALIDA if en_rango else NOD_FUERA_RANGO)
    try:
        temp_c, hr_c = centesimas(t), centesimas(h)
        campo_temp(temp_c)
        campo_hr(hr_c)
    except ValueError:
        temp_c = hr_c = None
    return estado, temp_c, hr_c


def regla_ventilador(actual: int, hr_c: int) -> int:
    """Histéresis: 1 si hr > 80,00 %, 0 si hr < 77,00 %, si no se mantiene."""
    if hr_c > HR_ENCENDER:
        return 1
    if hr_c < HR_APAGAR:
        return 0
    return actual


# --------------------------------------------------------------------------
# Lógica del puente (sin E/S: reloj, envío y emisión inyectados)
# --------------------------------------------------------------------------

class _Solicitud:
    """Solicitud CoAP CON en curso dentro de la CLI de OT (FIFO por envío)."""

    def __init__(self, tipo: str, t: float, v: int | None = None):
        self.tipo = tipo    # "obs" (gabinete) o "put" (ventilador)
        self.t = t
        self.v = v


class Puente:
    """Máquina de estados del puente.

    enviar(cmd): manda una línea al shell del coordinador (sin fin de línea).
    emitir(trama): publica una trama completa (con \\r\\n).
    registrar(texto): bitácora de eventos.
    Todos los tiempos son segundos de un reloj monotónico pasado por argumento.
    """

    def __init__(self, gabinete, ventilador, enviar, emitir, registrar=None,
                 t_caido=60.0, t_reobservar=10.0, t_reafirmar=30.0, t_put=10.0,
                 t_intercambio=120.0):
        self.gabinete = ipaddress.IPv6Address(gabinete)
        self.ventilador = ipaddress.IPv6Address(ventilador)
        self._enviar = enviar
        self._emitir = emitir
        self._registrar = registrar or (lambda _texto: None)
        self.t_caido = t_caido
        self.t_reobservar = t_reobservar
        self.t_reafirmar = t_reafirmar
        self.t_put = t_put
        # Vida máxima de un intercambio CON en OT (2 s·1,5·(2^5−1) ≈ 93 s)
        self.t_intercambio = t_intercambio

        self.conectado = False
        self.seq = 0
        self.ultima_gab = 0.0          # última respuesta del gabinete
        self.caido = False             # ya se emitió estado 5
        self.observacion_ok = False    # hay una observación con OBS vigente
        self.respondio = False         # el gabinete respondió desde la conexión
        self.ultimo_observe = 0.0
        self.deseado = 0               # estado ordenado del ventilador
        self.put_pendiente = None      # _Solicitud del PUT en espera
        self.ultimo_put = 0.0
        self.ultimo_v_enviado = None
        self.pendientes = deque()      # solicitudes en curso en la CLI de OT

    # -- ciclo de vida ------------------------------------------------------

    def al_conectar(self, ahora: float) -> None:
        self.conectado = True
        self.pendientes.clear()
        self.put_pendiente = None
        self.ultima_gab = ahora
        self.observacion_ok = False
        self.respondio = False
        self._registrar("conectado: coap start, observe del gabinete y ventilador=%d" % self.deseado)
        self._enviar("ot coap start")
        self._observar(ahora)
        self._put(ahora)

    def al_desconectar(self, ahora: float) -> None:
        if self.put_pendiente is not None:
            self._registrar("puerto perdido con un PUT al ventilador en curso (v=%d)" % self.put_pendiente.v)
        self.conectado = False
        self.put_pendiente = None
        self.pendientes.clear()

    # -- entradas -----------------------------------------------------------

    def procesar_linea(self, linea: str, ahora: float) -> None:
        ev = analizar_linea(linea)
        if isinstance(ev, Respuesta):
            if ev.direccion == self.gabinete:
                self._respuesta_gabinete(ev, ahora)
            elif ev.direccion == self.ventilador:
                self._respuesta_ventilador(ev, ahora)
            else:
                self._registrar("respuesta de una dirección desconocida: %s" % ev.direccion)
        elif isinstance(ev, ErrorRespuesta):
            self._error(ev, ahora)

    def tick(self, ahora: float) -> None:
        if not self.conectado:
            return
        while self.pendientes and ahora - self.pendientes[0].t >= self.t_intercambio:
            vieja = self.pendientes.popleft()
            if vieja is self.put_pendiente:
                self.put_pendiente = None
        if self.put_pendiente is not None and ahora - self.put_pendiente.t >= self.t_put:
            v = self.put_pendiente.v
            self.put_pendiente = None    # sigue en `pendientes` hasta su error
            self._registrar("el ventilador no respondió en %g s (v=%d)" % (self.t_put, v))
            self._emitir(trama_act(v, 1))
        if not self.caido and ahora - self.ultima_gab >= self.t_caido:
            self.caido = True
            self.observacion_ok = False
            self._registrar("gabinete caído: %g s sin notificaciones" % self.t_caido)
            self._emitir(trama_nod(self.seq, NOD_CAIDO))
        if not self.observacion_ok and ahora - self.ultimo_observe >= self.t_reobservar:
            if not self.respondio:
                self._enviar("ot coap start")
            self._observar(ahora)
        self._quizas_put(ahora)

    # -- gabinete -----------------------------------------------------------

    def _observar(self, ahora: float) -> None:
        self.ultimo_observe = ahora
        self.pendientes.append(_Solicitud("obs", ahora))
        self._enviar("ot coap observe %s env/air" % self.gabinete)

    def _respuesta_gabinete(self, ev: Respuesta, ahora: float) -> None:
        self.ultima_gab = ahora
        self.respondio = True
        if self.caido:
            self.caido = False
            self._registrar("gabinete recuperado")
        self._sacar("obs")
        if es_sin_lectura(ev.carga):
            if self.observacion_ok:
                self.ultimo_observe = ahora    # primer reintento en t_reobservar
                self._registrar("gabinete sin lecturas (5.03): se reintenta observe cada %g s"
                                % self.t_reobservar)
            self.observacion_ok = False
            self._emitir(trama_nod(self.seq, NOD_SIN_LECTURA))
            return
        try:
            estado, temp_c, hr_c = clasificar_lectura(decodificar_cbor(ev.carga))
        except ValueError as e:
            self._registrar("carga del gabinete no válida (%s): %s" % (e, ev.carga.hex()))
            return
        if ev.obs is not None:
            self.seq = ev.obs % SEQ_MOD
            self.observacion_ok = True
        else:
            self.observacion_ok = False    # respuesta sin Observe: no habrá notificaciones
        self._emitir(trama_nod(self.seq, estado, temp_c, hr_c))
        if estado == NOD_VALIDA:
            nuevo = regla_ventilador(self.deseado, hr_c)
            if nuevo != self.deseado:
                self._registrar("ventilador -> %d (hr %s %%)" % (nuevo, campo_hr(hr_c)))
                self.deseado = nuevo
                self._quizas_put(ahora)

    # -- ventilador ---------------------------------------------------------

    def _put(self, ahora: float) -> None:
        s = _Solicitud("put", ahora, self.deseado)
        self.pendientes.append(s)
        self.put_pendiente = s
        self.ultimo_put = ahora
        self.ultimo_v_enviado = self.deseado
        self._enviar("ot coap put %s act/fan con %d" % (self.ventilador, self.deseado))

    def _quizas_put(self, ahora: float) -> None:
        if not self.conectado or self.put_pendiente is not None:
            return
        if self.deseado != self.ultimo_v_enviado or ahora - self.ultimo_put >= self.t_reafirmar:
            self._put(ahora)

    def _respuesta_ventilador(self, ev: Respuesta, ahora: float) -> None:
        s = self._sacar("put")
        actual = s is not None and s is self.put_pendiente
        try:
            mapa = decodificar_cbor(ev.carga)
            v = mapa["v"] if isinstance(mapa, dict) else None
            if isinstance(v, bool):
                v = int(v)
            if v not in (0, 1):
                raise ValueError("sin \"v\" 0|1")
        except (ValueError, KeyError) as e:
            self._registrar("respuesta del ventilador no válida (%s): %s" % (e, ev.carga.hex()))
            if actual:
                self.put_pendiente = None
                self._emitir(trama_act(s.v, 1))
            return
        if actual:
            self.put_pendiente = None
        else:
            self._registrar("respuesta tardía del ventilador (v=%d)" % v)
        self._emitir(trama_act(v, 0))
        self._quizas_put(ahora)

    # -- errores ------------------------------------------------------------

    def _error(self, ev: ErrorRespuesta, ahora: float) -> None:
        # La línea no trae dirección: corresponde a la solicitud más antigua en curso.
        s = self.pendientes.popleft() if self.pendientes else None
        if s is None:
            self._registrar("error CoAP sin solicitud en curso: %d %s" % (ev.codigo, ev.texto))
        elif s is self.put_pendiente:
            self.put_pendiente = None
            self._registrar("error CoAP del PUT al ventilador (v=%d): %d %s" % (s.v, ev.codigo, ev.texto))
            self._emitir(trama_act(s.v, 1))
            self._quizas_put(ahora)
        elif s.tipo == "obs":
            self._registrar("error CoAP del observe al gabinete: %d %s" % (ev.codigo, ev.texto))
        else:
            self._registrar("error CoAP de un PUT ya vencido (v=%d): %d %s" % (s.v, ev.codigo, ev.texto))

    def _sacar(self, tipo: str):
        for s in self.pendientes:
            if s.tipo == tipo:
                self.pendientes.remove(s)
                return s
        return None


# --------------------------------------------------------------------------
# Salidas: stdout, archivo de evidencia (--salida) y FIFO (--fifo)
# --------------------------------------------------------------------------

def _marca() -> str:
    return datetime.now().astimezone().isoformat(timespec="milliseconds")


class SalidaFifo:
    """Escritor no bloqueante a una FIFO: sin lector descarta y reintenta abrir."""

    def __init__(self, ruta: str, registrar, reintento: float = 2.0, reloj=time.monotonic):
        self.ruta = ruta
        self._registrar = registrar
        self.reintento = reintento
        self._reloj = reloj
        self.fd = None
        self._proximo = 0.0
        self._aviso = None
        self.descartadas = 0

    def _avisar(self, texto: str) -> None:
        if texto != self._aviso:          # una línea por cambio de situación
            self._aviso = texto
            self._registrar(texto)

    def _abrir(self) -> None:
        try:
            if not os.path.lexists(self.ruta):
                os.mkfifo(self.ruta, 0o660)
            if not stat.S_ISFIFO(os.stat(self.ruta).st_mode):
                self._avisar("FIFO %s: la ruta existe y no es una FIFO" % self.ruta)
                return
            self.fd = os.open(self.ruta, os.O_WRONLY | os.O_NONBLOCK | os.O_CLOEXEC)
            self._avisar("FIFO %s: abierta" % self.ruta)
        except OSError as e:
            if e.errno == errno.ENXIO:
                self._avisar("FIFO %s: sin lector, se descartan tramas" % self.ruta)
            else:
                self._avisar("FIFO %s: %s" % (self.ruta, e.strerror or e))

    def escribir(self, datos: bytes) -> bool:
        if self.fd is None:
            ahora = self._reloj()
            if ahora < self._proximo:
                self.descartadas += 1
                return False
            self._abrir()
            if self.fd is None:
                self._proximo = ahora + self.reintento
                self.descartadas += 1
                return False
        try:
            os.write(self.fd, datos)    # < PIPE_BUF: escritura atómica
            return True
        except BlockingIOError:
            self._avisar("FIFO %s: llena, se descartan tramas" % self.ruta)
        except OSError as e:
            self._avisar("FIFO %s: lector cerrado (%s)" % (self.ruta, e.strerror or e))
            self.cerrar()
            self._proximo = self._reloj() + self.reintento
        self.descartadas += 1
        return False

    def cerrar(self) -> None:
        if self.fd is not None:
            try:
                os.close(self.fd)
            except OSError:
                pass
            self.fd = None


class Salidas:
    def __init__(self, ruta_salida=None, ruta_fifo=None, stdout=None, stderr=None):
        self._stdout = stdout if stdout is not None else sys.stdout
        self._stderr = stderr if stderr is not None else sys.stderr
        self._archivo = open(ruta_salida, "a", encoding="utf-8") if ruta_salida else None
        self._fifo = SalidaFifo(ruta_fifo, self.evento) if ruta_fifo else None
        self._lock = threading.Lock()

    def _archivar(self, linea: str) -> None:
        if self._archivo is not None:
            self._archivo.write(linea + "\n")
            self._archivo.flush()

    def trama(self, trama: str) -> None:
        with self._lock:
            try:
                self._stdout.write(trama)
                self._stdout.flush()
            except (BrokenPipeError, ValueError):
                pass
            self._archivar("%s TRAMA %s" % (_marca(), trama.rstrip("\r\n")))
            if self._fifo is not None:
                self._fifo.escribir(trama.encode("ascii"))

    def evento(self, texto: str) -> None:
        linea = "%s EVENTO %s" % (_marca(), texto)
        try:
            self._stderr.write(linea + "\n")
            self._stderr.flush()
        except (BrokenPipeError, ValueError):
            pass
        self._archivar(linea)

    def cerrar(self) -> None:
        if self._fifo is not None:
            self._fifo.cerrar()
        if self._archivo is not None:
            self._archivo.close()
            self._archivo = None


# --------------------------------------------------------------------------
# Enlace serie (pyserial se importa solo aquí)
# --------------------------------------------------------------------------

class Enlace:
    """Puerto serie del coordinador: apertura sin reiniciar el chip, cola de
    comandos espaciados (el búfer de entrada del shell es pequeño) y
    reconexión cada `espera_reconexion` s."""

    def __init__(self, puerto: str, registrar, reloj=time.monotonic, retardo_inicio=2.0,
                 espera_reconexion=2.0, intervalo_cmd=0.3, detallado=False):
        self.puerto = puerto
        self._registrar = registrar
        self._reloj = reloj
        self.retardo_inicio = retardo_inicio
        self.espera_reconexion = espera_reconexion
        self.intervalo_cmd = intervalo_cmd
        self.detallado = detallado
        self._cola = deque()

    def enviar(self, comando: str) -> None:
        self._cola.append(comando)

    def _abrir(self, serial, reiniciar=False):
        ser = serial.Serial()            # sin abrir: DTR/RTS se fijan antes de open()
        ser.port = self.puerto
        ser.baudrate = 115200
        ser.bytesize = serial.EIGHTBITS
        ser.parity = serial.PARITY_NONE
        ser.stopbits = serial.STOPBITS_ONE
        ser.timeout = 0.1
        ser.write_timeout = 2.0
        # En el USB-Serial-JTAG, DTR=0 con RTS=1 reinicia el chip. Linux sube
        # ambas líneas al abrir y pyserial aplica DTR antes que RTS: se abre con
        # DTR alto y RTS bajo, y DTR baja después, sin pasar nunca por 0/1.
        # Con reiniciar=True se abre con las dos en bajo: el paso transitorio por
        # DTR=0/RTS=1 reinicia el chip (rescate de un shell mudo).
        ser.dtr = not reiniciar
        ser.rts = False
        ser.open()
        if reiniciar:
            return ser
        try:
            ser.dtr = False
        except OSError as e:     # un pty no tiene líneas de módem (como en pyserial)
            if e.errno not in (errno.EINVAL, errno.ENOTTY):
                raise
        return ser

    def correr(self, puente: Puente, detener: threading.Event) -> None:
        import serial  # import diferido: la lógica y sus pruebas no lo necesitan

        self._correr_con(serial, puente, detener)

    def _correr_con(self, serial, puente: Puente, detener: threading.Event) -> None:
        aviso_fallo = None
        reiniciar = False
        while not detener.is_set():
            try:
                ser = self._abrir(serial, reiniciar)
            except (serial.SerialException, OSError, ValueError) as e:
                if str(e) != aviso_fallo:
                    aviso_fallo = str(e)
                    self._registrar("no se puede abrir %s (%s); reintento cada %g s"
                                    % (self.puerto, e, self.espera_reconexion))
                detener.wait(self.espera_reconexion)
                continue
            aviso_fallo = None
            if reiniciar:
                self._registrar("puerto %s abierto reiniciando el coordinador" % self.puerto)
            else:
                self._registrar("puerto %s abierto" % self.puerto)
            # Tras un reinicio, esperar el arranque (CONFIG_BOOT_DELAY=1500 y Thread)
            retardo = self.retardo_inicio + (4.0 if reiniciar else 0.0)
            reiniciar = False
            self._cola.clear()
            abierto = self._reloj()
            conectado = False
            ultimo_cmd = -1e9
            buf = bytearray()
            try:
                while not detener.is_set():
                    ahora = self._reloj()
                    if not conectado and ahora - abierto >= retardo:
                        puente.al_conectar(ahora)
                        conectado = True
                    if self._cola and ahora - ultimo_cmd >= self.intervalo_cmd:
                        cmd = self._cola.popleft()
                        if self.detallado:
                            self._registrar(">> " + cmd)
                        ser.write((cmd + "\r\n").encode("ascii"))
                        ultimo_cmd = ahora
                    datos = ser.read(ser.in_waiting or 1)
                    if datos:
                        buf += datos
                        while True:
                            i = buf.find(b"\n")
                            if i < 0:
                                break
                            linea = buf[:i].decode("utf-8", "replace")
                            del buf[:i + 1]
                            if self.detallado and linea.strip():
                                self._registrar("<< " + limpiar_linea(linea))
                            puente.procesar_linea(linea, self._reloj())
                        if len(buf) > 4096:
                            buf.clear()
                    if conectado:
                        puente.tick(self._reloj())
            except serial.SerialTimeoutException:
                # El shell no lee: el chip arrancó sin host y quedó mudo
                self._registrar("el coordinador no responde en %s; se reinicia al reabrir"
                                % self.puerto)
                reiniciar = True
            except (serial.SerialException, OSError) as e:
                self._registrar("puerto %s perdido (%s)" % (self.puerto, e))
            finally:
                try:
                    ser.close()
                except (serial.SerialException, OSError):
                    pass
                if conectado:
                    puente.al_desconectar(self._reloj())
            detener.wait(self.espera_reconexion)


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------

def _ipv6(texto: str) -> str:
    try:
        return str(ipaddress.IPv6Address(texto))
    except ValueError:
        raise argparse.ArgumentTypeError("no es una dirección IPv6 válida: %r" % texto)


def construir_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="puente_iot.py",
        description="Puente entre el coordinador Thread (ESP32-C6 #1, shell OpenThread por USB) "
                    "y envmond: observa env/air del gabinete 2, emite tramas NOD y decide el "
                    "ventilador (enciende con HR > 80 %, apaga con HR < 77 %), cuya "
                    "confirmación sale como trama ACT.")
    p.add_argument("--puerto", required=True, help="puerto USB del coordinador, p. ej. /dev/ttyACM0")
    p.add_argument("--gabinete", required=True, type=_ipv6, help="ML-EID del C6 #2 (gabinete 2)")
    p.add_argument("--ventilador", required=True, type=_ipv6, help="ML-EID del C6 #3 (ventilador)")
    p.add_argument("--salida", help="archivo de evidencia: añade cada trama y cada evento con fecha y hora")
    p.add_argument("--fifo", help="FIFO donde escribir también las tramas, p. ej. /run/envmon/nodos "
                                  "(sin lector se descartan y se reintenta abrir)")
    p.add_argument("-v", "--detallado", action="store_true",
                   help="registra los comandos enviados y las líneas recibidas del coordinador")
    return p


def main(argv=None) -> int:
    args = construir_parser().parse_args(argv)
    try:
        import serial  # noqa: F401  (comprobación temprana)
    except ImportError:
        print("puente_iot: falta pyserial (en Debian: sudo apt install python3-serial)", file=sys.stderr)
        return 2
    try:
        salidas = Salidas(args.salida, args.fifo)
    except OSError as e:
        print("puente_iot: no se puede abrir %s: %s" % (args.salida, e.strerror), file=sys.stderr)
        return 2
    detener = threading.Event()

    def _senal(signum, _frame):
        salidas.evento("señal %s: cerrando" % signal.Signals(signum).name)
        detener.set()

    signal.signal(signal.SIGINT, _senal)
    signal.signal(signal.SIGTERM, _senal)

    enlace = Enlace(args.puerto, salidas.evento, detallado=args.detallado)
    puente = Puente(args.gabinete, args.ventilador, enviar=enlace.enviar,
                    emitir=salidas.trama, registrar=salidas.evento)
    salidas.evento("inicio: puerto %s, gabinete %s, ventilador %s"
                   % (args.puerto, args.gabinete, args.ventilador))
    try:
        enlace.correr(puente, detener)
    finally:
        salidas.evento("fin")
        salidas.cerrar()
    return 0


if __name__ == "__main__":
    sys.exit(main())

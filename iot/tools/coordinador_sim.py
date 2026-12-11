#!/usr/bin/env python3
"""Coordinador Thread simulado sobre un pty, para probar puente_iot.py sin placas.

Imita el shell de OpenThread del ESP32-C6 #1 (Zephyr, `uart:~$ `): hace eco de
los comandos con secuencias ANSI, responde `ot coap start`, `ot coap observe` y
`ot coap put`, y genera las mismas líneas que cli_coap.cpp:

    coap response from <ipv6>[ OBS=<n>] with payload: <hex>
    coap receive response error <n>: <texto>

Gabinete simulado: notificaciones CBOR {"t", "h"[, "s": 1]} cada --periodo s
según --guion (la última lectura se mantiene). Ventilador simulado: responde
CBOR {"v": v} a cada PUT.

Fallas (también por la entrada estándar, una por línea, mientras corre):
    callar | hablar          el gabinete deja de responder (pierde sus
                             observadores, como al reiniciarse) / vuelve
    sin_lectura | con_lectura el gabinete responde 5.03 "no fresh reading"
    mudo | responde          el ventilador no responde a los PUT / vuelve
    simulada on|off          lecturas marcadas con "s": 1
    lectura <T> <H>          fija la lectura actual
    estado                   muestra el estado del simulador

Uso:
    python3 iot/tools/coordinador_sim.py [--guion 24.5/45,24.5/52] [--periodo 5]
    # imprime la ruta del pty, p. ej. /dev/pts/7; luego:
    python3 iot/tools/puente_iot.py --puerto /dev/pts/7 --gabinete fd00::2 --ventilador fd00::3
"""
from __future__ import annotations

import argparse
import ipaddress
import math
import os
import select
import struct
import sys
import threading
import time
import tty

PROMPT = "\x1b[1;32muart:~$ \x1b[m"
TEXTO_503 = b"no fresh reading"


# -- CBOR mínimo para las cargas simuladas ----------------------------------

def _cabecera(mayor: int, n: int) -> bytes:
    if n < 24:
        return bytes([mayor << 5 | n])
    for info, largo in ((24, 1), (25, 2), (26, 4), (27, 8)):
        if n < 1 << (8 * largo):
            return bytes([mayor << 5 | info]) + n.to_bytes(largo, "big")
    raise ValueError("entero demasiado grande")


def codificar_cbor(valor) -> bytes:
    """Mapas con claves de texto, textos, enteros ≥ 0 y flotantes (16/32/64)."""
    if isinstance(valor, bool):
        return b"\xf5" if valor else b"\xf4"
    if isinstance(valor, int) and valor >= 0:
        return _cabecera(0, valor)
    if isinstance(valor, float):
        for fmt, ib in ((">e", 0xF9), (">f", 0xFA)):
            try:
                b = struct.pack(fmt, valor)
            except (OverflowError, struct.error):
                continue
            if struct.unpack(fmt, b)[0] == valor or (math.isnan(valor)):
                return bytes([ib]) + b
        return b"\xfb" + struct.pack(">d", valor)
    if isinstance(valor, str):
        b = valor.encode("utf-8")
        return _cabecera(3, len(b)) + b
    if isinstance(valor, dict):
        return _cabecera(5, len(valor)) + b"".join(
            codificar_cbor(k) + codificar_cbor(v) for k, v in valor.items())
    raise TypeError("tipo no admitido: %r" % type(valor))


def carga_lectura(t: float, h: float, simulada: bool = False) -> bytes:
    """Lectura del gabinete en float32 (como un `float` de C)."""
    t32 = struct.unpack(">f", struct.pack(">f", t))[0]
    h32 = struct.unpack(">f", struct.pack(">f", h))[0]
    mapa = {"t": t32, "h": h32}
    if simulada:
        mapa["s"] = 1
    return codificar_cbor(mapa)


def leer_guion(texto: str):
    pasos = []
    for paso in texto.split(","):
        t, h = paso.split("/")
        pasos.append((float(t), float(h)))
    if not pasos:
        raise ValueError("guion vacío")
    return pasos


# -- Simulador (sin E/S; reloj pasado por argumento) ------------------------

class CoordinadorSim:
    def __init__(self, gabinete="fd00::2", ventilador="fd00::3", guion=((24.5, 45.0),),
                 periodo=5.0, simulada=False, t_error=45.0, demora=0.02):
        self.gabinete = ipaddress.IPv6Address(gabinete)
        self.ventilador = ipaddress.IPv6Address(ventilador)
        self.guion = list(guion)
        self.periodo = periodo
        self.t_error = t_error        # tras cuánto la CLI informa un CON sin respuesta
        self.demora = demora          # latencia de una respuesta
        # fallas
        self.callado = False
        self.sin_lectura = False
        self.ventilador_mudo = False
        self.simulada = simulada
        # estado
        self.coap = False
        self.observando = False
        self.obs = 0
        self.paso = 0
        self.ultima_notif = 0.0
        self.led = 0
        self.lectura_fija = None
        self.agenda = []              # [(t, línea)]
        self._lock = threading.Lock()

    def lectura(self):
        if self.lectura_fija is not None:
            return self.lectura_fija
        return self.guion[min(self.paso, len(self.guion) - 1)]

    def _respuesta(self, direccion, carga: bytes, obs=None) -> str:
        texto = "coap response from %s" % direccion.exploded   # forma larga, como OT
        if obs is not None:
            texto += " OBS=%d" % obs
        if carga:
            texto += " with payload: " + carga.hex()
        return texto

    def _programar(self, t: float, linea: str) -> None:
        self.agenda.append((t, linea))

    def _notificacion(self, ahora: float, demora: float) -> None:
        if self.sin_lectura:
            # Como el firmware: la observación termina con un 5.03 de texto
            self.observando = False
            self._programar(ahora + demora, self._respuesta(self.gabinete, TEXTO_503))
            return
        self.obs += 1
        t, h = self.lectura()
        self._programar(ahora + demora,
                        self._respuesta(self.gabinete, carga_lectura(t, h, self.simulada), self.obs))

    def comando(self, linea: str, ahora: float):
        """Procesa una línea recibida; devuelve el texto a escribir en el pty."""
        with self._lock:
            salida = [linea, "\r\n"]                 # eco del shell
            partes = linea.split()
            if partes[:1] == ["ot"]:
                salida.append(self._ot(partes[1:], ahora) + "\r\n")
            elif partes:
                salida.append("%s: command not found\r\n" % partes[0])
            salida.append(PROMPT)
            return "".join(salida)

    def _ot(self, args, ahora: float) -> str:
        if args[:2] == ["coap", "start"]:
            self.coap = True
            return "Done"
        if args[:2] == ["coap", "observe"] and len(args) >= 4:
            if not self.coap:
                return "Error 13: InvalidState"
            try:
                destino = ipaddress.IPv6Address(args[2])
            except ValueError:
                return "Error 7: InvalidArgs"
            if destino != self.gabinete or self.callado or args[3] != "env/air":
                self._programar(ahora + self.t_error, "coap receive response error 28: ResponseTimeout")
                return "Done"
            if not self.sin_lectura:
                self.observando = True
                self.ultima_notif = ahora
            self._notificacion(ahora, self.demora)
            return "Done"
        if args[:2] == ["coap", "put"] and len(args) >= 6:
            if not self.coap:
                return "Error 13: InvalidState"
            try:
                destino = ipaddress.IPv6Address(args[2])
            except ValueError:
                return "Error 7: InvalidArgs"
            if destino != self.ventilador or self.ventilador_mudo or args[3] != "act/fan" \
                    or args[5] not in ("0", "1"):
                self._programar(ahora + self.t_error, "coap receive response error 28: ResponseTimeout")
                return "Done"
            self.led = int(args[5])
            self._programar(ahora + self.demora,
                            self._respuesta(self.ventilador, codificar_cbor({"v": self.led})))
            return "Done"
        return "Error 35: InvalidCommand"

    def tick(self, ahora: float) -> str:
        with self._lock:
            if self.observando and not self.callado and ahora - self.ultima_notif >= self.periodo:
                self.ultima_notif = ahora
                if self.lectura_fija is None and self.paso < len(self.guion) - 1:
                    self.paso += 1
                if self.obs % 3 == 0:
                    self._programar(ahora, "\x1b[1;33m[00:00:%02d.000,000] <wrn> net_otPlat: ruido de prueba\x1b[0m"
                                    % (self.obs % 60))
                self._notificacion(ahora, 0.0)
            listas = sorted(x for x in self.agenda if x[0] <= ahora)
            self.agenda = [x for x in self.agenda if x[0] > ahora]
            # Como el shell de Zephyr: la línea asíncrona sale tras el prompt
            return "".join(linea + "\r\n" + PROMPT for _t, linea in listas)

    def control(self, orden: str) -> str:
        """Órdenes de falla por la entrada estándar."""
        with self._lock:
            p = orden.split()
            if not p:
                return ""
            c = p[0]
            if c == "callar":
                self.callado = True
                self.observando = False     # como un reinicio: pierde sus observadores
            elif c == "hablar":
                self.callado = False
            elif c == "sin_lectura":
                self.sin_lectura = True
            elif c == "con_lectura":
                self.sin_lectura = False
            elif c == "mudo":
                self.ventilador_mudo = True
            elif c == "responde":
                self.ventilador_mudo = False
            elif c == "simulada" and len(p) == 2:
                self.simulada = p[1] == "on"
            elif c == "lectura" and len(p) == 3:
                self.lectura_fija = (float(p[1]), float(p[2]))
            elif c != "estado":
                return "orden desconocida: %s" % orden
            return ("callado=%s sin_lectura=%s mudo=%s simulada=%s observando=%s lectura=%s led=%d"
                    % (self.callado, self.sin_lectura, self.ventilador_mudo, self.simulada,
                       self.observando, self.lectura(), self.led))


def abrir_pty():
    """Crea el pty en modo crudo; devuelve (fd maestro, fd esclavo, ruta)."""
    maestro, esclavo = os.openpty()
    tty.setraw(esclavo)       # sin eco ni traducción de fin de línea
    return maestro, esclavo, os.ttyname(esclavo)


def correr(sim: CoordinadorSim, maestro: int, detener: threading.Event, entrada=None,
           reloj=time.monotonic, informar=None) -> None:
    """Bucle de E/S: comandos por el pty y órdenes de falla por `entrada`."""
    buf = bytearray()
    fds = [maestro] + ([entrada] if entrada is not None else [])
    while not detener.is_set():
        listos, _, _ = select.select(fds, [], [], 0.02)
        if maestro in listos:
            try:
                datos = os.read(maestro, 1024)
            except OSError:
                datos = b""
            buf += datos
            while True:
                fin = [i for i in (buf.find(b"\r"), buf.find(b"\n")) if i >= 0]
                if not fin:
                    break
                i = min(fin)
                linea = buf[:i].decode("ascii", "replace").strip()
                del buf[:i + 1]
                if linea:
                    os.write(maestro, sim.comando(linea, reloj()).encode())
        if entrada is not None and entrada in listos:
            orden = os.read(entrada, 1024).decode(errors="replace")
            if not orden:
                fds.remove(entrada)
                entrada = None
            elif informar is not None:
                for o in orden.splitlines():
                    informar(sim.control(o))
        salida = sim.tick(reloj())
        if salida:
            os.write(maestro, salida.encode())


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description="Coordinador Thread simulado (shell OpenThread) sobre un pty.")
    p.add_argument("--gabinete", default="fd00::2", help="dirección simulada del gabinete 2")
    p.add_argument("--ventilador", default="fd00::3", help="dirección simulada del ventilador")
    p.add_argument("--guion", default="24.5/45,24.6/48,24.7/51,24.7/49,24.6/46",
                   help="lecturas T/HR separadas por comas, una por notificación")
    p.add_argument("--periodo", type=float, default=5.0, help="segundos entre notificaciones")
    p.add_argument("--simulada", action="store_true", help="lecturas con \"s\": 1")
    p.add_argument("--callado", action="store_true", help="el gabinete arranca sin responder")
    p.add_argument("--sin-lectura", action="store_true", help="el gabinete arranca respondiendo 5.03")
    p.add_argument("--ventilador-mudo", action="store_true", help="el ventilador arranca sin responder")
    p.add_argument("--t-error", type=float, default=45.0,
                   help="segundos hasta 'coap receive response error' de un CON sin respuesta")
    a = p.parse_args(argv)
    sim = CoordinadorSim(a.gabinete, a.ventilador, leer_guion(a.guion), a.periodo, a.simulada, a.t_error)
    sim.callado, sim.sin_lectura, sim.ventilador_mudo = a.callado, a.sin_lectura, a.ventilador_mudo
    maestro, _esclavo, ruta = abrir_pty()
    print(ruta, flush=True)
    print("órdenes: callar|hablar|sin_lectura|con_lectura|mudo|responde|simulada on|off|lectura T H|estado",
          file=sys.stderr, flush=True)
    detener = threading.Event()
    try:
        correr(sim, maestro, detener, entrada=sys.stdin.fileno(),
               informar=lambda t: print(t, file=sys.stderr, flush=True))
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())

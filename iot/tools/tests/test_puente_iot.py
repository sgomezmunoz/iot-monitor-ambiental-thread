"""Pruebas de puente_iot.py (ejecutar desde la raíz del repositorio):

    python3 -m unittest discover -s iot/tools/tests -v
"""
import functools
import ipaddress
import os
import re
import shutil
import struct
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

import coordinador_sim  # noqa: E402
import puente_iot as p  # noqa: E402

GAB = "fd00:db8:0:0:1111:2222:3333:4444"
FAN = "fd00:db8::5555:6666:7777:8888"
PATRON_TRAMA = re.compile(r"^\$([^$*]+)\*([0-9A-F]{2})\r\n$")


def cs_ref(carga):
    return "%02X" % functools.reduce(lambda a, b: a ^ b, carga.encode(), 0)


def respuesta(direccion, carga=b"", obs=None):
    texto = "coap response from %s" % direccion
    if obs is not None:
        texto += " OBS=%d" % obs
    if carga:
        texto += " with payload: " + carga.hex()
    return texto


def lectura(t, h, s=None, f16=False):
    if f16:
        datos = b"\xa2\x61t\xf9" + struct.pack(">e", t) + b"\x61h\xf9" + struct.pack(">e", h)
        return datos
    mapa = {"t": float(t), "h": float(h)}
    if s is not None:
        mapa["s"] = s
    return coordinador_sim.codificar_cbor(mapa)


class Banco:
    """Puente con reloj manual, comandos y tramas capturados."""

    def __init__(self, conectar=True, **kw):
        self.cmds, self.tramas, self.eventos = [], [], []
        self.ahora = 1000.0
        self.puente = p.Puente(GAB, FAN, self.cmds.append, self.tramas.append, self.eventos.append, **kw)
        if conectar:
            self.puente.al_conectar(self.ahora)

    def linea(self, texto, dt=0.0):
        self.ahora += dt
        self.puente.procesar_linea(texto, self.ahora)

    def a(self, t):
        """Avanza el reloj hasta self.t0 + t y ejecuta tick."""
        self.ahora = t
        self.puente.tick(self.ahora)

    def puts(self):
        return [c for c in self.cmds if " coap put " in c]

    def observes(self):
        return [c for c in self.cmds if " coap observe " in c]

    def establecer(self, h=45.0, obs=1):
        """Confirma el PUT inicial y entrega una lectura válida."""
        self.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})))
        self.linea(respuesta(GAB, lectura(24.5, h), obs))


class TestTramas(unittest.TestCase):
    def test_checksum_vector_del_protocolo(self):
        self.assertEqual(p.formatear("ENV,00000042,+02450,05310,0"), "$ENV,00000042,+02450,05310,0*44\r\n")
        self.assertEqual(p.formatear("ENV,00000043,,,1"), "$ENV,00000043,,,1*6B\r\n")
        self.assertEqual(p.checksum("ENV,00000042,+02450,05310,0"), 0x44)

    def test_nod_valida(self):
        carga = "NOD,02,00000042,+02450,05310,0"
        self.assertEqual(p.trama_nod(42, 0, 2450, 5310), "$%s*%s\r\n" % (carga, cs_ref(carga)))

    def test_nod_temperatura_negativa(self):
        t = p.trama_nod(7, 0, p.centesimas(-5.0), p.centesimas(53.1))
        self.assertTrue(t.startswith("$NOD,02,00000007,-00500,05310,0*"))
        self.assertTrue(p.trama_nod(7, 0, p.centesimas(-0.005), 0).startswith("$NOD,02,00000007,-00001,00000,0*"))
        self.assertTrue(p.trama_nod(7, 0, 0, 0).startswith("$NOD,02,00000007,+00000,00000,0*"))

    def test_nod_campos_vacios_y_seq_modulo(self):
        self.assertEqual(p.trama_nod(100000042, 1), "$NOD,02,00000042,,,1*%s\r\n" % cs_ref("NOD,02,00000042,,,1"))
        self.assertEqual(p.trama_nod(5, 5), "$NOD,02,00000005,,,5*%s\r\n" % cs_ref("NOD,02,00000005,,,5"))

    def test_act(self):
        self.assertEqual(p.trama_act(1, 0), "$ACT,03,1,0*%s\r\n" % cs_ref("ACT,03,1,0"))
        self.assertEqual(p.trama_act(0, 1), "$ACT,03,0,1*%s\r\n" % cs_ref("ACT,03,0,1"))
        with self.assertRaises(ValueError):
            p.trama_act(2, 0)

    def test_limites_de_formato(self):
        self.assertEqual(p.campo_hr(10000), "10000")
        for malo in (lambda: p.campo_hr(10001), lambda: p.campo_hr(-1), lambda: p.campo_temp(100000),
                     lambda: p.formatear("A*B"), lambda: p.formatear("X" * 60), lambda: p.formatear("")):
            with self.assertRaises(ValueError):
                malo()
        self.assertLessEqual(len(p.trama_nod(99999999, 4, -99999, 10000)), p.LARGO_MAX)

    def test_redondeo_mitad_lejos_de_cero(self):
        self.assertEqual(p.centesimas(0.125), 13)
        self.assertEqual(p.centesimas(-0.125), -13)
        self.assertEqual(p.centesimas(0.625), 63)      # mitad-a-par daría 62
        self.assertEqual(p.centesimas(-0.625), -63)
        self.assertEqual(p.centesimas(53.09375), 5309)
        self.assertEqual(p.centesimas(100.0), 10000)


class TestCBOR(unittest.TestCase):
    def test_float16(self):
        datos = bytes.fromhex("a26174f94e206168f952a3")   # {"t": 24.5, "h": 53.09375}
        self.assertEqual(p.decodificar_cbor(datos), {"t": 24.5, "h": 53.09375})

    def test_float32_float64_uint_y_s(self):
        datos = b"\xa3\x61t\xfa" + struct.pack(">f", -5.25) + b"\x61h\xfb" + struct.pack(">d", 47.0) + b"\x61s\x01"
        self.assertEqual(p.decodificar_cbor(datos), {"t": -5.25, "h": 47.0, "s": 1})
        self.assertEqual(p.decodificar_cbor(b"\x18\x2a"), 42)
        self.assertEqual(p.decodificar_cbor(b"\x19\x01\x00"), 256)
        self.assertEqual(p.decodificar_cbor(b"\x1a\x00\x01\x00\x00"), 65536)
        self.assertEqual(p.decodificar_cbor(b"\xa1\x61v\x01"), {"v": 1})

    def test_errores(self):
        for malo in (b"", b"\xa2\x61t\xf9\x4e", b"\xbf\xff", b"\x5f", b"\x01\x02", b"\xf8\x20"):
            with self.assertRaises(p.ErrorCBOR):
                p.decodificar_cbor(malo)


class TestLineas(unittest.TestCase):
    def test_respuesta_con_ruido_ansi_y_prompt(self):
        linea = ("\x1b[1;32muart:~$ \x1b[m\x1b[2K\rcoap response from fd00:db8:0:0:1111:2222:3333:4444"
                 " OBS=7 with payload: A26174F94E206168F952A3\r")
        ev = p.analizar_linea(linea)
        self.assertIsInstance(ev, p.Respuesta)
        self.assertEqual(ev.direccion, ipaddress.IPv6Address(GAB))
        self.assertEqual(ev.obs, 7)
        self.assertEqual(p.decodificar_cbor(ev.carga), {"t": 24.5, "h": 53.09375})

    def test_respuesta_sin_obs_ni_carga(self):
        ev = p.analizar_linea("coap response from fd00::3")
        self.assertEqual((ev.direccion, ev.obs, ev.carga), (ipaddress.IPv6Address("fd00::3"), None, b""))

    def test_error(self):
        ev = p.analizar_linea("uart:~$ coap receive response error 28: ResponseTimeout\r")
        self.assertIsInstance(ev, p.ErrorRespuesta)
        self.assertEqual((ev.codigo, ev.texto), (28, "ResponseTimeout"))

    def test_ruido_ignorado(self):
        for linea in ("uart:~$ ot coap observe fd00::2 env/air", "uart:~$ ", "Done", "",
                      "\x1b[1;33m[00:00:03.000,000] <wrn> net_openthread: algo\x1b[0m",
                      "coap response from zz::1 with payload: a1", "coap response from fd00::2 with payload: abc"):
            self.assertIsNone(p.analizar_linea(linea), linea)

    def test_direccion_normalizada(self):
        b = Banco()
        b.linea(respuesta("FD00:0DB8:0000:0000:1111:2222:3333:4444", lectura(24.5, 45.0), 3))
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000003,+02450,04500,0*"))


class TestEstadosNOD(unittest.TestCase):
    def test_estado_0_con_float16(self):
        b = Banco()
        b.linea(respuesta(GAB, bytes.fromhex("a26174f94e206168f952a3"), 100000042))
        self.assertEqual(b.tramas[-1], p.trama_nod(42, 0, 2450, 5309))

    def test_estado_3_fuera_de_rango(self):
        b = Banco()
        b.linea(respuesta(GAB, lectura(90.0, 40.0), 1))
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000001,+09000,04000,3*"))
        b.linea(respuesta(GAB, lectura(-40.5, 40.0), 2))
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000002,-04050,04000,3*"))
        b.linea(respuesta(GAB, lectura(20.0, 101.0), 3))     # hr 10100 no cabe: vacíos
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000003,,,3*"))
        b.linea(respuesta(GAB, lectura(85.0, 100.0), 4))     # bordes incluidos: válida
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000004,+08500,10000,0*"))

    def test_estado_4_simulada(self):
        b = Banco()
        b.linea(respuesta(GAB, lectura(22.0, 60.0, s=1), 9))
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000009,+02200,06000,4*"))
        self.assertEqual(b.puts(), ["ot coap put %s act/fan con 0" % ipaddress.IPv6Address(FAN)])

    def test_estado_1_sin_lectura_reusa_seq_y_reintenta_observe(self):
        b = Banco()
        b.linea(respuesta(GAB, lectura(24.5, 45.0), 41))
        b.linea(respuesta(GAB, b"no fresh reading"), dt=1)
        self.assertEqual(b.tramas[-1], p.trama_nod(41, 1))
        n = len(b.observes())
        t0 = b.ahora
        b.a(t0 + 9.9)
        self.assertEqual(len(b.observes()), n)
        b.a(t0 + 10.0)
        self.assertEqual(len(b.observes()), n + 1)
        b.linea(respuesta(GAB, b"no fresh reading"))
        b.a(t0 + 19.9)
        self.assertEqual(len(b.observes()), n + 1)
        b.a(t0 + 20.0)
        self.assertEqual(len(b.observes()), n + 2)
        b.linea(respuesta(GAB, lectura(24.5, 45.0), 50))     # vuelven las notificaciones
        self.assertTrue(b.tramas[-1].startswith("$NOD,02,00000050,"))
        b.a(t0 + 45.0)
        self.assertEqual(len(b.observes()), n + 2)

    def test_estado_5_nodo_caido_a_los_60_s(self):
        b = Banco()
        t0 = b.ahora
        b.establecer(obs=12)
        b.a(t0 + 59.9)
        self.assertNotIn(p.trama_nod(12, 5), b.tramas)
        n_obs = len(b.observes())
        b.a(t0 + 60.0)
        self.assertEqual(b.tramas[-1], p.trama_nod(12, 5))
        self.assertEqual(len(b.observes()), n_obs + 1)       # reintento inmediato
        for k in range(1, 4):                                # y cada 10 s, sin repetir el 5
            b.a(t0 + 60.0 + 10 * k - 0.1)
            self.assertEqual(len(b.observes()), n_obs + k)
            b.a(t0 + 60.0 + 10 * k)
            self.assertEqual(len(b.observes()), n_obs + k + 1)
        self.assertEqual(b.tramas.count(p.trama_nod(12, 5)), 1)
        b.linea(respuesta(GAB, lectura(24.5, 45.0), 13))     # recuperación
        t1 = b.ahora
        b.a(t1 + 59.9)
        self.assertEqual(b.tramas.count(p.trama_nod(13, 5)), 0)
        b.a(t1 + 60.0)                                       # nueva pérdida: otro 5
        self.assertEqual(b.tramas[-1], p.trama_nod(13, 5))

    def test_notificacion_reinicia_el_plazo_de_caida(self):
        b = Banco()
        t0 = b.ahora
        b.establecer()
        b.ahora = t0 + 50
        b.linea(respuesta(GAB, lectura(24.5, 45.0), 2))
        b.a(t0 + 109.9)
        self.assertFalse(any(",5*" in t for t in b.tramas))
        b.a(t0 + 110.0)
        self.assertEqual(b.tramas[-1], p.trama_nod(2, 5))


class TestVentilador(unittest.TestCase):
    def test_regla_pura_con_bordes(self):
        self.assertEqual(p.regla_ventilador(0, 8000), 0)     # 80,00 exacto: sin cambio
        self.assertEqual(p.regla_ventilador(0, 8001), 1)
        self.assertEqual(p.regla_ventilador(1, 7700), 1)     # 77,00 exacto: sin cambio
        self.assertEqual(p.regla_ventilador(1, 7699), 0)
        self.assertEqual(p.regla_ventilador(1, 7800), 1)
        self.assertEqual(p.regla_ventilador(0, 7800), 0)

    def test_histeresis_por_el_puente(self):
        b = Banco()
        put = "ot coap put %s act/fan con %%d" % ipaddress.IPv6Address(FAN)
        self.assertEqual(b.puts(), [put % 0])                # estado inicial al conectar
        b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})))
        seq = iter(range(1, 100))

        def leer(h, s=None):
            b.linea(respuesta(GAB, lectura(24.5, h, s), next(seq)), dt=0.1)
            if b.puente.put_pendiente is not None:          # el nodo confirma
                b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": b.puente.put_pendiente.v})))

        for h, esperado in ((79.0, 1), (80.0, 1), (80.01, 2), (78.0, 2), (77.0, 2), (76.99, 3), (79.9, 3)):
            leer(h)
            self.assertEqual(len(b.puts()), esperado, h)
        self.assertEqual(b.puts(), [put % 0, put % 1, put % 0])
        leer(90.0, s=1)                                      # simulada: no decide
        b.linea(respuesta(GAB, lectura(24.5, 120.0), next(seq)))   # fuera de rango: no decide
        self.assertEqual(len(b.puts()), 3)

    def test_act_confirmacion(self):
        b = Banco()
        b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})))
        self.assertEqual(b.tramas, [p.trama_act(0, 0)])
        self.assertIsNone(b.puente.put_pendiente)

    def test_act_error_coap_con_put_en_curso(self):
        b = Banco()
        b.establecer(h=85.0)                                 # observe respondido, PUT 1 en curso
        self.assertEqual(b.puente.put_pendiente.v, 1)
        b.linea("coap receive response error 28: ResponseTimeout")
        self.assertEqual(b.tramas[-1], p.trama_act(1, 1))
        self.assertIsNone(b.puente.put_pendiente)

    def test_act_error_sin_respuesta_en_10_s_y_un_solo_put(self):
        b = Banco()
        t0 = b.ahora
        b.a(t0 + 9.9)
        self.assertEqual(b.tramas, [])
        b.linea(respuesta(GAB, lectura(24.5, 85.0), 1))      # cambia el deseado con PUT en curso
        self.assertEqual(len(b.puts()), 1)                   # solo un PUT a la vez
        b.a(t0 + 10.0)
        self.assertIn(p.trama_act(0, 1), b.tramas)
        self.assertEqual(b.puts()[-1].split()[-1], "1")      # sale el siguiente PUT
        # El error tardío del PUT vencido no se atribuye al PUT nuevo
        b.linea("coap receive response error 28: ResponseTimeout", dt=1)
        self.assertNotIn(p.trama_act(1, 1), b.tramas)
        self.assertIsNotNone(b.puente.put_pendiente)

    def test_reafirma_cada_30_s(self):
        b = Banco()
        t0 = b.ahora
        b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})), dt=0.5)
        b.a(t0 + 29.9)
        self.assertEqual(len(b.puts()), 1)
        b.a(t0 + 30.0)
        self.assertEqual(len(b.puts()), 2)
        self.assertEqual(b.puts()[-1].split()[-1], "0")
        b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})))
        b.a(t0 + 60.0)
        self.assertEqual(len(b.puts()), 3)

    def test_conexion_envia_start_observe_y_put(self):
        b = Banco()
        self.assertEqual(b.cmds, ["ot coap start",
                                  "ot coap observe %s env/air" % ipaddress.IPv6Address(GAB),
                                  "ot coap put %s act/fan con 0" % ipaddress.IPv6Address(FAN)])

    def test_observe_sin_respuesta_tras_conectar_se_reintenta(self):
        b = Banco()
        t0 = b.ahora
        b.linea(respuesta(FAN, coordinador_sim.codificar_cbor({"v": 0})))
        b.a(t0 + 10.0)
        self.assertEqual(b.cmds[-2:], ["ot coap start", "ot coap observe %s env/air" % ipaddress.IPv6Address(GAB)])


class TestFifo(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.dir)

    def test_sin_lector_descarta_y_con_lector_entrega(self):
        ruta = os.path.join(self.dir, "nodos")
        reloj = [0.0]
        eventos = []
        f = p.SalidaFifo(ruta, eventos.append, reintento=2.0, reloj=lambda: reloj[0])
        self.assertFalse(f.escribir(b"$A*41\r\n"))           # crea la FIFO, sin lector
        self.assertTrue(os.path.exists(ruta))
        lector = os.open(ruta, os.O_RDONLY | os.O_NONBLOCK)
        try:
            reloj[0] = 1.0
            self.assertFalse(f.escribir(b"x"))               # aún dentro del plazo de reintento
            reloj[0] = 2.5
            trama = p.trama_act(1, 0).encode()
            self.assertTrue(f.escribir(trama))
            self.assertEqual(os.read(lector, 100), trama)
        finally:
            os.close(lector)
        self.assertFalse(f.escribir(trama))                  # lector cerrado: no bloquea ni falla
        f.cerrar()
        self.assertEqual(f.descartadas, 3)


def _pty_disponible():
    try:
        m, s = os.openpty()
        os.close(m)
        os.close(s)
        return True
    except (OSError, AttributeError):
        return False


try:
    import serial  # noqa: F401
    HAY_SERIAL = True
except ImportError:
    HAY_SERIAL = False


@unittest.skipUnless(_pty_disponible(), "pty no disponible")
@unittest.skipUnless(HAY_SERIAL, "pyserial no instalado")
class TestPuntaAPunta(unittest.TestCase):
    """puente_iot (Enlace + Puente) contra coordinador_sim sobre un pty."""

    def esperar(self, cond, plazo=6.0):
        fin = time.monotonic() + plazo
        while time.monotonic() < fin:
            if cond():
                return True
            time.sleep(0.02)
        return False

    def test_punta_a_punta(self):
        sim = coordinador_sim.CoordinadorSim(GAB, FAN, guion=[(24.5, 45.0), (24.5, 45.0), (-3.25, 82.0)],
                                             periodo=0.15, t_error=30.0)
        maestro, esclavo, ruta = coordinador_sim.abrir_pty()
        tramas, eventos = [], []
        lock = threading.Lock()

        def emitir(t):
            with lock:
                tramas.append(t)

        def ver(sub):
            with lock:
                return any(sub in t for t in tramas)

        detener = threading.Event()
        enlace = p.Enlace(ruta, eventos.append, retardo_inicio=0.1, espera_reconexion=0.1, intervalo_cmd=0.01)
        puente = p.Puente(GAB, FAN, enlace.enviar, emitir, eventos.append,
                          t_caido=1.0, t_reobservar=0.3, t_reafirmar=0.8, t_put=0.4)
        hilos = [threading.Thread(target=coordinador_sim.correr, args=(sim, maestro, detener), daemon=True),
                 threading.Thread(target=enlace.correr, args=(puente, detener), daemon=True)]
        for h in hilos:
            h.start()
        try:
            self.assertTrue(self.esperar(lambda: ver(p.trama_act(0, 0))), eventos)
            self.assertTrue(self.esperar(lambda: ver(",+02450,04500,0*")), eventos)
            self.assertTrue(self.esperar(lambda: ver(",-00325,08200,0*")), eventos)
            self.assertTrue(self.esperar(lambda: ver(p.trama_act(1, 0))), eventos)
            sim.control("mudo")
            self.assertTrue(self.esperar(lambda: ver(p.trama_act(1, 1))), eventos)
            sim.control("responde")
            sim.control("callar")
            self.assertTrue(self.esperar(lambda: ver(",,,5*")), eventos)
            sim.control("hablar")
            n = len(tramas)
            self.assertTrue(self.esperar(lambda: any(",0*" in t for t in tramas[n:])), eventos)
            sim.control("sin_lectura")
            self.assertTrue(self.esperar(lambda: ver(",,,1*")), eventos)
        finally:
            detener.set()
            for h in hilos:
                h.join(3)
            os.close(maestro)
            os.close(esclavo)
        with lock:
            for t in tramas:
                m = PATRON_TRAMA.match(t)
                self.assertIsNotNone(m, t)
                self.assertEqual(m.group(2), cs_ref(m.group(1)), t)
                self.assertLessEqual(len(t), p.LARGO_MAX)
        self.assertTrue(any(re.search(r"puerto \S+ abierto$", e) for e in eventos), eventos)


class TestContratoFirmware(unittest.TestCase):
    """Bytes que produce envmon_node (zcbor canónico, generados en el host)."""

    def test_lectura_dht22(self):
        m = p.decodificar_cbor(bytes.fromhex("a26174f94e206168f952a3"))
        self.assertEqual(p.clasificar_lectura(m), (p.NOD_VALIDA, 2450, 5309))

    def test_lectura_simulada_estado_4(self):
        m = p.decodificar_cbor(bytes.fromhex("a36174f94e186168f95241617301"))
        self.assertEqual(p.clasificar_lectura(m), (p.NOD_SIMULADA, 2438, 5003))

    def test_temperatura_negativa(self):
        m = p.decodificar_cbor(bytes.fromhex("a26174f9ca266168f90000"))
        self.assertEqual(p.clasificar_lectura(m), (p.NOD_VALIDA, -1230, 0))

    def test_ventilador_v(self):
        self.assertEqual(p.decodificar_cbor(bytes.fromhex("a1617601")), {"v": 1})
        self.assertEqual(p.decodificar_cbor(bytes.fromhex("a1617600")), {"v": 0})

    def test_503_hex_de_la_cli(self):
        ev = p.analizar_linea("coap response from fd11:22::1 with payload: "
                              "6e6f2066726573682072656164696e67")
        self.assertTrue(p.es_sin_lectura(ev.carga))

    def test_histeresis_con_float16(self):
        def c(hr):
            return p.centesimas(struct.unpack(">e", struct.pack(">e", hr))[0])
        self.assertEqual(p.regla_ventilador(0, c(80.0)), 0)
        self.assertEqual(p.regla_ventilador(0, c(80.1)), 1)
        self.assertEqual(p.regla_ventilador(1, c(77.0)), 1)
        self.assertEqual(p.regla_ventilador(1, c(76.9)), 0)


class TestAperturaSinReinicio(unittest.TestCase):
    """En el USB-Serial-JTAG del ESP32-C6, DTR=0 con RTS=1 reinicia el chip.
    Linux sube ambas líneas al abrir y pyserial aplica DTR antes que RTS, así
    que se abre con DTR alto y RTS bajo, y DTR se baja después de open()."""

    def test_open_con_dtr_alto_y_rts_bajo_luego_dtr_bajo(self):
        eventos = []

        class FalsoSerial:
            EIGHTBITS, PARITY_NONE, STOPBITS_ONE = 8, "N", 1

            class Serial:
                def __init__(self):
                    self.is_open = False
                    self._dtr = self._rts = True

                @property
                def dtr(self):
                    return self._dtr

                @dtr.setter
                def dtr(self, v):
                    self._dtr = v
                    eventos.append(("dtr", v, self.is_open))

                @property
                def rts(self):
                    return self._rts

                @rts.setter
                def rts(self, v):
                    self._rts = v
                    eventos.append(("rts", v, self.is_open))

                def open(self):
                    eventos.append(("open", self._dtr, self._rts))
                    self.is_open = True

        enlace = p.Enlace("/dev/null", lambda *a: None)
        ser = enlace._abrir(FalsoSerial)
        self.assertIn(("open", True, False), eventos)
        self.assertEqual(eventos[-1], ("dtr", False, True))
        self.assertFalse(ser.dtr)
        self.assertFalse(ser.rts)


class TestShellMudoSeReinicia(unittest.TestCase):
    """Un C6 que arrancó sin host leyendo deja el shell mudo: toda escritura da
    timeout. El puente reabre reiniciando el chip (DTR y RTS bajos al abrir)."""

    def test_timeout_de_escritura_reabre_con_reinicio(self):
        aperturas = []
        detener = threading.Event()

        class Mod:
            EIGHTBITS, PARITY_NONE, STOPBITS_ONE = 8, "N", 1

            class SerialException(Exception):
                pass

            class SerialTimeoutException(SerialException):
                pass

            class Serial:
                def __init__(self):
                    self.dtr = self.rts = True
                    self.in_waiting = 0

                def open(self):
                    aperturas.append((self.dtr, self.rts))
                    if len(aperturas) >= 2:
                        detener.set()

                def write(self, datos):
                    raise Mod.SerialTimeoutException("Write timeout")

                def read(self, n):
                    return b""

                def close(self):
                    pass

        registro = []
        enlace = p.Enlace("/dev/falso", registro.append, retardo_inicio=0,
                          espera_reconexion=0, intervalo_cmd=0)
        puente = p.Puente("fd00::2", "fd00::3", enlace.enviar, registro.append)
        hilo = threading.Thread(target=enlace._correr_con, args=(Mod, puente, detener))
        hilo.start()
        hilo.join(5)
        detener.set()
        self.assertFalse(hilo.is_alive())
        self.assertEqual(aperturas[0], (True, False))   # primera: sin reiniciar
        self.assertEqual(aperturas[1], (False, False))  # segunda: reinicia el chip
        self.assertTrue(any("no responde" in r for r in registro), registro)


if __name__ == "__main__":
    unittest.main()

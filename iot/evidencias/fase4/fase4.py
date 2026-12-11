import serial, time, sys, datetime, re, os
ANSI = re.compile(r'\x1b\[[0-9;]*[A-Za-z]')

PORT = "/dev/ttyACM0"
GAB = "fd4e:f649:6e94:4db7:b32b:ef20:79bb:cd94"
VEN = "fd4e:f649:6e94:4db7:d6c3:2c33:fa13:62b7"
OBS_SECS = int(sys.argv[1]) if len(sys.argv) > 1 else 100

def ts():
    return datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]

def log(line):
    print(f"[{ts()}] {line}", flush=True)

def abrir():
    for _ in range(60):
        if os.path.exists(PORT):
            try:
                s = serial.Serial()
                s.port = PORT; s.baudrate = 115200; s.timeout = 0.2; s.write_timeout = 2
                s.dtr = True; s.rts = False
                s.open(); s.dtr = False
                return s
            except Exception as e:
                log(f"!! abrir: {e}")
        time.sleep(0.5)
    raise SystemExit("puerto no reaparece")
def rescate():
    log("!! shell mudo: reinicio del C6 (DTR=0, RTS=0 al abrir, README sec. 9)")
    r = serial.Serial(); r.port = PORT; r.baudrate = 115200
    r.dtr = False; r.rts = False
    try:
        r.open(); time.sleep(0.2); r.close()
    except Exception as e:
        log(f"!! rescate: {e}")
    time.sleep(3)

ser = abrir()

buf = b""
salida = []
def pump(secs):
    global buf, ser
    end = time.time() + secs
    while time.time() < end:
        try:
            data = ser.read(512)
        except serial.SerialException as e:
            log(f"!! puerto desconectado ({e.__class__.__name__}); reabriendo")
            try: ser.close()
            except Exception: pass
            time.sleep(1); ser = abrir(); log("!! puerto reabierto"); continue
        if data:
            buf += data
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                s = ANSI.sub("", line.decode("utf-8", "replace")).replace("uart:~$ ", "").rstrip("\r")
                if s.strip():
                    salida.append(s); log("< " + s)

def cmd(c, wait=2.0):
    log("> " + c)
    global ser
    try:
        ser.write((c + "\r\n").encode())
    except (serial.SerialException, serial.SerialTimeoutException) as e:
        log(f"!! escritura falló: {e}")
    pump(wait)

log(f"== Fase 4 envmon: coordinador C6 #1 en {PORT} (Raspberry Pi Zero W)")
pump(2.0)
cmd("", 1.0)
_n = len(salida)
cmd("ot state")
if len(salida) == _n:
    try: ser.close()
    except Exception: pass
    rescate(); ser = abrir(); log("!! puerto reabierto tras reinicio")
    pump(8.0)
    cmd("", 1.0)
    cmd("ot state")
cmd("ot channel")
cmd("ot panid")
cmd("ot networkname")
cmd("ot rloc16")
cmd("ot ipaddr mleid")
cmd("ot neighbor table")
cmd("ot child table")
cmd("ot router table")
log("== Conectividad")
cmd(f"ot ping {GAB} 16 3", 8)
cmd(f"ot ping {VEN} 16 3", 8)
log("== CoAP")
cmd("ot coap start")
log(f"== Observe gabinete env/air durante {OBS_SECS} s")
cmd(f"ot coap observe {GAB} env/air", OBS_SECS)
log("== Actuador ventilador")
cmd(f"ot coap put {VEN} act/fan con 1", 6)
cmd(f"ot coap put {VEN} act/fan con 0", 6)
cmd("ot coap cancel", 2)
log("== Fin")
ser.close()

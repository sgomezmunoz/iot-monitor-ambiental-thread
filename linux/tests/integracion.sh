#!/bin/sh
# Prueba de integracion de envmond en el host, con el reloj real:
# socat crea un par de pseudoterminales; envmond abre uno y sim_stm32 (que
# hace de STM32) el otro. No usa hardware.
#
# uso: tests/integracion.sh [corta|larga] (desde linux/)
#   VALGRIND=1   ejecuta envmond bajo Valgrind y exige 0 errores y sin fugas
#   DURACION=S   segundos de la prueba larga (por defecto 1800, PI-11)
set -eu

MODO=${1:-corta}
DURACION=${DURACION:-1800}
VALGRIND=${VALGRIND:-0}
AQUI=$(cd "$(dirname "$0")/.." && pwd)
ENVMOND=$AQUI/envmond
SIM=$AQUI/tests/sim_stm32
CREAR=$AQUI/tests/crear_config

WWW=$AQUI/www
HTTP_PUERTO=${HTTP_PUERTO:-$((18000 + $$ % 1000))}
URL=http://127.0.0.1:$HTTP_PUERTO
W=$(mktemp -d "${TMPDIR:-/tmp}/envmond-integ-XXXXXX")
SOCAT_PID=
ENVMOND_PID=
fallos=0
casos=0

limpiar() {
    [ -n "$ENVMOND_PID" ] && kill "$ENVMOND_PID" 2>/dev/null || true
    [ -n "$SOCAT_PID" ] && kill "$SOCAT_PID" 2>/dev/null || true
    wait 2>/dev/null || true
    rm -rf "$W"
}
trap limpiar EXIT INT TERM

ok()    { casos=$((casos + 1)); echo "  ok    $1"; }
falla() { casos=$((casos + 1)); fallos=$((fallos + 1)); echo "  FALLA $1"; }
comprobar() { # descripcion, comando...
    d=$1; shift
    if "$@"; then ok "$d"; else falla "$d"; fi
}
cuenta() { grep -c -- "$1" "$2" 2>/dev/null || true; }

socat pty,raw,echo=0,link="$W/tty-envmond" pty,raw,echo=0,link="$W/tty-stm32" 2>"$W/socat.log" &
SOCAT_PID=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do [ -e "$W/tty-stm32" ] && break; sleep 0.2; done
[ -e "$W/tty-stm32" ] || { echo "socat no creo los pseudoterminales"; exit 1; }

reiniciar_dirs() {
    rm -rf "$W/etc" "$W/datos"
    mkdir -p "$W/etc" "$W/datos"
}

arrancar() { # nombre del caso
    LOG=$W/$1.log
    if [ "$VALGRIND" = 1 ]; then
        valgrind --leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect \
            --error-exitcode=99 --log-file="$W/$1.vg" \
            "$ENVMOND" --uart "$W/tty-envmond" --config-dir "$W/etc" --data-dir "$W/datos" \
            --http-puerto "$HTTP_PUERTO" --www-dir "$WWW" --fifo-nodos "$W/nodos" 2>"$LOG" &
    else
        "$ENVMOND" --uart "$W/tty-envmond" --config-dir "$W/etc" --data-dir "$W/datos" \
            --http-puerto "$HTTP_PUERTO" --www-dir "$WWW" --fifo-nodos "$W/nodos" 2>"$LOG" &
    fi
    ENVMOND_PID=$!
    for _ in $(seq 1 100); do grep -q "http: escuchando" "$LOG" 2>/dev/null && break; sleep 0.2; done
    sleep 0.5
}

detener() { # nombre del caso
    kill -TERM "$ENVMOND_PID"
    st=0
    wait "$ENVMOND_PID" || st=$?
    ENVMOND_PID=
    comprobar "$1: envmond termina con codigo 0 tras SIGTERM" [ "$st" -eq 0 ]
    if [ "$VALGRIND" = 1 ]; then
        comprobar "$1: Valgrind sin errores" grep -q "ERROR SUMMARY: 0 errors" "$W/$1.vg"
        comprobar "$1: Valgrind sin fugas definitivas ni indirectas" \
            sh -c "! grep -E '(definitely|indirectly) lost: [1-9]' '$W/$1.vg'"
    fi
}

sim() { # nombre, ordenes...
    n=$1; shift
    "$SIM" "$W/tty-stm32" "$@" > "$W/$n.rx"
}

if [ "$MODO" = larga ]; then
    echo "== Prueba larga: $DURACION s con tramas validas, fallas del sensor y tramas malas =="
    reiniciar_dirs
    "$CREAR" "$W/etc"
    arrancar larga
    sim larga aleatorio "$DURACION"
    comprobar "larga: SYS recibido cada segundo (>= 90 %)" \
        [ "$(cuenta 'RX SYS,' "$W/larga.rx")" -ge $((DURACION * 9 / 10)) ]
    detener larga
    grep "fin:" "$W/larga.log" | sed 's/^/  /'
else
    echo "== A. Bring-up: sin configuracion =="
    reiniciar_dirs
    arrancar a
    sim a env 20 40 2 espera 1
    comprobar "A: envia SYS,0 cada segundo" [ "$(cuenta 'RX SYS,0' "$W/a.rx")" -ge 5 ]
    comprobar "A: nunca envia SYS,1 ni SYS,2" [ "$(cuenta 'RX SYS,[12]' "$W/a.rx")" -eq 0 ]
    comprobar "A: todas las tramas recibidas tienen checksum valido" [ "$(cuenta 'RX MALA' "$W/a.rx")" -eq 0 ]
    detener a
    comprobar "A: sin historial en bring-up" [ -z "$(ls "$W/datos")" ]
    comprobar "A: cuenta las 2 ENV" grep -q "fin: tramas_ok=2 " "$W/a.log"

    echo "== B. Normal, errores de trama y alarma tras 5 lecturas =="
    reiniciar_dirs
    "$CREAR" "$W/etc"
    arrancar b
    sim b sta env 20 40 2 basura env 30 40 5 espera 2
    comprobar "B: SYS,1 con lecturas en rango" grep -q "RX SYS,1" "$W/b.rx"
    comprobar "B: SYS,2 tras la quinta lectura fuera de rango" grep -q "RX SYS,2" "$W/b.rx"
    # La alarma no puede aparecer antes de ~12 s de lecturas fuera de rango (4 x 3 s).
    t_alarma=$(awk '/RX SYS,2/ {print $1; exit}' "$W/b.rx")
    comprobar "B: la alarma aparece despues de 5 ENV (t >= 18 s)" [ "${t_alarma:-0}" -ge 18000 ]
    detener b
    comprobar "B: contadores de error (1 checksum, 1 desconocida)" \
        grep -q "tramas_ok=8 err_checksum=1 err_trama=0 desconocidas=1" "$W/b.log"
    # Las 7 ENV validas pueden repartirse en dos intervalos de 60 s.
    validas=$(awk -F, 'FNR > 1 {s += $3} END {print s + 0}' "$W"/datos/*.csv)
    comprobar "B: historial con las 7 lecturas validas al detener" [ "$validas" -eq 7 ]

    echo "== C. Factory reset por BTN =="
    arrancar c
    sim c env 20 40 1 btn espera 4
    comprobar "C: responde ACK,RST" grep -q "RX ACK,RST" "$W/c.rx"
    comprobar "C: SYS,3 durante ~2 s (>= 2 tramas)" [ "$(cuenta 'RX SYS,3' "$W/c.rx")" -ge 2 ]
    comprobar "C: despues vuelve a SYS,0 (bring-up)" \
        [ "$(awk '/RX SYS,3/ {v=1} v && /RX SYS,0/ {print "si"; exit}' "$W/c.rx")" = si ]
    comprobar "C: ACK antes del primer SYS,3" \
        [ "$(awk '/RX ACK,RST/ {print "si"; exit} /RX SYS,3/ {print "no"; exit}' "$W/c.rx")" = si ]
    comprobar "C: config borrada" [ ! -e "$W/etc/config" ]
    comprobar "C: historial borrado" [ -z "$(ls "$W/datos")" ]
    comprobar "C: marcador retirado" [ ! -e "$W/etc/reset.pending" ]
    detener c

    echo "== D. Arranque con reset.pending (corte durante un reset) =="
    reiniciar_dirs
    "$CREAR" "$W/etc"
    printf 'x\n' > "$W/datos/2026-11-26.csv"
    : > "$W/etc/reset.pending"
    arrancar d
    sim d espera 2
    comprobar "D: el primer latido ya es SYS,0" [ "$(awk '/RX SYS,/ {print $3; exit}' "$W/d.rx")" = "SYS,0" ]
    comprobar "D: config, historial y marcador borrados" \
        sh -c "[ ! -e '$W/etc/config' ] && [ ! -e '$W/etc/reset.pending' ] && [ -z \"\$(ls '$W/datos')\" ]"
    comprobar "D: lo registra en el log" grep -q "se completa el reset" "$W/d.log"
    detener d

    echo "== E. Configuracion corrupta: bring-up sin borrarla =="
    reiniciar_dirs
    printf 'nombre=x\n' > "$W/etc/config"
    arrancar e
    sim e espera 2
    comprobar "E: SYS,0" grep -q "RX SYS,0" "$W/e.rx"
    comprobar "E: el archivo se conserva" [ -e "$W/etc/config" ]
    comprobar "E: lo registra en el log" grep -q "configuracion invalida" "$W/e.log"
    detener e

    echo "== F. Web: bring-up, ajustes con contrasena, API y seguridad =="
    reiniciar_dirs
    hoy=$(date +%F)
    fila=$(( $(date +%s) / 60 * 60 - 3600 ))
    printf '%s\n%s,1,20,20.50,20.00,21.00,45.00,44.00,46.00\n' \
        "inicio_utc,hora_ok,n_validas,temp_prom,temp_min,temp_max,hr_prom,hr_min,hr_max" \
        "$fila" > "$W/datos/$hoy.csv"
    arrancar f
    "$SIM" "$W/tty-stm32" env 24 53 40 > "$W/f.rx" &
    SIM_PID=$!
    sleep 4
    cod() { curl -s -o /dev/null -w '%{http_code}' "$@"; }
    cab() { curl -s -D - -o /dev/null "$@" | tr -d '\r'; }
    cuerpo() { curl -s "$@"; }
    FORM='nombre=Gabinete+A&ntp=&intervalo_registro_s=60&temp_min=18&temp_max=22&hr_min=35&hr_max=50&retencion_dias=7'

    comprobar "F: en bring-up / redirige a /bringup.html" \
        sh -c "curl -s -D - -o /dev/null '$URL/' | tr -d '\r' | grep -qx 'Location: /bringup.html'"
    comprobar "F: en bring-up /ajustes.html tambien redirige" [ "$(cod "$URL/ajustes.html")" = 302 ]
    comprobar "F: en bring-up /diagnostico.html tambien redirige" [ "$(cod "$URL/diagnostico.html")" = 302 ]
    comprobar "F: /bringup.html responde 200" [ "$(cod "$URL/bringup.html")" = 200 ]
    cab -H 'Origin: http://evil.example' "$URL/bringup.html" > "$W/f.cab"
    comprobar "F: CSP y X-Frame-Options en los archivos" \
        sh -c "grep -q \"^Content-Security-Policy: default-src 'self'\" '$W/f.cab' && grep -qx 'X-Frame-Options: DENY' '$W/f.cab'"
    comprobar "F: sin CORS aunque llegue un Origin ajeno" sh -c "! grep -qi '^Access-Control-Allow' '$W/f.cab'"
    comprobar "F: /api/estado en bring-up: estado_sistema 0" \
        sh -c "curl -s '$URL/api/estado' | grep -q '\"estado_sistema\":0,\"nombre\":null'"
    comprobar "F: /api/estado con la medicion de las ENV (24 °C, 53 %)" \
        sh -c "curl -s '$URL/api/estado' | grep -q '\"valida\":true,\"temp_c\":24.00,\"hr\":53.00'"
    comprobar "F: Cache-Control: no-store en la API" \
        sh -c "curl -s -D - -o /dev/null '$URL/api/estado' | tr -d '\r' | grep -qx 'Cache-Control: no-store'"
    comprobar "F: metodo incorrecto -> 405" [ "$(cod "$URL/api/bringup")" = 405 ]
    comprobar "F: ruta de API inexistente -> 404" [ "$(cod "$URL/api/nada")" = 404 ]
    comprobar "F: POST con Origin ajeno -> 403" \
        [ "$(cod -H 'Origin: http://evil.example' -d "$FORM&password=clave-segura-1" "$URL/api/bringup")" = 403 ]
    comprobar "F: POST sin urlencoded -> 415" \
        [ "$(cod -H 'Content-Type: text/plain' --data-binary x "$URL/api/bringup")" = 415 ]
    comprobar "F: POST con Transfer-Encoding: chunked -> 400" \
        [ "$(cod -H 'Transfer-Encoding: chunked' --data-binary "$FORM&password=clave-segura-1" "$URL/api/bringup")" = 400 ]
    cuerpo -H 'Transfer-Encoding: chunked' --data-binary "$FORM&password=clave-segura-1" "$URL/api/bringup" > "$W/f.te"
    comprobar "F: Transfer-Encoding responde error transfer_encoding" grep -q '"error":"transfer_encoding"' "$W/f.te"
    # Content-Length y Transfer-Encoding a la vez (contrabando de peticiones):
    # CivetWeb haria caso a chunked; envmond rechaza la peticion entera.
    printf 'POST /api/bringup HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n0\r\n\r\n' \
        | socat -t 3 - "TCP:127.0.0.1:$HTTP_PUERTO" > "$W/f.te2" 2>/dev/null || true
    comprobar "F: Content-Length + Transfer-Encoding -> 400" sh -c "head -1 '$W/f.te2' | grep -q ' 400 '"
    comprobar "F: Transfer-Encoding: identity tambien -> 400" \
        [ "$(cod -H 'Transfer-Encoding: identity' -d "$FORM&password=clave-segura-1" "$URL/api/bringup")" = 400 ]
    printf 'POST /api/bringup HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/x-www-form-urlencoded\r\nConnection: close\r\n\r\n' \
        | socat -t 3 - "TCP:127.0.0.1:$HTTP_PUERTO" > "$W/f.sincl" 2>/dev/null || true
    comprobar "F: POST sin Content-Length -> 411" sh -c "head -1 '$W/f.sincl' | grep -q ' 411 '"
    comprobar "F: los rechazos de encuadre no crean config" [ ! -e "$W/etc/config" ]
    comprobar "F: cuerpo de mas de 4 KiB -> 413" \
        [ "$(cod --data-binary "nombre=$(head -c 5000 /dev/zero | tr '\0' a)" "$URL/api/bringup")" = 413 ]
    comprobar "F: campo desconocido -> 400" [ "$(cod -d "$FORM&password=clave-segura-1&x=1" "$URL/api/bringup")" = 400 ]
    cuerpo -d "$FORM&password=corta" "$URL/api/bringup" > "$W/f.422"
    comprobar "F: contrasena de 5 caracteres -> 422 junto al campo" grep -q '"errores":{"password":"longitud"}' "$W/f.422"
    cuerpo -d "nombre=G&ntp=&intervalo_registro_s=60&temp_min=21.5&temp_max=22&hr_min=35&hr_max=50&retencion_dias=7&password=clave-segura-1" \
        "$URL/api/bringup" > "$W/f.estrecho"
    comprobar "F: rango menor que 2 x histeresis -> 422 estrecho" grep -q '"temp_max":"estrecho"' "$W/f.estrecho"
    comprobar "F: PB-02: con datos invalidos no se crea config" [ ! -e "$W/etc/config" ]
    comprobar "F: POST /api/bringup valido -> 200" \
        [ "$(cod -H "Origin: $URL" -d "$FORM&password=clave-segura-1" "$URL/api/bringup")" = 200 ]
    comprobar "F: config guardada sin la contrasena en claro" \
        sh -c "[ -e '$W/etc/config' ] && ! grep -q 'clave-segura-1' '$W/etc/config' && grep -q 'admin_hash=\\\$6\\\$' '$W/etc/config'"
    sleep 2
    comprobar "F: PB-03 en host: SYS,1 tras guardar (antes SYS,0)" \
        [ "$(awk '/RX SYS,0/ {v=1} v && /RX SYS,1/ {print "si"; exit}' "$W/f.rx")" = si ]
    comprobar "F: un segundo bring-up -> 409" [ "$(cod -d "$FORM&password=otra-clave-9" "$URL/api/bringup")" = 409 ]
    comprobar "F: en normal /bringup.html redirige a /" \
        sh -c "curl -s -D - -o /dev/null '$URL/bringup.html' | tr -d '\r' | grep -qx 'Location: /'"
    for pag in / /index.css /index.js /diagnostico.html /diagnostico.js /ajustes.html; do
        comprobar "F: en normal $pag responde 200" [ "$(cod "$URL$pag")" = 200 ]
    done
    comprobar "F: index y diagnostico solo cargan recursos locales" \
        sh -c "! grep -hoE '(src|href)=\"[^\"]*\"' '$WWW/index.html' '$WWW/diagnostico.html' | grep -vE '=\"/'"
    comprobar "F: /api/config sin admin_hash" sh -c "curl -s '$URL/api/config' | grep -q '\"modo\":\"normal\"' && ! curl -s '$URL/api/config' | grep -q 'hash'"

    AJ='nombre=Gabinete+A&temp_min=18&temp_max=25&hr_min=35&hr_max=50'
    comprobar "F: ajustes con Transfer-Encoding -> 400 (antes de verificar la contrasena)" \
        [ "$(cod -H 'Transfer-Encoding: chunked' --data-binary "$AJ&password=clave-segura-1" "$URL/api/ajustes")" = 400 ]
    comprobar "F: PI-14: ajustes con contrasena incorrecta -> 401" [ "$(cod -d "$AJ&password=mala-clave-1" "$URL/api/ajustes")" = 401 ]
    comprobar "F: PI-14: ajustes sin contrasena -> 401" [ "$(cod -d "$AJ" "$URL/api/ajustes")" = 401 ]
    comprobar "F: PI-14: sin contrasena valida no cambia nada" grep -q '^temp_max=22.0$' "$W/etc/config"
    comprobar "F: PI-14: ajustes con la contrasena correcta -> 200" [ "$(cod -d "$AJ&password=clave-segura-1" "$URL/api/ajustes")" = 200 ]
    comprobar "F: PI-14: el umbral nuevo queda aplicado" \
        sh -c "grep -q '^temp_max=25.0$' '$W/etc/config' && curl -s '$URL/api/config' | grep -q '\"temp_max\":25.00'"
    for _ in 1 2 3 4 5; do cod -d "$AJ&password=mala-clave-1" "$URL/api/ajustes" > /dev/null; done
    cab -d "$AJ&password=clave-segura-1" "$URL/api/ajustes" > "$W/f.429"
    comprobar "F: tras 5 contrasenas incorrectas -> 429 con Retry-After (aun con la correcta)" \
        sh -c "head -1 '$W/f.429' | grep -q ' 429 ' && grep -q '^Retry-After: 3[0-9]\$' '$W/f.429'"

    cuerpo "$URL/api/historial?horas=2" > "$W/f.hist"
    comprobar "F: /api/historial devuelve la fila de hace 1 h" grep -q "\"inicio\":$fila,\"hora_ok\":true,\"n_validas\":20" "$W/f.hist"
    comprobar "F: /api/historial?horas=0 -> 400" [ "$(cod "$URL/api/historial?horas=0")" = 400 ]
    comprobar "F: /api/historial?horas=abc -> 400" [ "$(cod "$URL/api/historial?horas=abc")" = 400 ]
    cuerpo "$URL/api/diagnostico" > "$W/f.diag"
    comprobar "F: /api/diagnostico: el puerto HTTP es de envmond (RF-61)" \
        grep -q "\"puerto\":$HTTP_PUERTO,\"proceso\":\"envmond\"" "$W/f.diag"
    comprobar "F: /api/diagnostico: bytes y tramas UART (RF-62)" grep -q '"uart":{"bytes_rx":[1-9]' "$W/f.diag"
    kill "$SIM_PID" 2>/dev/null || true
    wait "$SIM_PID" 2>/dev/null || true
    detener f
    comprobar "F: RNF-12: sin URLs externas en www/" sh -c "! grep -rniE 'https?://' '$WWW'"
    comprobar "F: sin scripts ni estilos en linea (CSP)" \
        sh -c "! grep -rnE '<script>|<style|style=|[[:space:]]on[a-z]+=|javascript:' '$WWW'"
    comprobar "F: los <script> de las paginas tienen src" \
        sh -c "! grep -hE '<script' '$WWW'/*.html | grep -v 'src=\"/'"
    comprobar "F: los JS no usan innerHTML, eval ni atributos style" \
        sh -c "! grep -nE 'innerHTML|outerHTML|eval\\(|new Function|setAttribute\\(\"style' '$WWW'/*.js"
    # Campos del contrato: cada identificador con guion bajo de las vistas
    # (las variables propias van en camelCase) debe aparecer en interfaces.md.
    # No cubre los campos de una sola palabra (ts, hr, prom, fw...).
    for js in index.js diagnostico.js; do
        ajenos=$(grep -oE '\b[a-z][a-z0-9]*_[a-z0-9_]+\b' "$WWW/$js" | sort -u | while read -r c; do
            grep -qw -- "$c" "$AQUI/../docs/interfaces.md" || echo "$c"; done)
        comprobar "F: $js solo usa campos de interfaces.md${ajenos:+ (fuera: $ajenos)}" [ -z "$ajenos" ]
    done

    echo "== G. /api/estado frente a las tramas: normal, estado != 0 y sin datos =="
    reiniciar_dirs
    "$CREAR" "$W/etc"
    arrancar g
    est() { curl -s "$URL/api/estado"; }
    est > "$W/g.0"
    comprobar "G: sin tramas: medicion nula, stm32 null y seg_desde_ultima null" \
        sh -c "grep -q '\"medicion\":{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":null,\"seq\":null}' '$W/g.0' \
               && grep -q '\"seg_desde_ultima\":null},\"stm32\":null,\"nodos\":\[\],\"ventilador\":null}' '$W/g.0' && grep -q '\"estado_sistema\":1' '$W/g.0'"
    # Linea de tiempo del simulador (s): 0 STA y ENV valida (seq 0); 3-8 silencio;
    # 8 ENV con estado 1 (seq 1); hasta 14 silencio.
    "$SIM" "$W/tty-stm32" sta env 21 45 1 espera 5 falla 1 espera 3 > "$W/g.rx" &
    SIM_PID=$!
    sleep 2;   est > "$W/g.1"
    sleep 4.5; est > "$W/g.2"
    sleep 3.5; est > "$W/g.3"
    wait "$SIM_PID" || true
    comprobar "G: ENV normal: valida con 21 °C y 45 %, estado 0 y seq 0" \
        grep -q '"medicion":{"valida":true,"temp_c":21.00,"hr":45.00,"estado_sensor":0,"seq":0}' "$W/g.1"
    comprobar "G: ENV normal: estado_sistema 1 y nombre de la config" \
        sh -c "grep -q '\"estado_sistema\":1,\"nombre\":\"' '$W/g.1'"
    comprobar "G: con STA: stm32 con fw 0.3.0 y uptime 42" \
        grep -q '"stm32":{"uptime_s":42,"err_i2c":0,"causa_reset":0,"fw":"0.3.0","lazo_max_us":850,"pila_libre_b":2048}' "$W/g.1"
    comprobar "G: ENV normal: seg_desde_ultima 0 a 2" grep -qE '"seg_desde_ultima":[012]}' "$W/g.1"
    comprobar "G: RF-25: sin ENV valida en mas de 5 s -> sin datos (valida false, valores null)" \
        grep -q '"medicion":{"valida":false,"temp_c":null,"hr":null,"estado_sensor":0,"seq":0}' "$W/g.2"
    comprobar "G: sin datos: seg_desde_ultima >= 5" grep -qE '"seg_desde_ultima":([5-9]|[1-9][0-9])}' "$W/g.2"
    comprobar "G: ENV con estado 1: valida false, valores null, estado_sensor 1, seq 1" \
        grep -q '"medicion":{"valida":false,"temp_c":null,"hr":null,"estado_sensor":1,"seq":1}' "$W/g.3"
    comprobar "G: la ENV con estado 1 cuenta como trama correcta (tramas_ok 3)" \
        grep -q '"uart":{"tramas_ok":3,"err_checksum":0,"err_trama":0,"desconocidas":0,"perdidas":0' "$W/g.3"
    comprobar "G: estado_sistema sigue en 1 (sin datos no es alarma)" grep -q '"estado_sistema":1' "$W/g.3"
    detener g

    echo "== H. Nodos Thread por la FIFO (Fase 6): NOD/ACT no tocan el flujo UART =="
    reiniciar_dirs
    "$CREAR" "$W/etc"
    arrancar h
    comprobar "H: envmond crea la FIFO de nodos" [ -p "$W/nodos" ]
    comprobar "H: la FIFO tiene modo 0660" sh -c "stat -c %a '$W/nodos' | grep -qx 660"
    # El escritor abre, escribe y cierra (como el puente al reiniciarse).
    printf '$NOD,02,00000042,+02450,05310,0*72\r\n' > "$W/nodos"
    printf '$ACT,03,1,0*78\r\n$ENV,00000001,+02000,04000,0*41\r\n' > "$W/nodos"
    sleep 0.5
    curl -s "$URL/api/estado" > "$W/h.1"
    comprobar "H: nodos con el gabinete 2" \
        grep -qE '"nodos":\[\{"nodo":2,"estado":0,"temp_c":24.50,"hr":53.10,"seq":42,"seg_desde_ultima":[01]\}\]' "$W/h.1"
    comprobar "H: ventilador encendido y confirmado" \
        grep -qE '"ventilador":\{"nodo":3,"encendido":true,"err":false,"seg_desde_ultima":[01]\}' "$W/h.1"
    comprobar "H: la ENV por la FIFO no es medicion ni cuenta en uart" \
        sh -c "grep -q '\"medicion\":{\"valida\":false,\"temp_c\":null,\"hr\":null,\"estado_sensor\":null,\"seq\":null}' '$W/h.1' \
               && grep -q '\"uart\":{\"tramas_ok\":0,\"err_checksum\":0,\"err_trama\":0,\"desconocidas\":0' '$W/h.1'"
    # Sin escritor: con O_RDWR no hay POLLHUP en bucle (el lazo sigue sirviendo).
    sleep 1
    comprobar "H: sin escritor, envmond sigue respondiendo" sh -c "curl -sf '$URL/api/estado' > /dev/null"
    detener h
    comprobar "H: el log registra la FIFO" grep -q "nodos: leyendo $W/nodos" "$W/h.log"
    comprobar "H: cuenta 2 tramas de nodos y 1 desconocida" \
        grep -q "fin nodos: tramas_ok=2 err_checksum=0 err_trama=0 desconocidas=1" "$W/h.log"
fi

echo "== $((casos - fallos))/$casos comprobaciones correctas =="
[ "$fallos" -eq 0 ]

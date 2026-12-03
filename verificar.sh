#!/usr/bin/env bash
# verificar.sh -- corre todas las comprobaciones de la Actividad 1 en una sola llamada.
#
#   1. compila los binarios (make)
#   2. bin/verificar        : pesos, consistencia, una IP contra el vacio,
#                             linealidad y costo de Actualizar
#   3. bin/verificar_cache  : exactitud y determinismo del cache, phi_B sintetico
#   4. si existe datos/201801261400.bin, compara cache (B=4096) contra sin cache
#      sobre un par de intervalos reales de T = 10 s
#
# La comprobacion 4 con traza real es la unica que necesita datos y tarda ~1 min
# (el modo sin cache es el costoso).  Las demas corren en segundos.
#
# Uso:      ./verificar.sh
# Salida:   0 si todas pasan, 1 si alguna falla.

set -uo pipefail
cd "$(dirname "$0")"

fallos=0
paso() { printf '\n== %s\n' "$*"; }
ok()   { printf '   [OK]    %s\n' "$*"; }
mal()  { printf '   [FALLA] %s\n' "$*"; fallos=$((fallos + 1)); }

paso "Compilando (make)"
if make -s; then ok "compilacion"; else echo "no se pudo compilar"; exit 1; fi

paso "Comprobaciones 1-3: sketch"
if bin/verificar; then ok "bin/verificar"; else mal "bin/verificar"; fi

paso "Comprobacion 4: cache con paquetes sinteticos"
if bin/verificar_cache; then ok "bin/verificar_cache"; else mal "bin/verificar_cache"; fi

TRAZA=${DATOS:-datos}/201801261400.bin
if [ -s "$TRAZA" ]; then
    paso "Comprobacion 4: cache vs sin cache sobre traza real (T = 10 s)"
    TMP=$(mktemp -d)
    bin/intervalos --traza "$TRAZA" --T 10 --limite 3000000 --B 4096 \
                   --salida "$TMP/con.csv" 2>"$TMP/con.res"
    bin/intervalos --traza "$TRAZA" --T 10 --limite 3000000 --B 0 \
                   --salida "$TMP/sin.csv" 2>"$TMP/sin.res"
    if python3 - "$TMP/con.csv" "$TMP/sin.csv" "$TMP/con.res" "$TMP/sin.res" <<'PY'
import csv, sys
a = list(csv.DictReader(open(sys.argv[1])))
b = list(csv.DictReader(open(sys.argv[2])))
peor = 0.0
for x, y in zip(a, b):
    ref = float(y['L512'])
    if ref != 0.0:
        peor = max(peor, abs(float(x['L512']) - ref) / abs(ref))
print(f"   intervalos comparados : {len(a)}")
assert len(a) > 0, "no se cerro ningun intervalo"
print(f"   diferencia relativa   : {peor:.2e}")
for f in (sys.argv[3], sys.argv[4]):
    for linea in open(f):
        if linea.startswith('RESUMEN'):
            campos = dict(p.split('=', 1) for p in linea.split()[1:] if '=' in p)
            print(f"   B={campos['B']:>6}  phi_B={100*float(campos['phi']):5.2f}%  "
                  f"throughput={float(campos['throughput_pkt_s'])/1e3:7.0f} kpaq/s")
sys.exit(0 if (peor < 1e-9 and len(a) > 0) else 1)
PY
    then ok "cache vs sin cache"; else mal "cache vs sin cache"; fi
    rm -rf "$TMP"
else
    paso "Comprobacion 4 con traza real: OMITIDA (falta $TRAZA)"
    printf '   ver README para descargar las trazas\n'
fi

printf '\n'
if [ "$fallos" -eq 0 ]; then
    echo "TODO OK"
    exit 0
fi
echo "$fallos comprobacion(es) fallaron"
exit 1

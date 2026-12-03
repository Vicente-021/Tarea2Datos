#!/usr/bin/env bash
# reproducir.sh -- corre todos los experimentos y genera las figuras y tablas
# del informe, sin intervencion manual.
#
# REQUISITOS
#   - g++ 13 con C++17 y make
#   - python3 con numpy y matplotlib (requirements.txt)
#   - las tres trazas convertidas en $DATOS/*.bin (ver README; por defecto datos/)
#
# USO
#   ./reproducir.sh
#   DATOS=/otra/ruta reproducir.sh          # trazas en otro lugar
#   TS="10 60" SEMILLAS="42 7" reproducir.sh   # corrida reducida (para probar)
#
# QUE GENERA (en resultados/)
#   exacto_26_T{T}.csv/.log        referencia exacta por intervalo (T = 10,30,60,120)
#   exacto_25_26_T60.* / exacto_26_30_T60.*   comparacion exacta entre dias
#   top_25_26.csv / top_26_30.csv  IPs que mas aportan, con protocolo y puertos
#   int_26_T{T}_s{S}.csv/.log      sketch: 4 T x 5 semillas
#   phi8M_T60_*.*                  costo del cache (B = 256/4096/65536, 1 via, sin cache)
#   sk_*.bin + dia_*.csv           sketches por intervalo para comparar dias
#   tabla_error.csv/.tex           tabla de error de la Actividad 2.1
#   tabla_phi.csv/.tex             tabla de costo del cache
#   tabla_dias.tex, dias_*.csv     tabla y datos de la comparacion entre dias
#   figuras/rq_paneles.png         figura de r_q, un panel por T
#
# TIEMPO EN UN i5 DE 4 NUCLEOS FISICOS: 45-60 min (dominado por el paso 2:
# 20 corridas de ~4 min sobre 100 M de paquetes).
set -euo pipefail
cd "$(dirname "$0")"

DATOS=${DATOS:-datos}
RES=${RES:-resultados}
TS_STR=${TS:-10 30 60 120}
SEM_STR=${SEMILLAS:-42 1234 2027 777 99991}
read -r -a TS_ARR <<< "$TS_STR"
read -r -a SEM_ARR <<< "$SEM_STR"
export TS="$TS_STR" SEMILLAS="$SEM_STR"   # los scripts de Python leen estas
NC=${NC:-$(nproc)}
PY=${PYTHON:-python3}
TRAZA26="$DATOS/201801261400.bin"

# ---------------------------------------------------------------- comprobaciones
for t in 201801251400 201801261400 201801301400; do
    [ -s "$DATOS/$t.bin" ] || { echo "falta $DATOS/$t.bin (ver README)"; exit 1; }
done
$PY -c 'import numpy, matplotlib' 2>/dev/null ||
    { echo "falta numpy/matplotlib: pip install -r requirements.txt"; exit 1; }

mkdir -p "$RES/figuras"
make -s

echo "== 0. comprobaciones de la Actividad 1 (verificar.sh)"
./verificar.sh > "$RES/verificar.log" 2>&1
echo "   ok; detalle en $RES/verificar.log"

# ------------------------------------------------------------ referencia exacta
echo "== 1. referencia exacta: dia 26, T = ${TS[*]}"
for T in "${TS_ARR[@]}"; do
    bin/exacto --traza "$TRAZA26" --T "$T" \
        --salida "$RES/exacto_26_T$T.csv" 2> "$RES/exacto_26_T$T.log" &
done
wait

echo "== 1. referencia exacta: 25 vs 26 y 26 vs 30 (T = 60)"
bin/exacto --traza "$DATOS/201801251400.bin" --traza-b "$TRAZA26" --T 60 \
    --salida "$RES/exacto_25_26_T60.csv" --top 10 --top-salida "$RES/top_25_26.csv" \
    2> "$RES/exacto_25_26_T60.log" &
bin/exacto --traza "$TRAZA26" --traza-b "$DATOS/201801301400.bin" --T 60 \
    --salida "$RES/exacto_26_30_T60.csv" --top 10 --top-salida "$RES/top_26_30.csv" \
    2> "$RES/exacto_26_30_T60.log" &
wait

# ---------------------------------------------------------------------- sketch
echo "== 2. sketch: ${#TS_ARR[@]} T x ${#SEM_ARR[@]} semillas (hasta $NC en paralelo)"
n=0
for T in "${TS_ARR[@]}"; do
    for S in "${SEM_ARR[@]}"; do
        bin/intervalos --traza "$TRAZA26" --T "$T" --k 512 --sigma "$S" --B 4096 \
            --salida "$RES/int_26_T${T}_s${S}.csv" 2> "$RES/int_26_T${T}_s${S}.log" &
        n=$((n + 1))
        if [ $((n % NC)) -eq 0 ]; then wait; fi
    done
done
wait

# ------------------------------------------------------------- costo del cache
# En serie: el throughput debe medirse sin otros procesos compitiendo.
# Los 8 M de paquetes iniciales dan algo mas de un intervalo de T=60 s y
# mantienen la porcion leida en la cache del sistema.
echo "== 3. costo del cache sobre 8 M de paquetes (en serie)"
for B in 256 4096 65536; do
    bin/intervalos --traza "$TRAZA26" --T 60 --k 512 --sigma 42 --B "$B" \
        --limite 8000000 --salida "$RES/phi8M_T60_B$B.csv" 2> "$RES/phi8M_T60_B$B.log"
done
bin/intervalos --traza "$TRAZA26" --T 60 --k 512 --sigma 42 --B 4096 --vias 1 \
    --limite 8000000 --salida "$RES/phi8M_T60_B4096_v1.csv" \
    2> "$RES/phi8M_T60_B4096_v1.log"
bin/intervalos --traza "$TRAZA26" --T 60 --k 512 --sigma 42 --B 0 \
    --limite 8000000 --salida "$RES/phi8M_T60_B0.csv" 2> "$RES/phi8M_T60_B0.log"

# --------------------------------------------------------- comparacion de dias
echo "== 4. comparacion entre dias (sketches por intervalo, T = 60)"
for d in 25 26 30; do
    bin/intervalos --traza "$DATOS/201801${d}1400.bin" --T 60 --k 512 --sigma 42 --B 4096 \
        --sketches "$RES/sk_${d}_s42.bin" --salida "$RES/dia_${d}_s42.csv" \
        2> "$RES/dia_${d}_s42.log" &
done
# misma traza del 26 con otra semilla, para mostrar el efecto de no compartir sigma
bin/intervalos --traza "$TRAZA26" --T 60 --k 512 --sigma 1234 --B 4096 \
    --sketches "$RES/sk_26_s1234.bin" --salida "$RES/dia_26_s1234.csv" \
    2> "$RES/dia_26_s1234.log" &
wait

# ------------------------------------------------------------------- analisis
echo "== 5. analisis: tablas y figura"
"$PY" scripts/analizar.py
"$PY" scripts/tabla_phi.py

comparar_dias() {  # par(25_26), traza_a, sk_a, traza_b, sk_b, exacto_csv, exacto_log, tex
    "$PY" scripts/comparar_dias.py --exacto "$6" --exacto-log "$7" --par "${1/_/ vs }" \
        --tex "$8" --salida "$RES/dias_$1.csv" \
        "$2" "$3" "$4" "$5" > /dev/null 2> "$RES/dias_$1.log"
}
comparar_dias "25_26" "$DATOS/201801251400.bin" "$RES/sk_25_s42.bin" \
    "$TRAZA26" "$RES/sk_26_s42.bin" \
    "$RES/exacto_25_26_T60.csv" "$RES/exacto_25_26_T60.log" "$RES/tabla_dias_25_26.tex"
comparar_dias "26_30" "$TRAZA26" "$RES/sk_26_s42.bin" \
    "$DATOS/201801301400.bin" "$RES/sk_30_s42.bin" \
    "$RES/exacto_26_30_T60.csv" "$RES/exacto_26_30_T60.log" "$RES/tabla_dias_26_30.tex"
cat "$RES/tabla_dias_25_26.tex" "$RES/tabla_dias_26_30.tex" > "$RES/tabla_dias.tex"

# efecto de usar semillas distintas: 25 con 42 contra 26 con 1234, y la misma
# traza consigo misma (deberia dar 0 con la misma semilla y L grande si no)
"$PY" scripts/comparar_dias.py --salida "$RES/dias_25_26_semilla_distinta.csv" \
    "$DATOS/201801251400.bin" "$RES/sk_25_s42.bin" \
    "$TRAZA26" "$RES/sk_26_s1234.bin" > /dev/null
"$PY" scripts/comparar_dias.py --salida "$RES/dias_26_26_semilla_distinta.csv" \
    "$TRAZA26" "$RES/sk_26_s42.bin" "$TRAZA26" "$RES/sk_26_s1234.bin" > /dev/null

echo "== listo"
echo "   tablas y figuras en $RES/"
echo "   informe con: make informe"

#!/usr/bin/env bash
# reproducir.sh -- corre todos los experimentos y genera las figuras y tablas.
#
# Requisitos: g++ con C++17, python3 con numpy y matplotlib (requirements.txt),
# y las tres trazas convertidas en datos/*.bin (ver README).
#
# Pasos:
#   1. compila todo
#   2. referencia exacta: 4 valores de T sobre el día 26 y dos pares de días
#   3. sketch: 4 T x 5 semillas sobre el día 26 (en paralelo)
#   4. costo del caché: B = 256, 4096, 65536 y sin caché (serie, para medir)
#   5. comparación entre días: sketches guardados del 25, 26 y 30, y una
#      variante del 26 con otra semilla
#   6. análisis: tabla de error, figura de r_q, tabla de phi_B
#
# Tiempo aproximado: 60-90 min en 4 núcleos físicos (dominado por el paso 3).
set -euo pipefail
cd "$(dirname "$0")"

DATOS=${DATOS:-datos}
RES=resultados
TS=(10 30 60 120)
SEMILLAS=(42 1234 2027 777 99991)
NC=$(nproc)

for t in 201801251400 201801261400 201801301400; do
    [ -s "$DATOS/$t.bin" ] || { echo "falta $DATOS/$t.bin (ver README)"; exit 1; }
done

mkdir -p "$RES/figuras"
make -s

echo "== 1. referencia exacta (día 26, 4 valores de T)"
for T in "${TS[@]}"; do
    bin/exacto --traza "$DATOS/201801261400.bin" --T "$T" \
        --salida "$RES/exacto_26_T$T.csv" 2> "$RES/exacto_26_T$T.log" &
done
wait

echo "== 1. referencia exacta (25 vs 26 y 26 vs 30)"
bin/exacto --traza "$DATOS/201801251400.bin" --traza-b "$DATOS/201801261400.bin" --T 60 \
    --salida "$RES/exacto_25_26_T60.csv" --top 10 --top-salida "$RES/top_25_26.csv" \
    2> "$RES/exacto_25_26_T60.log" &
bin/exacto --traza "$DATOS/201801261400.bin" --traza-b "$DATOS/201801301400.bin" --T 60 \
    --salida "$RES/exacto_26_30_T60.csv" --top 10 --top-salida "$RES/top_26_30.csv" \
    2> "$RES/exacto_26_30_T60.log" &
wait

echo "== 2. sketch: 4 T x 5 semillas (en paralelo)"
n=0
for T in "${TS[@]}"; do
    for S in "${SEMILLAS[@]}"; do
        bin/intervalos --traza "$DATOS/201801261400.bin" --T "$T" --k 512 \
            --sigma "$S" --B 4096 \
            --salida "$RES/int_26_T${T}_s${S}.csv" 2> "$RES/int_26_T${T}_s${S}.log" &
        n=$((n + 1))
        if [ $((n % NC)) -eq 0 ]; then wait; fi
    done
done
wait

echo "== 3. costo del caché (en serie: el throughput debe medirse solo)"
for B in 256 4096 65536; do
    bin/intervalos --traza "$DATOS/201801261400.bin" --T 60 --k 512 --sigma 42 --B "$B" \
        --salida "$RES/phi_T60_B$B.csv" 2> "$RES/phi_T60_B$B.log"
done
# Sin caché es ~5 veces más lento: basta un intervalo (~8 M de paquetes).
bin/intervalos --traza "$DATOS/201801261400.bin" --T 60 --k 512 --sigma 42 --B 0 \
    --limite 8000000 --salida "$RES/phi_T60_B0.csv" 2> "$RES/phi_T60_B0.log"

echo "== 4. comparación entre días (sketches por intervalo)"
for d in 25 26 30; do
    bin/intervalos --traza "$DATOS/201801${d}1400.bin" --T 60 --k 512 --sigma 42 --B 4096 \
        --sketches "$RES/sk_${d}_s42.bin" --salida "$RES/dia_${d}_s42.csv" \
        2> "$RES/dia_${d}_s42.log" &
done
bin/intervalos --traza "$DATOS/201801261400.bin" --T 60 --k 512 --sigma 1234 --B 4096 \
    --sketches "$RES/sk_26_s1234.bin" --salida "$RES/dia_26_s1234.csv" \
    2> "$RES/dia_26_s1234.log" &
wait

echo "== 5. análisis"
python3 scripts/analizar.py
python3 scripts/tabla_phi.py
python3 scripts/comparar_dias.py --exacto "$RES/exacto_25_26_T60.csv" \
    --exacto-log "$RES/exacto_25_26_T60.log" --par "25 vs 26" \
    --tex "$RES/tabla_dias_25_26.tex" \
    --salida "$RES/dias_25_26.csv" \
    "$DATOS/201801251400.bin" "$RES/sk_25_s42.bin" \
    "$DATOS/201801261400.bin" "$RES/sk_26_s42.bin" > /dev/null
python3 scripts/comparar_dias.py --exacto "$RES/exacto_26_30_T60.csv" \
    --exacto-log "$RES/exacto_26_30_T60.log" --par "26 vs 30" \
    --tex "$RES/tabla_dias_26_30.tex" \
    --salida "$RES/dias_26_30.csv" \
    "$DATOS/201801261400.bin" "$RES/sk_26_s42.bin" \
    "$DATOS/201801301400.bin" "$RES/sk_30_s42.bin" > /dev/null
python3 scripts/comparar_dias.py --salida "$RES/dias_25_26_semilla_distinta.csv" \
    "$DATOS/201801251400.bin" "$RES/sk_25_s42.bin" \
    "$DATOS/201801261400.bin" "$RES/sk_26_s1234.bin" > /dev/null

cat "$RES/tabla_dias_25_26.tex" "$RES/tabla_dias_26_30.tex" > "$RES/tabla_dias.tex"

echo "== listo. resultados en $RES/ e informe/main.pdf con 'make informe'"

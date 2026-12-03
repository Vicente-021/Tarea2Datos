# Tarea 2 — Datos

Sketch de Cauchy (Indyk, 2000) para estimar cuánto cambia el tráfico de una red
entre dos intervalos: `‖a − b‖₁`, donde `a` y `b` son los vectores de paquetes
por IP de destino. El sketch resume cada vector en `k` números reales y no
guarda ninguna tabla de IPs.

Tópicos en Grandes Volúmenes de Datos, Tarea 2 2026.

## Compilar

```bash
make          # deja bin/verificar, bin/verificar_cache y bin/pcap2bin
```

Requiere `g++` 13 con C++17 (probado con 13.3.0) y, para los scripts de
análisis, `python3` 3.12 con `numpy` 2.5.3, `matplotlib` 3.11.2 y `pandas`
3.0.6 (`requirements.txt`).

## Datos (no se versionan)

Se usan tres trazas de 15 minutos del MAWI Working Group Traffic Archive,
punto de captura `samplepoint-F`, todas de las 14:00 hora local. Son de
descarga directa, sin registro:

| archivo | tamaño |
|---|---|
| https://mawi.wide.ad.jp/mawi/samplepoint-F/2018/201801251400.pcap.gz | 2 361 632 695 B |
| https://mawi.wide.ad.jp/mawi/samplepoint-F/2018/201801261400.pcap.gz | 2 295 397 126 B |
| https://mawi.wide.ad.jp/mawi/samplepoint-F/2018/201801301400.pcap.gz | 2 066 960 130 B |

Descarga y conversión al formato binario de 24 bytes por paquete (desde la
raíz del repositorio):

```bash
mkdir -p datos
for d in 201801251400 201801261400 201801301400; do
  curl -L -C - --retry 20 --retry-all-errors \
       -o "datos/$d.pcap.gz" \
       "https://mawi.wide.ad.jp/mawi/samplepoint-F/2018/$d.pcap.gz"
  zcat "datos/$d.pcap.gz" | bin/pcap2bin --quiet > "datos/$d.bin"
done
```

`curl -C -` reanuda una descarga cortada. Conviene comprobar que el `.gz` mida
exactamente el tamaño de la tabla antes de convertirlo: si está incompleto,
`zcat` avisa y el `.bin` sale truncado sin que se note.

Los programas leen las trazas desde `datos/` por defecto
(`datos/<AAAAMMDD1400>.bin`). `reproducir.sh` respeta la variable `DATOS` si se
quiere apuntar a otra ruta.

### Comprobaciones

- cada `.bin` debe medir un múltiplo exacto de 24 bytes;
- la duración reportada por los programas debe ser ≈ 900 s (15 min);
- las trazas **no** se suben al repositorio (`datos/` está en `.gitignore`).

## Programas

| programa | qué hace |
|---|---|
| `bin/verificar` | verifica el sketch contra los valores de referencia del enunciado (pesos, consistencia, mediana de `\|C\|`, una IP contra el vacío, linealidad, costo) |
| `bin/verificar_cache` | verifica el caché: exactitud contra el modo sin caché, determinismo, validación de parámetros y `φ_B` |
| `bin/intervalos` | Algoritmo 2: corta la traza en intervalos y estima `L̂_q` y `r̂_q` (sale CSV) |
| `bin/exacto` | referencia exacta `IP→cuenta` por intervalo: `N_q`, `L_q`, `r_q`, memoria y top de IPs (uno o dos días) |
| `bin/pcap2bin` | convierte `.pcap.gz` al formato binario de 24 B (material de la Tarea 1) |
| `verificar.sh` | corre **todas** las comprobaciones de la Actividad 1 en una llamada (compila, `verificar`, `verificar_cache` y el contraste caché/sin caché sobre traza real) |
| `reproducir.sh` | corre **todos** los experimentos y regenera las tablas y figuras del informe |

Y los scripts de análisis:

| script | qué hace |
|---|---|
| `scripts/analizar.py` | une los CSV del sketch con los exactos: tabla de error/p95/desviación y figura `rq_paneles.png` |
| `scripts/tabla_phi.py` | arma la tabla de `φ_B` y throughput |
| `scripts/comparar_dias.py` | compara los sketches guardados de dos trazas (por intervalo y total) |

Ejemplos:

```bash
./bin/verificar
./bin/verificar_cache
./verificar.sh          # todas las comprobaciones de la Actividad 1
```

## Experimentos

```bash
./reproducir.sh                      # compila, corre todo y genera resultados/

DATOS=/otra/ruta ./reproducir.sh     # trazas en otro directorio
TS="10 60" SEMILLAS="42 7" ./reproducir.sh   # corrida reducida (para probar)
PYTHON=.venv/bin/python ./reproducir.sh      # interprete con numpy/matplotlib
```

`reproducir.sh` compila, corre las comprobaciones de la Actividad 1, la
referencia exacta, el barrido de 4 `T` × 5 semillas, el costo del caché, la
comparación entre días, y deja en `resultados/` las tablas (`tabla_error.tex`,
`tabla_phi.tex`, `tabla_dias.tex`) y la figura (`figuras/rq_paneles.png`).
Las variables `TS`, `SEMILLAS`, `NC`, `DATOS`, `RES` y `PYTHON` permiten
ajustar la corrida sin editar el archivo.

Semillas usadas en las cinco repeticiones: `σ ∈ {42, 1234, 2027, 777, 99991}`.
Tamaño de intervalo: `T ∈ {10, 30, 60, 120}` s. Filas del sketch:
`k ∈ {32, 128, 512}` (los tres salen de una corrida con `k = 512`). Caché:
`B = 4096` (32 KiB), y en la tabla de costo `B ∈ {256, 4096, 65536}` más el
caso sin caché.

Los resultados quedan en `resultados/`:

| archivo | contenido |
|---|---|
| `exacto_26_T*.csv` | referencia exacta por intervalo (día 26, un archivo por `T`) |
| `int_26_T*_s*.csv` | estimaciones del sketch (4 `T` × 5 semillas) |
| `exacto_25_26_T60.csv`, `exacto_26_30_T60.csv` | comparación exacta entre días |
| `top_*.csv` | IPs de destino que más aportan al cambio, con protocolo y puertos |
| `phi_T60_B*.csv`/`.log` | costo del caché por `B` |
| `sk_*.bin` | sketches por intervalo guardados para la comparación entre días |
| `tabla_error.*`, `tabla_phi.*`, `dias_*.csv` | tablas del informe |
| `figuras/rq_paneles.png` | figura de `r_q`, un panel por `T` |

Tiempos aproximados en un i5 de 4 núcleos físicos (8 hilos): referencia exacta
~2 min; el barrido de 4 `T` × 5 semillas ~30 min; el costo del caché ~5 min; la
comparación entre días ~8 min; el análisis ~1 min. Total, entre 45 y 60 min.
`verificar.sh` tarda ~1 min.

## Estructura

```
src/cauchy.hpp          Matriz implícita (σ, k) + Sketch (y) + estimador de mediana
src/cache.hpp           Caché de tamaño fijo (4 vías, desalojo de la menor cuenta)
src/pcapbin.hpp         Lector mmap de los .bin de 24 B
src/verificar.cpp       Verificación del sketch
src/intervalos.cpp      Algoritmo 2: intervalos, CSV y sketches guardados
src/exacto.cpp          Referencia exacta por intervalo
src/verificar_cache.cpp Verificación del caché
tools/pcap2bin.cpp      Conversor pcap -> bin (Tarea 1, sin cambios)
scripts/                Análisis: tablas, figuras y comparación entre días
resultados/             CSV, logs y figuras generados
informe/                Informe en LaTeX (make informe)
datos/                  Trazas (no versionadas)
docs/                   Bitácora de decisiones de diseño
```

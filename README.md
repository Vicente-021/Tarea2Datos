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

Requiere `g++` con C++17. Los experimentos y las figuras usan además
`python3` con `numpy` y `matplotlib` (ver `requirements.txt`).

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
| `bin/pcap2bin` | convierte `.pcap.gz` al formato binario de 24 B (material de la Tarea 1) |

Ejemplos:

```bash
./bin/verificar
./bin/verificar_cache
```

## Estructura

```
src/cauchy.hpp          Matriz implícita (σ, k) + Sketch (y) + estimador de mediana
src/cache.hpp           Caché de tamaño fijo (4 vías, desalojo de la menor cuenta)
src/pcapbin.hpp         Lector mmap de los .bin de 24 B
src/verificar.cpp       Verificación del sketch
src/verificar_cache.cpp Verificación del caché
tools/pcap2bin.cpp      Conversor pcap -> bin (Tarea 1, sin cambios)
datos/                  Trazas (no versionadas)
docs/                   Bitácora de decisiones de diseño
```

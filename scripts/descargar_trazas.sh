#!/usr/bin/env bash
# Descarga las tres trazas de MAWI de la Tarea 2 y las convierte a .bin
# con el pcap2bin de la Tarea 1. Se puede relanzar: salta lo ya hecho.
set -u
BASE=https://mawi.wide.ad.jp/mawi/samplepoint-F/2018
P2B=/home/vicente/Documents/U/datos/tarea1/codigo_entregado/codigo_entregado/pcap2bin
cd /home/vicente/Documents/U/datos/tarea2/datos || exit 1

for d in 201801261400 201801251400 201801301400; do
    echo "=== $d  $(date -Is)"
    if [ ! -s "$d.pcap.gz" ]; then
        curl -L -C - --retry 5 --retry-delay 5 -o "$d.pcap.gz" "$BASE/$d.pcap.gz" || exit 1
    fi
    if [ ! -s "$d.bin" ]; then
        zcat "$d.pcap.gz" | "$P2B" > "$d.bin.tmp" && mv "$d.bin.tmp" "$d.bin"
    fi
    ls -l "$d.pcap.gz" "$d.bin"
done
echo "=== listo $(date -Is)"

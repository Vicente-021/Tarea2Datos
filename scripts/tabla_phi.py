#!/usr/bin/env python3
"""Lee los .log de las corridas phi_T60_B*.log y emite la tabla de costo.

Cada log es la linea RESUMEN de `bin/intervalos` con T=60, k=512 y un B dado
(B=0 es sin cache, medido sobre un solo intervalo).
"""
import csv
import os
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(RAIZ, "resultados")
BSS = [256, 4096, 65536, 0]


def resumen(path):
    for linea in open(path):
        if linea.startswith("RESUMEN"):
            return {k: v for k, v in (p.split("=", 1) for p in linea.split()[1:] if "=" in p)}
    return None


filas = []
for B in BSS:
    r = resumen(os.path.join(RES, f"phi_T60_B{B}.log"))
    if not r:
        print(f"falta phi_T60_B{B}.log", file=sys.stderr)
        continue
    filas.append({
        "B": B,
        "phi": float(r["phi"]),
        "kpaq_s": float(r["throughput_pkt_s"]) / 1e3,
        "mem_kib": float(r["mem_cache"]) / 1024.0,
        "paquetes": int(r["paquetes"]),
    })

with open(os.path.join(RES, "tabla_phi.csv"), "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(filas[0].keys()))
    w.writeheader()
    for fila in filas:
        w.writerow({k: (f"{v:.4g}" if isinstance(v, float) else v) for k, v in fila.items()})

with open(os.path.join(RES, "tabla_phi.tex"), "w") as f:
    for fila in filas:
        etiqueta = "sin caché" if fila["B"] == 0 else f"{fila['B']}"
        mem = "$-$" if fila["B"] == 0 else f"{fila['mem_kib']:.0f} KiB"
        f.write(f"{etiqueta} & {100*fila['phi']:.2f} & {fila['kpaq_s']:.0f} & {mem} \\\\\n")

print(f"{'B':>8} {'phi_B':>7} {'kpaq/s':>8} {'mem':>10} {'paquetes':>12}")
for fila in filas:
    etiqueta = "sin caché" if fila["B"] == 0 else str(fila["B"])
    print(f"{etiqueta:>8} {100*fila['phi']:>6.2f}% {fila['kpaq_s']:>8.0f} "
          f"{fila['mem_kib']:>9.0f}K {fila['paquetes']:>12,}")

#!/usr/bin/env python3
"""Lee los .log de las corridas phi8M_T60_*.log y emite la tabla de costo.

Protocolo: los primeros 8 M de paquetes de la traza del 26 (algo mas de un
intervalo de T=60 s), para que la lectura de disco no domine la medicion.
Los cuatro casos se miden con el mismo binario y las mismas condiciones.
"""
import csv
import os
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(RAIZ, "resultados")

# (etiqueta, archivo, vias)
CORRIDAS = [
    ("256", "phi8M_T60_B256", "4"),
    ("4096", "phi8M_T60_B4096", "4"),
    ("65536", "phi8M_T60_B65536", "4"),
    ("4096", "phi8M_T60_B4096_v1", "1"),
    ("sin caché", "phi8M_T60_B0", "--"),
]


def resumen(path):
    for linea in open(path):
        if linea.startswith("RESUMEN"):
            return {k: v for k, v in (p.split("=", 1) for p in linea.split()[1:] if "=" in p)}
    return None


filas = []
for etiqueta, base, vias in CORRIDAS:
    r = resumen(os.path.join(RES, base + ".log"))
    if not r:
        print(f"falta {base}.log", file=sys.stderr)
        continue
    filas.append({
        "B": etiqueta,
        "vias": vias,
        "phi": float(r["phi"]),
        "kpaq_s": float(r["throughput_pkt_s"]) / 1e3,
        "mem_kib": float(r["mem_cache"]) / 1024.0,
        "paquetes": int(r["paquetes"]),
    })

if not filas:
    sys.exit("no hay corridas para tabular")

with open(os.path.join(RES, "tabla_phi.csv"), "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(filas[0].keys()))
    w.writeheader()
    for fila in filas:
        w.writerow({k: (f"{v:.4g}" if isinstance(v, float) else v) for k, v in fila.items()})

with open(os.path.join(RES, "tabla_phi.tex"), "w") as f:
    for fila in filas:
        mem = "$-$" if fila["mem_kib"] == 0 else f"{fila['mem_kib']:.0f} KiB"
        f.write(f"{fila['B']} & {fila['vias']} & {100*fila['phi']:.2f} & "
                f"{fila['kpaq_s']:.0f} & {mem} \\\\\n")

print(f"{'B':>8} {'vias':>4} {'phi_B':>7} {'kpaq/s':>8} {'mem':>10}")
for fila in filas:
    print(f"{fila['B']:>8} {fila['vias']:>4} {100*fila['phi']:>6.2f}% "
          f"{fila['kpaq_s']:>8.0f} {fila['mem_kib']:>9.0f}K")

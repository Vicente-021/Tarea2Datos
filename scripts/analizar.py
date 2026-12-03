#!/usr/bin/env python3
"""Une los CSV de bin/intervalos con los de bin/exacto y produce las tablas
y la figura de la Actividad 2.1.

Entradas (en resultados/):
    exacto_26_T{T}.csv
    int_26_T{T}_s{S}.csv          (S en SEMILLAS)
Salidas:
    tabla_error.csv / tabla_error.tex
    tabla_intervalos.csv
    figuras/rq_paneles.png
"""
import csv
import math
import os
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(RAIZ, "resultados")
FIG = os.path.join(RES, "figuras")
os.makedirs(FIG, exist_ok=True)

TS = [int(x) for x in os.environ.get("TS", "10 30 60 120").split()]
KS = [32, 128, 512]
SEMILLAS = [int(x) for x in os.environ.get("SEMILLAS", "42 1234 2027 777 99991").split()]


def leer(path):
    with open(path) as f:
        return {int(r["q"]): {k: float(v) for k, v in r.items() if k != "q"}
                for r in csv.DictReader(f)}


def resumen(path):
    for linea in open(path):
        if linea.startswith("RESUMEN"):
            return dict(p.split("=", 1) for p in linea.split()[1:] if "=" in p)
    return {}


def main():
    filas = []
    tramos = []

    for T in TS:
        ex = leer(os.path.join(RES, f"exacto_26_T{T}.csv"))
        qs = sorted(ex)

        r = resumen(os.path.join(RES, f"exacto_26_T{T}.log"))
        tramos.append({"T": T, "Q": int(r["Q_a"]), "comparaciones": int(r["comparaciones"]),
                       "D": float(r["D_a"])})

        for k in KS:
            errs, ratios = [], []
            series = []
            for s in SEMILLAS:
                path = os.path.join(RES, f"int_26_T{T}_s{s}.csv")
                if not os.path.exists(path):
                    print(f"falta {path}", file=sys.stderr)
                    continue
                est = leer(path)
                serie = {}
                for q in qs:
                    if q not in est:
                        continue
                    L = ex[q]["L"]
                    Lh = est[q][f"L{k}"]
                    if L <= 0:
                        continue
                    errs.append(abs(Lh - L) / L)
                    ratios.append(Lh / L)
                    serie[q] = Lh / (ex[q]["N_q"] + ex[q]["N_prev"])
                series.append(serie)

            if not errs:
                continue
            errs = np.array(errs)
            ratios = np.array(ratios)
            filas.append({
                "T": T, "k": k, "n": len(errs),
                "err_medio": errs.mean(),
                "err_p95": np.percentile(errs, 95),
                "sd_ratio": ratios.std(ddof=1),
                "sd_teorica": math.pi / (2 * math.sqrt(k)),
                "sesgo": ratios.mean() - 1.0,
            })

        # figura: exacto + banda de estimaciones (k=512)
        if T == TS[0]:
            nfilas = (len(TS) + 1) // 2
            cols = 2 if len(TS) > 1 else 1
            fig, axes = plt.subplots(nfilas, cols, figsize=(5 * cols, 3.1 * nfilas),
                                     sharey=True, squeeze=False)
            axes = axes.ravel()
        ax = axes[TS.index(T)]
        t = [ex[q]["t_inicio_s"] for q in qs]
        rex = [ex[q]["r"] for q in qs]
        ax.plot(t, rex, "k-", lw=1.8, label="exacto")

        series = []
        for s in SEMILLAS:
            path = os.path.join(RES, f"int_26_T{T}_s{s}.csv")
            if os.path.exists(path):
                est = leer(path)
                if all(q in est for q in qs):
                    series.append([est[q]["r512"] for q in qs])
        if series:
            M = np.array(series)
            ax.plot(t, M.mean(axis=0), color="tab:blue", lw=1.2, label="estimado (media)")
            ax.fill_between(t, M.min(axis=0), M.max(axis=0), color="tab:blue", alpha=0.18,
                            label="rango entre semillas")
        ax.set_title(f"$T = {T}$ s")
        ax.set_xlabel("t (s)")
        ax.set_ylim(0, 1)
        ax.grid(alpha=0.25)
    for ax in axes[:len(TS)]:
        if ax.get_subplotspec().colspan.start == 0:
            ax.set_ylabel("$r_q$")
    for ax in axes[len(TS):]:
        ax.axis("off")
    axes[0].legend(fontsize=8, loc="lower left")
    fig.tight_layout()
    fig.savefig(os.path.join(FIG, "rq_paneles.png"), dpi=160)

    with open(os.path.join(RES, "tabla_error.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(filas[0].keys()))
        w.writeheader()
        for fila in filas:
            w.writerow({k: (f"{v:.4g}" if isinstance(v, float) else v) for k, v in fila.items()})

    with open(os.path.join(RES, "tabla_error.tex"), "w") as f:
        for fila in filas:
            f.write(f"{fila['T']} & {fila['k']} & {100*fila['err_medio']:.2f} & "
                    f"{100*fila['err_p95']:.2f} & {100*fila['sd_ratio']:.2f} & "
                    f"{100*fila['sd_teorica']:.2f} \\\\\n")

    with open(os.path.join(RES, "tabla_intervalos.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["T", "Q", "comparaciones", "D"])
        w.writeheader()
        for tramo in tramos:
            w.writerow(tramo)

    print(f"{'T':>4} {'k':>4} {'n':>5} {'err medio':>10} {'p95':>8} {'sd obs':>8} {'sd teor':>8}")
    for fila in filas:
        print(f"{fila['T']:>4} {fila['k']:>4} {fila['n']:>5} "
              f"{100*fila['err_medio']:>9.2f}% {100*fila['err_p95']:>7.2f}% "
              f"{100*fila['sd_ratio']:>7.2f}% {100*fila['sd_teorica']:>7.2f}%")
    print("\nD y comparaciones:")
    for tramo in tramos:
        print(f"  T={tramo['T']:>3}  Q={tramo['Q']:>3}  comparaciones={tramo['comparaciones']:>3}  D={tramo['D']:.3f} s")


if __name__ == "__main__":
    main()

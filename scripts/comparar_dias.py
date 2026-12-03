#!/usr/bin/env python3
"""Compara los sketches por intervalo de dos trazas guardados con
`bin/intervalos --sketches`.

Formato del archivo: "SKCH", u32 k, u64 sigma, u64 T_us, y luego registros
(u32 q, u64 N_q, k doubles) hasta EOF.

Uso:
    comparar_dias.py A.bin SKA.bin B.bin SKB.bin [--exacto CSV] [--salida CSV]

Imprime por intervalo q: L estimado para k = 32, 128 y 512, y r; al final, el
total sobre todos los intervalos cerrados (suma de sketches por linealidad).
"""
import argparse
import csv
import os
import struct
import sys

import numpy as np


def leer(path):
    with open(path, "rb") as f:
        if f.read(4) != b"SKCH":
            sys.exit(f"{path}: no es un archivo de sketches")
        k, sigma, T_us = struct.unpack("<IQQ", f.read(20))
        regs = {}
        while True:
            cab = f.read(12)
            if not cab:
                break
            q, n = struct.unpack("<IQ", cab)
            v = np.frombuffer(f.read(8 * k), dtype="<f8")
            if v.size != k:
                sys.exit(f"{path}: registro truncado en q={q}")
            regs[q] = (n, v.copy())
    return k, sigma, T_us, regs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a"), ap.add_argument("sk_a")
    ap.add_argument("b"), ap.add_argument("sk_b")
    ap.add_argument("--exacto", default=None)
    ap.add_argument("--salida", default=None)
    ap.add_argument("--exacto-log", default=None)
    ap.add_argument("--par", default=None)
    ap.add_argument("--tex", default=None)
    ap.add_argument("--ks", default="32,128,512")
    args = ap.parse_args()

    ka, sa, Ta, ra = leer(args.sk_a)
    kb, sb, Tb, rb = leer(args.sk_b)
    if (ka, Ta) != (kb, Tb):
        sys.exit(f"no comparables: k={ka}/{kb}, T={Ta}/{Tb}")
    if sa != sb:
        print(f"AVISO: semillas distintas ({sa} vs {sb}): la comparación no es válida",
              file=sys.stderr)

    ks = [int(x) for x in args.ks.split(",") if int(x) <= ka]
    qs = sorted(set(ra) & set(rb))

    out = open(args.salida, "w", newline="") if args.salida else sys.stdout
    w = csv.writer(out)
    w.writerow(["q", "t_inicio_s", "N_a", "N_b"]
               + [f"L{k}" for k in ks] + [f"r{k}" for k in ks])

    exacto = {}
    if args.exacto:
        with open(args.exacto) as f:
            for fila in csv.DictReader(f):
                exacto[int(fila["q"])] = fila

    for q in qs:
        na, va = ra[q]
        nb, vb = rb[q]
        d = np.abs(va - vb)
        L = {k: float(np.median(d[:k])) for k in ks}
        den = float(na + nb)
        w.writerow([q, f"{(q-1)*Ta/1e6:.6f}", na, nb]
                   + [f"{L[k]:.10g}" for k in ks]
                   + [f"{L[k]/den:.10g}" if den else "nan" for k in ks])

    sum_a = np.zeros(ka)
    sum_b = np.zeros(kb)
    for _, (_, v) in ra.items():
        sum_a += v
    for _, (_, v) in rb.items():
        sum_b += v
    dtot = np.abs(sum_a - sum_b)
    den = float(sum(n for n, _ in ra.values()) + sum(n for n, _ in rb.values()))
    Lt = {k: float(np.median(dtot[:k])) for k in ks}

    print(f"\nTOTAL  " + "  ".join(
        f"L{k}={Lt[k]:,.0f} r{k}={Lt[k]/den:.6f}" for k in ks), file=sys.stderr)
    print(f"intervalos comparados: {len(qs)}  k={ka}  sigma={sa}  T={Ta/1e6:.0f} s", file=sys.stderr)

    if exacto:
        print(f"\n{'q':>3} {'k':>4} {'L est':>12} {'L exacto':>12} {'err rel':>8}", file=sys.stderr)
        for q in qs:
            if q not in exacto:
                continue
            Lex = float(exacto[q]["L"])
            na, va = ra[q]
            nb, vb = rb[q]
            d = np.abs(va - vb)
            for k in ks:
                Lh = float(np.median(d[:k]))
                print(f"{q:>3} {k:>4} {Lh:>12,.0f} {Lex:>12,.0f} {abs(Lh-Lex)/Lex:>7.2%}",
                      file=sys.stderr)

    if out is not sys.stdout:
        out.close()

    if args.tex:
        total = {}
        if args.exacto_log and os.path.exists(args.exacto_log):
            for linea in open(args.exacto_log):
                if linea.startswith("TOTAL"):
                    total = dict(q.split("=", 1) for q in linea.split()[1:] if "=" in q)
        if total:
            def miles(n):
                return f"{int(round(n)):,}".replace(",", "\\,")

            def decimal(x, d):
                return f"{x:.{d}f}".replace(".", ",")

            Lex, Na, Nb = float(total["L"]), float(total["N_a"]), float(total["N_b"])
            Lh = Lt[512] if 512 in Lt else Lt[ks[-1]]
            dif = abs(Na - Nb)
            fila = (f"{args.par or '?'} & {miles(Lex)} & {miles(Lh)} & {miles(Na + Nb)} & "
                    f"{decimal(float(total['r']), 5)} & {miles(dif)} & "
                    f"{miles(Lex / dif)} \\\\")
            open(args.tex, "w").write(fila + "\n")
            print("fila latex:", fila, file=sys.stderr)


if __name__ == "__main__":
    main()

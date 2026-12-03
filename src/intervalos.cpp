#include "cauchy.hpp"
#include "cache.hpp"
#include "pcapbin.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cinttypes>
#include <cstring>
#include <string>

using namespace cauchy;

namespace {

struct Args {
    std::string traza;
    std::string salida, sketches;
    double T = 60.0;
    uint32_t k = 512;
    uint64_t sigma = 42;
    uint32_t B = 4096;
    uint32_t vias = 4;
    std::size_t limite = 0;
};

//opciones para ejecutar los experimentos
void uso(const char* p) {
    std::fprintf(stderr,
        "uso: %s --traza RUTA.bin [opciones]\n"
        "  --T SEGUNDOS     tamano de intervalo (10, 30, 60, 120)\n"
        "  --k K            filas del sketch (default 512)\n"
        "  --sigma S        semilla (default 42, admite 0x...)\n"
        "  --B B            casillas del cache (0 = sin cache, default 4096)\n"
        "  --vias W         vias por conjunto (default 4)\n"
        "  --salida CSV     archivo de salida (default stdout)\n"
        "  --sketches BIN   guardar el sketch de cada intervalo cerrado\n"
        "  --limite N       procesar a lo mas N paquetes (0 = todos)\n",
        p);
}

//parsear las opciones
Args parsear(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string f = argv[i];
        auto val = [&](const char* n) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "falta valor para %s\n", n);
                std::exit(2);
            }
            return argv[++i];
        };
        if (f == "--traza") a.traza = val("--traza");
        else if (f == "--salida") a.salida = val("--salida");
        else if (f == "--sketches") a.sketches = val("--sketches");
        else if (f == "--T") a.T = std::strtod(val("--T"), nullptr);
        else if (f == "--k") a.k = static_cast<uint32_t>(std::strtoul(val("--k"), nullptr, 10));
        else if (f == "--sigma") a.sigma = std::strtoull(val("--sigma"), nullptr, 0);
        else if (f == "--B") a.B = static_cast<uint32_t>(std::strtoul(val("--B"), nullptr, 10));
        else if (f == "--vias") a.vias = static_cast<uint32_t>(std::strtoul(val("--vias"), nullptr, 10));
        else if (f == "--limite") a.limite = static_cast<std::size_t>(std::strtoull(val("--limite"), nullptr, 10));
        else if (f == "-h" || f == "--help") { uso(argv[0]); std::exit(0); }
        else {
            std::fprintf(stderr, "argumento no reconocido: %s\n", f.c_str());
            uso(argv[0]);
            std::exit(2);
        }
    }
    if (a.traza.empty()) { uso(argv[0]); std::exit(2); }
    if (a.T <= 0) { std::fprintf(stderr, "--T debe ser > 0\n"); std::exit(2); }
    return a;
}

}

int main(int argc, char** argv) {
    const Args a = parsear(argc, argv);
    const uint64_t T_us = static_cast<uint64_t>(std::llround(a.T * 1e6));

    traza::Traza tr(a.traza);
    if (tr.size() == 0) {
        std::fprintf(stderr, "traza vacia: %s\n", a.traza.c_str());
        return 1;
    }

    FILE* out = stdout;
    if (!a.salida.empty()) {
        out = std::fopen(a.salida.c_str(), "w");
        if (!out) { std::perror("fopen salida"); return 1; }
    }

    std::fprintf(out, "q,t_inicio_s,N_q,N_prev,L32,L128,L512,r32,r128,r512\n");

    FILE* fs = nullptr;
    if (!a.sketches.empty()) {
        fs = std::fopen(a.sketches.c_str(), "wb");
        if (!fs) { std::perror("fopen sketches"); return 1; }
        const char magic[4] = {'S', 'K', 'C', 'H'};
        std::fwrite(magic, 1, 4, fs);
        std::fwrite(&a.k, sizeof(a.k), 1, fs);
        std::fwrite(&a.sigma, sizeof(a.sigma), 1, fs);
        std::fwrite(&T_us, sizeof(T_us), 1, fs);
    }

    const Matriz M(a.k, a.sigma);
    Sketch A(M), P(M);
    Cache K(a.B, a.vias);

    const uint64_t t0 = tr.begin()->ts_us;
    uint64_t tmax = t0;
    uint64_t fuera = 0;
    uint64_t prev_ts = t0;
    uint64_t q = 1, NA = 0, NP = 0, comparaciones = 0;
    std::size_t procesados = 0;

    const uint32_t ks[3] = {32u, 128u, 512u};

    const auto t1 = std::chrono::steady_clock::now();

    for (const traza::Registro* r = tr.begin(); r != tr.end(); ++r) {
        if (a.limite != 0 && procesados >= a.limite) break;
        ++procesados;

        if (r->ts_us < prev_ts) ++fuera;
        prev_ts = r->ts_us;
        if (r->ts_us > tmax) tmax = r->ts_us;

        while (r->ts_us > t0 + q * T_us) {
            K.vaciar(A);

            if (q >= 2) {
                double L[3] = {0.0, 0.0, 0.0};
                for (int i = 0; i < 3; ++i)
                    if (ks[i] <= a.k) L[i] = estimar_l1(A, P, ks[i]);

                const double den = static_cast<double>(NA + NP);

                std::fprintf(out, "%" PRIu64 ",%.6f,%" PRIu64 ",%" PRIu64,
                             q, static_cast<double>((q - 1) * T_us) / 1e6, NA, NP);
                for (int i = 0; i < 3; ++i)
                    std::fprintf(out, ",%.17g", ks[i] <= a.k ? L[i] : static_cast<double>(NAN));
                for (int i = 0; i < 3; ++i)
                    std::fprintf(out, ",%.17g",
                                 (ks[i] <= a.k && den > 0) ? L[i] / den : static_cast<double>(NAN));
                std::fprintf(out, "\n");
                ++comparaciones;
            }

            if (fs) {
                const uint32_t q32 = static_cast<uint32_t>(q);
                std::fwrite(&q32, sizeof(q32), 1, fs);
                std::fwrite(&NA, sizeof(NA), 1, fs);
                std::fwrite(A.datos(), sizeof(double), a.k, fs);
            }

            std::swap(A, P);
            NP = NA;
            NA = 0;
            A.reiniciar();
            ++q;
        }

        K.registrar(A, r->dst);
        ++NA;
    }

    const auto t2 = std::chrono::steady_clock::now();
    const double seg = std::chrono::duration<double>(t2 - t1).count();
    const double D = static_cast<double>(tmax - t0) / 1e6;
    const uint64_t Q = static_cast<uint64_t>(std::ceil(D / a.T));
    const uint64_t esperado = Q >= 2 ? Q - 2 : 0;
    const bool ok = (comparaciones == esperado);

    std::fprintf(stderr,
        "RESUMEN traza=%s T=%g k=%u sigma=%" PRIu64 " B=%u vias=%u "
        "Q=%" PRIu64 " comparaciones=%" PRIu64 " esperado=%" PRIu64 " verif=%s "
        "paquetes=%zu D=%.3f tiempo_s=%.3f throughput_pkt_s=%.0f "
        "llamadas=%" PRIu64 " phi=%.6f mem_sketches=%zu mem_cache=%zu fuera_de_orden=%" PRIu64 "\n",
        a.traza.c_str(), a.T, a.k, a.sigma, a.B, a.vias,
        Q, comparaciones, esperado, ok ? "OK" : "FALLA",
        procesados, D, seg, seg > 0 ? static_cast<double>(procesados) / seg : 0.0,
        K.llamadas(), K.phi(),
        static_cast<std::size_t>(2) * a.k * sizeof(double), K.bytes(), fuera);

    if (fs) std::fclose(fs);
    if (out != stdout) std::fclose(out);
    return ok ? 0 : 1;
}

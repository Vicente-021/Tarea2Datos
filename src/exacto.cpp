// src/exacto.cpp -- Referencia exacta: tabla IP -> cuenta por intervalo.
//
// Modos:
//   una traza   : por intervalo q, N_q y L_q = ||x_q - x_{q-1}||_1
//   dos trazas  : por intervalo q (el mismo indice en ambas), ||x_a - x_b||_1,
//                 mas el total sobre los intervalos cerrados y el top de IPs
//                 que mas aportan, caracterizadas por protocolo y puertos.
//
// Sólo se usan los intervalos CERRADOS, igual que el sketch (el ultimo queda
// abierto y no se cuenta).
#include "pcapbin.hpp"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

using Mapa = std::unordered_map<uint32_t, uint32_t>;

namespace {

struct Args {
    std::string traza, traza_b, salida, top_salida;
    double T = 60.0;
    std::size_t limite = 0;
    std::size_t top = 0;
};

void uso(const char* p) {
    std::fprintf(stderr,
        "uso: %s --traza RUTA.bin [opciones]\n"
        "  --traza-b RUTA.bin  segunda traza (modo dos trazas)\n"
        "  --T SEGUNDOS        tamano de intervalo (default 60)\n"
        "  --salida CSV        CSV por intervalo (default stdout)\n"
        "  --top N             caracterizar las N IPs que mas aportan a L\n"
        "  --top-salida CSV    archivo del top (default stdout si --top)\n"
        "  --limite N          procesar a lo mas N paquetes por traza\n",
        p);
}

Args parsear(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string f = argv[i];
        auto val = [&](const char* n) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "falta valor para %s\n", n); std::exit(2); }
            return argv[++i];
        };
        if (f == "--traza") a.traza = val("--traza");
        else if (f == "--traza-b") a.traza_b = val("--traza-b");
        else if (f == "--salida") a.salida = val("--salida");
        else if (f == "--top-salida") a.top_salida = val("--top-salida");
        else if (f == "--T") a.T = std::strtod(val("--T"), nullptr);
        else if (f == "--limite") a.limite = static_cast<std::size_t>(std::strtoull(val("--limite"), nullptr, 10));
        else if (f == "--top") a.top = static_cast<std::size_t>(std::strtoull(val("--top"), nullptr, 10));
        else if (f == "-h" || f == "--help") { uso(argv[0]); std::exit(0); }
        else { std::fprintf(stderr, "argumento no reconocido: %s\n", f.c_str()); uso(argv[0]); std::exit(2); }
    }
    if (a.traza.empty()) { uso(argv[0]); std::exit(2); }
    if (a.T <= 0) { std::fprintf(stderr, "--T debe ser > 0\n"); std::exit(2); }
    return a;
}

struct Estado {
    const traza::Registro* p = nullptr;
    std::size_t n = 0, i = 0;
    uint64_t t0 = 0, tmax = 0, T_us = 0, q = 1;
    uint64_t Nactual = 0, Ncerrada = 0, q_cerrada = 0;
    Mapa actual, cerrada, total;
    uint64_t Ntotal = 0;
};

void iniciar(Estado& s, const traza::Traza& t, uint64_t T_us) {
    s.p = t.begin();
    s.n = t.size();
    s.t0 = t.begin()->ts_us;
    s.tmax = s.t0;
    s.T_us = T_us;
}

// Consume los paquetes del intervalo q y lo cierra.  Devuelve false si la
// traza (o el limite) se acabó antes de poder cerrarlo: ese intervalo queda
// abierto y no se compara.
bool avanzar(Estado& s, std::size_t limite) {
    while (s.i < s.n && (limite == 0 || s.i < limite)) {
        const traza::Registro& r = s.p[s.i];
        if (r.ts_us > s.t0 + s.q * s.T_us) break;
        ++s.actual[r.dst];
        ++s.Nactual;
        if (r.ts_us > s.tmax) s.tmax = r.ts_us;
        ++s.i;
    }
    if (s.i >= s.n || (limite != 0 && s.i >= limite)) return false;

    s.cerrada.swap(s.actual);
    s.actual.clear();
    s.Ncerrada = s.Nactual;
    s.Nactual = 0;
    s.q_cerrada = s.q;
    ++s.q;
    return true;
}

uint64_t dif(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

// ||x_a - x_b||_1 sobre las claves de ambos mapas.
uint64_t distancia(const Mapa& a, const Mapa& b) {
    uint64_t L = 0;
    for (const auto& kv : a) {
        auto it = b.find(kv.first);
        L += dif(kv.second, it == b.end() ? 0u : it->second);
    }
    for (const auto& kv : b)
        if (a.find(kv.first) == a.end()) L += kv.second;
    return L;
}

// Estimación del uso de memoria de un unordered_map: nodos (8 B de enlace +
// 8 B del par) y arreglo de buckets.
std::size_t bytes_mapa(const Mapa& m) {
    return m.size() * 24 + m.bucket_count() * sizeof(void*);
}

void escribir_ip(FILE* f, uint32_t ip) {
    std::fprintf(f, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

struct Carac {
    uint64_t paq = 0;
    uint64_t proto[256] = {};
    std::unordered_map<uint16_t, uint64_t> dport, sport;
};

void contar_carac(Carac& c, const traza::Registro& r) {
    ++c.paq;
    ++c.proto[r.proto];
    ++c.dport[r.dport];
    ++c.sport[r.sport];
}

template <typename M>
std::pair<uint16_t, uint64_t> mas_frecuente(const M& m) {
    uint16_t clave = 0;
    uint64_t mejor = 0;
    for (const auto& kv : m)
        if (kv.second > mejor) { mejor = kv.second; clave = kv.first; }
    return {clave, mejor};
}

} // namespace

int main(int argc, char** argv) {
    const Args a = parsear(argc, argv);
    const uint64_t T_us = static_cast<uint64_t>(std::llround(a.T * 1e6));

    traza::Traza ta(a.traza);
    if (ta.size() == 0) { std::fprintf(stderr, "traza vacia: %s\n", a.traza.c_str()); return 1; }

    FILE* out = stdout;
    if (!a.salida.empty()) {
        out = std::fopen(a.salida.c_str(), "w");
        if (!out) { std::perror("fopen salida"); return 1; }
    }

    Estado A;
    iniciar(A, ta, T_us);

    const auto t_ini = std::chrono::steady_clock::now();
    uint64_t comparaciones = 0, qb = 0;
    double db = 0;
    std::size_t max_entradas = 0, max_bytes = 0;

    if (a.traza_b.empty()) {
        std::fprintf(out, "q,t_inicio_s,N_q,N_prev,L,r\n");

        Mapa anterior;
        uint64_t Nprev = 0;

        while (avanzar(A, a.limite)) {
            max_entradas = std::max(max_entradas, A.cerrada.size());
            max_bytes = std::max(max_bytes, bytes_mapa(A.cerrada));

            if (A.q_cerrada >= 2) {
                const uint64_t L = distancia(anterior, A.cerrada);
                const double den = static_cast<double>(Nprev + A.Ncerrada);
                std::fprintf(out, "%" PRIu64 ",%.6f,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.17g\n",
                             A.q_cerrada, static_cast<double>((A.q_cerrada - 1) * T_us) / 1e6,
                             A.Ncerrada, Nprev, L, den > 0 ? static_cast<double>(L) / den : NAN);
                ++comparaciones;
            }

            anterior.swap(A.cerrada);
            A.cerrada.clear();
            Nprev = A.Ncerrada;
        }
    } else {
        traza::Traza tb(a.traza_b);
        if (tb.size() == 0) { std::fprintf(stderr, "traza vacia: %s\n", a.traza_b.c_str()); return 1; }
        Estado B;
        iniciar(B, tb, T_us);

        std::fprintf(out, "q,t_inicio_s,N_a,N_b,L,r\n");

        while (true) {
            const bool oka = avanzar(A, a.limite);
            const bool okb = avanzar(B, a.limite);
            if (!oka || !okb) break;

            max_entradas = std::max(max_entradas, A.cerrada.size() + B.cerrada.size());
            max_bytes = std::max(max_bytes, bytes_mapa(A.cerrada) + bytes_mapa(B.cerrada));

            if (A.q_cerrada >= 2) {
                const uint64_t L = distancia(A.cerrada, B.cerrada);
                const double den = static_cast<double>(A.Ncerrada + B.Ncerrada);
                std::fprintf(out, "%" PRIu64 ",%.6f,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.17g\n",
                             A.q_cerrada, static_cast<double>((A.q_cerrada - 1) * T_us) / 1e6,
                             A.Ncerrada, B.Ncerrada, L, den > 0 ? static_cast<double>(L) / den : NAN);
                ++comparaciones;
            }

            for (const auto& kv : A.cerrada) A.total[kv.first] += kv.second;
            for (const auto& kv : B.cerrada) B.total[kv.first] += kv.second;
            A.Ntotal += A.Ncerrada;
            B.Ntotal += B.Ncerrada;
            A.cerrada.clear();
            B.cerrada.clear();
        }

        db = static_cast<double>(B.tmax - B.t0) / 1e6;
        qb = static_cast<uint64_t>(std::ceil(db / a.T));

        const uint64_t Ltot = distancia(A.total, B.total);
        const double den = static_cast<double>(A.Ntotal + B.Ntotal);
        std::fprintf(stderr, "TOTAL L=%" PRIu64 " N_a=%" PRIu64 " N_b=%" PRIu64 " r=%.10f entradas_a=%zu entradas_b=%zu mem_totales=%zu\n",
                     Ltot, A.Ntotal, B.Ntotal, den > 0 ? static_cast<double>(Ltot) / den : NAN,
                     A.total.size(), B.total.size(), bytes_mapa(A.total) + bytes_mapa(B.total));

        if (a.top > 0) {
            const std::size_t K = a.top;
            std::vector<std::pair<uint64_t, uint32_t>> todos;
            for (const auto& kv : A.total) {
                auto it = B.total.find(kv.first);
                todos.push_back({dif(kv.second, it == B.total.end() ? 0u : it->second), kv.first});
            }
            for (const auto& kv : B.total)
                if (A.total.find(kv.first) == A.total.end()) todos.push_back({kv.second, kv.first});

            const std::size_t k = std::min(K, todos.size());
            std::partial_sort(todos.begin(), todos.begin() + k, todos.end(),
                              [](const auto& x, const auto& y) { return x.first > y.first; });
            todos.resize(k);

            std::unordered_map<uint32_t, std::size_t> indice;
            std::vector<Carac> carac(k);
            for (std::size_t j = 0; j < k; ++j) indice[todos[j].second] = j;

            const uint64_t lim_a = A.t0 + (A.q - 1) * T_us;
            const uint64_t lim_b = B.t0 + (B.q - 1) * T_us;
            for (const traza::Registro* r = A.p; r != A.p + A.n; ++r) {
                if (r->ts_us > lim_a) break;
                auto it = indice.find(r->dst);
                if (it != indice.end()) contar_carac(carac[it->second], *r);
            }
            for (const traza::Registro* r = B.p; r != B.p + B.n; ++r) {
                if (r->ts_us > lim_b) break;
                auto it = indice.find(r->dst);
                if (it != indice.end()) contar_carac(carac[it->second], *r);
            }

            FILE* ft = stdout;
            if (!a.top_salida.empty()) {
                ft = std::fopen(a.top_salida.c_str(), "w");
                if (!ft) { std::perror("fopen top"); return 1; }
            }
            std::fprintf(ft, "ip,aporte,paq_a,paq_b,proto,dport,dport_paq,sport,sport_paq\n");
            for (std::size_t j = 0; j < k; ++j) {
                const uint32_t ip = todos[j].second;
                auto ia = A.total.find(ip);
                auto ib = B.total.find(ip);
                const bool tiene_a = ia != A.total.end();
                const bool tiene_b = ib != B.total.end();
                uint8_t proto_top = 0;
                uint64_t proto_paq = 0;
                for (int pr = 0; pr < 256; ++pr)
                    if (carac[j].proto[pr] > proto_paq) { proto_paq = carac[j].proto[pr]; proto_top = static_cast<uint8_t>(pr); }
                const auto dp = mas_frecuente(carac[j].dport);
                const auto sp = mas_frecuente(carac[j].sport);
                escribir_ip(ft, ip);
                std::fprintf(ft, ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u,%" PRIu64 ",%u,%" PRIu64 "\n",
                             todos[j].first,
                             static_cast<uint64_t>(tiene_a ? ia->second : 0u), static_cast<uint64_t>(tiene_b ? ib->second : 0u),
                             proto_top, dp.first, dp.second, sp.first, sp.second);
            }
            if (ft != stdout) std::fclose(ft);
        }
    }

    const auto t_fin = std::chrono::steady_clock::now();
    const double seg = std::chrono::duration<double>(t_fin - t_ini).count();

    const double Da = static_cast<double>(A.tmax - A.t0) / 1e6;
    const uint64_t Qa = static_cast<uint64_t>(std::ceil(Da / a.T));
    const uint64_t Qb = qb;
    const double Db = db;
    uint64_t esperado = 0;
    if (a.traza_b.empty()) esperado = Qa >= 2 ? Qa - 2 : 0;
    else {
        const uint64_t qmin = std::min(Qa, Qb);
        esperado = qmin >= 2 ? qmin - 2 : 0;
    }
    const bool ok = comparaciones == esperado;

    std::fprintf(stderr,
        "RESUMEN modo=%s traza=%s T=%g Q_a=%" PRIu64 " Q_b=%" PRIu64 " comparaciones=%" PRIu64 " esperado=%" PRIu64 " verif=%s "
        "D_a=%.3f D_b=%.3f tiempo_s=%.3f mem_max_intervalo=%zu entradas_max=%zu\n",
        a.traza_b.empty() ? "una" : "dos", a.traza.c_str(), a.T, Qa, Qb,
        comparaciones, esperado, ok ? "OK" : "FALLA", Da, Db, seg, max_bytes, max_entradas);

    if (out != stdout) std::fclose(out);
    return ok ? 0 : 1;
}

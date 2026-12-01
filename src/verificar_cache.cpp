// src/verificar_cache.cpp -- Verificación del caché (Actividad 1.2, último punto).
//
// Pruebas con paquetes sintéticos, sin traza:
//   1. Exactitud: construir el sketch con caché y sin caché para el MISMO
//      stream (dividido en intervalos) y comparar los vectores y.  Debe
//      coincidir salvo redondeo; con B=0, bit a bit.
//   2. Determinismo: la misma corrida dos veces da el mismo y y los mismos
//      contadores (el desempate del desalojo no puede depender del azar).
//   3. Validación de parámetros: B y vias inválidos deben fallar al construir.
//   4. Tendencia: phi_B decrece al crecer B, y 4 vías gasta menos que 1.
//
// La prueba con traza real (T=10, B=4096) se agrega cuando el .bin esté listo:
// necesita comparar contra --B 0 sobre un intervalo real.
#include "cache.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <unordered_set>
#include <vector>

using namespace cauchy;

static int fallos = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("  [FALLA] %s (linea %d)\n", #cond, __LINE__); \
            ++fallos;                                                  \
        }                                                              \
    } while (0)

// 80 % de los paquetes van a 200 IPs "pesadas"; 20 % a IPs que aparecen casi
// siempre una sola vez.  Imita la concentración que medimos en MAWI.
static std::vector<uint32_t> generar(std::size_t N) {
    std::vector<uint32_t> v;
    v.reserve(N);
    for (std::size_t t = 0; t < N; ++t) {
        const uint64_t u = mezclar(t);
        if (u % 10 < 8)
            v.push_back(0xC0A80000u + static_cast<uint32_t>((u >> 8) % 200));
        else
            v.push_back(static_cast<uint32_t>(mezclar(t * 0x9E3779B97F4A7C15ull)));
    }
    return v;
}

// max_j |a_j - b_j| / max_j |b_j|
static double dif_rel(const std::vector<double>& a, const double* b, uint32_t k) {
    double num = 0, den = 0;
    for (uint32_t j = 0; j < k; ++j) {
        const double d = std::fabs(a[j] - b[j]);
        if (d > num) num = d;
        if (std::fabs(b[j]) > den) den = std::fabs(b[j]);
    }
    return den > 0 ? num / den : num;
}

struct Cfg {
    uint32_t B, W;
    double phi;
};

int main() {
    const uint32_t k = 128;                 // velocidad: el caché no depende de k
    const std::size_t NI = 5;               // intervalos
    const std::size_t ni = 100000;          // paquetes por intervalo
    const std::size_t N = NI * ni;
    const auto pkt = generar(N);
    const Matriz M(k, 42);

    {
        std::unordered_set<uint32_t> u(pkt.begin(), pkt.end());
        std::printf("stream sintetico: %zu paquetes, %zu IPs distintas, "
                    "%zu intervalos de %zu, k=%u\n", N, u.size(), NI, ni, k);
    }

    // ---- referencia: el sketch "sin caché" de cada intervalo, calculado una vez
    std::vector<std::vector<double>> ref(NI, std::vector<double>(k, 0.0));
    {
        Sketch S(M);
        const auto t1 = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < NI; ++i) {
            for (std::size_t t = i * ni; t < (i + 1) * ni; ++t) S.actualizar(pkt[t], 1.0);
            for (uint32_t j = 0; j < k; ++j) ref[i][j] = S[j + 1];
            S.reiniciar();
        }
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
        std::printf("referencia sin cache: %.2f s (%.2f us por paquete)\n", s, 1e6 * s / N);
    }

    // ------------------------------------------------------------- 1. exactitud
    std::printf("\n=== 1. Exactitud: y con cache vs y sin cache ===\n");
    std::printf("  %6s %2s %8s %14s %9s %10s %10s\n",
                "B", "W", "phi_B", "dif rel max", "tiempo", "memoria", "ocupadas");
    // B=0 es el caso sin cache; (4096,1) es un cache directo, para comparar.
    std::vector<Cfg> cfgs = {
        {0, 4, 0.0}, {4, 4, 0.0}, {8, 4, 0.0}, {256, 4, 0.0},
        {4096, 1, 0.0}, {4096, 4, 0.0}, {65536, 4, 0.0},
    };

    for (Cfg& cfg : cfgs) {
        Cache K(cfg.B, cfg.W);
        Sketch S(M);
        double peor = 0;
        const auto t1 = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < NI; ++i) {
            for (std::size_t t = i * ni; t < (i + 1) * ni; ++t) K.registrar(S, pkt[t]);
            K.vaciar(S);                       // obligatorio antes de comparar
            const double d = dif_rel(ref[i], S.datos(), k);
            if (d > peor) peor = d;
            CHECK(K.ocupadas() == 0);          // Vaciar deja el cache vacio
            S.reiniciar();
        }
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
        cfg.phi = K.phi();
        std::printf("  %6u %2u %7.2f%% %14.2e %8.2fs %8zu B %10zu\n",
                    cfg.B, cfg.W, 100.0 * cfg.phi, peor, s, K.bytes(), K.ocupadas());

        CHECK(K.paquetes() == N);
        if (cfg.B == 0) CHECK(peor == 0.0);    // misma ruta: identico bit a bit
        else            CHECK(peor < 1e-12);
    }

    // ------------------------------------------------------------- 2. determinismo
    std::printf("\n=== 2. Determinismo (misma corrida dos veces) ===\n");
    {
        Cache K1(256, 4), K2(256, 4);
        Sketch S1(M), S2(M);
        for (std::size_t t = 0; t < 50000; ++t) {
            K1.registrar(S1, pkt[t]);
            K2.registrar(S2, pkt[t]);
        }
        K1.vaciar(S1);
        K2.vaciar(S2);
        const bool mismo_y = std::memcmp(S1.datos(), S2.datos(), k * sizeof(double)) == 0;
        const bool mismos_contadores = K1.llamadas() == K2.llamadas() &&
                                       K1.paquetes() == K2.paquetes();
        std::printf("  y identico bit a bit: %s   contadores iguales: %s\n",
                    mismo_y ? "si" : "NO", mismos_contadores ? "si" : "NO");
        CHECK(mismo_y);
        CHECK(mismos_contadores);
    }

    // ------------------------------------------------------------- 3. validacion
    std::printf("\n=== 3. Validacion de parametros ===\n");
    {
        auto falla = [](uint32_t B, uint32_t W) {
            try { Cache c(B, W); (void)c; return false; }
            catch (const std::invalid_argument&) { return true; }
        };
        std::printf("  B=1 (no potencia de 2)   -> %s\n", falla(1, 4) ? "rechaza" : "ACEPTA");
        std::printf("  B=6 (no potencia de 2)   -> %s\n", falla(6, 4) ? "rechaza" : "ACEPTA");
        std::printf("  B=4, vias=8 (B < vias)   -> %s\n", falla(4, 8) ? "rechaza" : "ACEPTA");
        std::printf("  vias=3 (no potencia de 2)-> %s\n", falla(4096, 3) ? "rechaza" : "ACEPTA");
        std::printf("  B=0 (sin cache)          -> %s\n", falla(0, 4) ? "RECHAZA" : "acepta");
        CHECK(falla(1, 4));
        CHECK(falla(6, 4));
        CHECK(falla(4, 8));
        CHECK(falla(4096, 3));
        CHECK(!falla(0, 4));
        CHECK(!falla(4096, 4));
        CHECK(!falla(4096, 1));
    }

    // ------------------------------------------------------------- 4. tendencia
    std::printf("\n=== 4. Tendencia de phi_B ===\n");
    {
        double phi256 = 0, phi65536 = 0, phi1via = 0, phi4vias = 0;
        for (const Cfg& c : cfgs) {
            if (c.B == 256) phi256 = c.phi;
            if (c.B == 4096 && c.W == 4) phi4vias = c.phi;
            if (c.B == 4096 && c.W == 1) phi1via = c.phi;
            if (c.B == 65536) phi65536 = c.phi;
        }
        std::printf("  phi(4096,4v)=%.2f%% < phi(256,4v)=%.2f%%  -> mas B no empeora: %s\n",
                    100 * phi4vias, 100 * phi256, phi4vias <= phi256 ? "si" : "NO");
        std::printf("  phi(4096,4v)=%.2f%% <= phi(4096,1v)=%.2f%% -> 4 vias mejor: %s\n",
                    100 * phi4vias, 100 * phi1via, phi4vias <= phi1via ? "si" : "NO");
        std::printf("  phi(65536,4v)=%.2f%% <= phi(4096,4v)=%.2f%%\n",
                    100 * phi65536, 100 * phi4vias);
        CHECK(phi4vias <= phi256);
        CHECK(phi4vias <= phi1via);
        CHECK(phi65536 <= phi4vias);
    }

    std::printf("\n%s: %d fallo(s)\n", fallos == 0 ? "TODO OK" : "HAY FALLOS", fallos);
    return fallos == 0 ? 0 : 1;
}

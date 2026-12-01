// src/verificar.cpp -- Actividad 1, parte 2: verificación del sketch.
//
// Comprueba, contra el enunciado y contra la teoría:
//   1. Mezclar coincide con el valor de referencia (splitmix64 correcto).
//   2. Entrada(sigma, j, i) coincide con los tres valores publicados.
//   3. La misma (sigma, j, i) entrega siempre el mismo valor.
//   4. mediana(|Cji|) ~ 1 sobre >= 10^6 entradas (es lo que hace válido al
//      estimador: mediana(|Cauchy|) = tan(pi/4) = 1).
//   5. Una IP con cuenta c contra un sketch vacío entrega L ~ c.
//   6. Actualizar(ip, c) == c veces Actualizar(ip, 1): la propiedad de la que
//      depende el caché (sumar la columna una vez multiplicada por c).
//
// Uso: bin/verificar [n_entradas]
#include "cauchy.hpp"

#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <unordered_set>
#include <vector>

using namespace cauchy;

static int fallos = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("  [FALLA] %s (linea %d)\n", #cond, __LINE__);      \
            ++fallos;                                                      \
        }                                                                  \
    } while (0)

// Error relativo entre dos doubles, robusto a cero.
static double rel_err(double a, double b) {
    const double d = std::fabs(a - b);
    const double m = std::max(std::fabs(a), std::fabs(b));
    return m > 0 ? d / m : d;
}

int main(int argc, char** argv) {
    const std::size_t N = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 2000000;

    // ---------------------------------------------------------------- 1
    std::printf("=== 1. Mezclar (splitmix64) ===\n");
    const uint64_t m0 = mezclar(0);
    std::printf("  Mezclar(0) = 0x%016" PRIX64 "  esperado 0xE220A8397B1DCDAF\n", m0);
    CHECK(m0 == 0xE220A8397B1DCDAFull);
    // Biyección: no puede haber colisiones entre entradas distintas.
    {
        bool colision = false;
        uint64_t prev = mezclar(0);
        for (uint64_t z = 1; z < 100000; ++z) {
            const uint64_t v = mezclar(z);
            if (v == prev) colision = true;
            prev = v;
        }
        std::printf("  sin colisiones en 100k entradas consecutivas: %s\n",
                    colision ? "NO" : "si");
        CHECK(!colision);
    }

    // ---------------------------------------------------------------- 2
    std::printf("\n=== 2. Valores de referencia Entrada(42, j, 192.168.0.1) ===\n");
    const uint32_t ip_ref = 0xC0A80001u; // 192.168.0.1
    const double esperado[3] = {-0.889927650, -2.088573016, -26.926917514};
    {
        const Matriz M(512, 42);
        for (uint32_t j = 1; j <= 3; ++j) {
            const double v = M.entrada(j, ip_ref);
            std::printf("  j=%u  obtenido %+.9f   esperado %+.9f   |dif| = %.2e\n",
                        j, v, esperado[j - 1], std::fabs(v - esperado[j - 1]));
            CHECK(std::fabs(v - esperado[j - 1]) < 1e-9);
        }
    }

    // ---------------------------------------------------------------- 3
    std::printf("\n=== 3. Consistencia de Entrada(sigma, j, i) ===\n");
    {
        const Matriz M(128, 2026);
        bool iguales = true;
        for (uint32_t t = 0; t < 1000; ++t) {
            const uint32_t ip = static_cast<uint32_t>(mezclar(t));
            const uint32_t j = 1 + t % M.k();
            const double a = M.entrada(j, ip);
            const double b = M.entrada(j, ip);
            const double c = Matriz(M.k(), M.sigma()).entrada(j, ip); // otra instancia
            iguales &= (a == b) && (a == c); // comparación bit a bit
        }
        std::printf("  1000 tripletas repetidas (y con otra instancia de Matriz): %s\n",
                    iguales ? "identicas" : "DIFIEREN");
        CHECK(iguales);
    }

    // ---------------------------------------------------------------- 4
    std::printf("\n=== 4. mediana(|Cji|) sobre %zu entradas ===\n", N);
    {
        const uint32_t k = 512;
        const Matriz M(k, 42);
        std::vector<double> v;
        v.reserve(N);
        for (std::size_t t = 0; t < N; ++t) {
            const uint32_t ip = static_cast<uint32_t>(mezclar(t + 0x1000));
            const uint32_t j = 1 + static_cast<uint32_t>(t % k);
            v.push_back(std::fabs(M.entrada(j, ip)));
        }
        std::vector<double> copia = v; // mediana() reordena in situ
        const double med = mediana(v);
        // La mediana muestral de |Cauchy| tiene sd asintótica pi/(2*sqrt(N)).
        const double sd = PI / (2.0 * std::sqrt(static_cast<double>(N)));
        std::printf("  mediana = %.6f   (esperado 1)   error rel = %+.3f%%\n",
                    med, 100.0 * (med - 1.0));
        std::printf("  sd teorica de la mediana muestral = %.3f%%  -> |error| < 4 sd: %s\n",
                    100.0 * sd, std::fabs(med - 1.0) < 4 * sd ? "si" : "NO");
        CHECK(std::fabs(med - 1.0) < 4 * sd);
        // Además: mediana de |C| es 1, pero E|C| es infinita; el promedio debe
        // dispararse con N.  Lo reportamos como argumento empírico del informe.
        double suma = 0;
        for (double x : copia) suma += x;
        std::printf("  promedio(|Cji|) = %.2f  (no converge: la cola Cauchy es pesada)\n",
                    suma / static_cast<double>(copia.size()));
    }

    // ---------------------------------------------------------------- 5
    std::printf("\n=== 5. Una IP con cuenta c contra sketch vacío ===\n");
    std::printf("  %4s %6s %12s %14s %10s %10s\n", "k", "sigma", "c", "L estimado", "err rel", "sd teor");
    for (uint32_t k : {32u, 128u, 512u}) {
        for (uint64_t sigma : {42ull, 7ull, 2026ull}) {
            const Matriz M(k, sigma);
            const double c = 1000.0;
            for (double c_i : {1.0, c}) {
                Sketch s(M);
                s.actualizar(ip_ref, c_i);
                Sketch vacio(M);
                const double L = estimar_l1(s, vacio);
                const double sd = PI / (2.0 * std::sqrt(static_cast<double>(k)));
                std::printf("  %4u %6" PRIu64 " %12.0f %14.4f %9.3f%% %9.3f%%\n",
                            k, sigma, c_i, L, 100.0 * rel_err(L, c_i), 100.0 * sd);
                CHECK(rel_err(L, c_i) < 4 * sd);
            }
        }
    }

    // ---------------------------------------------------------------- 6
    std::printf("\n=== 6. Linealidad: Actualizar(ip, c) vs c x Actualizar(ip, 1) ===\n");
    {
        const Matriz M(512, 42);
        const double c = 1000.0;
        Sketch a(M), b(M);
        a.actualizar(ip_ref, c);
        for (int r = 0; r < static_cast<int>(c); ++r) b.actualizar(ip_ref, 1.0);
        double peor = 0, escala = 0;
        for (uint32_t j = 1; j <= M.k(); ++j) {
            peor = std::max(peor, std::fabs(a[j] - b[j]));
            escala = std::max(escala, std::fabs(a[j]));
        }
        std::printf("  max_j |y_c[j] - y_1[j]| / max_j |y_c[j]| = %.3e  (solo redondeo)\n",
                    escala > 0 ? peor / escala : peor);
        CHECK(peor / escala < 1e-12);
    }

    // ---------------------------------------------------------------- 7
    std::printf("\n=== 7. Costo de Actualizar (k = 512, sin caché) ===\n");
    {
        const Matriz M(512, 42);
        Sketch s(M);
        const int n = 20000;
        const auto t1 = std::chrono::steady_clock::now();
        for (int t = 0; t < n; ++t) s.actualizar(static_cast<uint32_t>(mezclar(t)), 1.0);
        const auto t2 = std::chrono::steady_clock::now();
        const double us = std::chrono::duration<double, std::micro>(t2 - t1).count() / n;
        std::printf("  %.3f us por Actualizar  (~%.2f M paquetes/s, 512 tan por paquete)\n",
                    us, 1.0 / us);
    }

    // ---------------------------------------------------------------- 8
    // Rol teórico de Mezclar: la 1-estabilidad exige pesos INDEPENDIENTES,
    // no sólo Cauchy marginalmente.  Si las columnas de dos IPs coinciden,
    // los coeficientes se suman y la escala pasa de |a_i|+|a_j| a |a_i+a_j|.
    // El extremo (todas las IPs comparten columna) degrada el sketch a
    // comparar sólo totales, |N_a - N_b|.
    std::printf("\n=== 8. Independencia entre columnas: ||a-b||_1 vs |Na-Nb| ===\n");
    {
        // Ejemplo de la seccion 3.2 del enunciado:
        //   lunes  IP1=5, IP2=3, IP3=0 ; martes IP1=2, IP2=0, IP3=4
        //   ||a-b||_1 = |3| + |3| + |-4| = 10      |N_a-N_b| = |8-6| = 2
        const double exacto = 10.0, solo_totales = 2.0;
        const Matriz M(512, 42);
        const uint32_t ip1 = 0xC0A80001u, ip2 = 0xC0A80002u, ip3 = 0xC0A80003u;

        Sketch a(M), b(M);
        a.actualizar(ip1, 5); a.actualizar(ip2, 3);
        b.actualizar(ip1, 2); b.actualizar(ip3, 4);
        const double bien = estimar_l1(a, b);

        // Degenerado: una única columna para todas las IPs (i = 0 siempre).
        Sketch ad(M), bd(M);
        ad.actualizar(0, 8.0); // N_a
        bd.actualizar(0, 6.0); // N_b
        const double degen = estimar_l1(ad, bd);

        std::printf("  exacto ||a-b||_1            = %8.3f\n", exacto);
        std::printf("  estimado con columnas indep = %8.3f   (err %+.2f%%)\n",
                    bien, 100.0 * (bien / exacto - 1.0));
        std::printf("  estimado con columna unica  = %8.3f   (eso es |Na-Nb| = %.0f)\n",
                    degen, solo_totales);
        std::printf("  -> sin independencia el sketch no ve QUE IP cambio, solo CUANTO\n");
        CHECK(std::fabs(bien - exacto) < 4 * (PI / (2 * std::sqrt(512.0))) * exacto);
        CHECK(std::fabs(degen - solo_totales) < 0.2 * solo_totales);
    }

    // ---------------------------------------------------------------- 9
    // Rol de s = Mezclar(sigma): sin ese premix, sigma ^ j es pequeño y las
    // semillas "distintas" (1, 2, 3, ...) comparten filas: repetir el
    // experimento con otra semilla NO daría un experimento independiente.
    std::printf("\n=== 9. Rol de s = Mezclar(sigma) en la Matriz ===\n");
    {
        const int S = 200;
        const std::size_t total = static_cast<std::size_t>(S) * 512;
        for (int modo = 0; modo < 2; ++modo) {
            std::unordered_set<uint64_t> G;
            for (uint64_t sigma = 1; sigma <= static_cast<uint64_t>(S); ++sigma) {
                const uint64_t s = modo ? mezclar(sigma) : sigma;
                for (uint32_t j = 1; j <= 512; ++j) G.insert(mezclar(s ^ j));
            }
            std::printf("  %-28s: %6zu g distintas de %zu pares (reuso %.1fx)\n",
                        modo ? "con s = Mezclar(sigma)" : "con s = sigma (sin premix)",
                        G.size(), total, static_cast<double>(total) / G.size());
            if (modo) CHECK(G.size() == total);            // biyección
            else      CHECK(G.size() * 10 < total);        // colapso estructural
        }
        // El caso concreto del enunciado: XOR es conmutativo, así que
        // (sigma=1, j=2) y (sigma=2, j=1) dan la MISMA fila sin premix.
        const uint64_t s1 = 1, s2 = 2;
        const uint32_t j1 = 2, j2 = 1;
        CHECK(mezclar(s1 ^ j1) == mezclar(s2 ^ j2));
        CHECK(mezclar(mezclar(s1) ^ j1) != mezclar(mezclar(s2) ^ j2));
    }

    std::printf("\n%s: %d fallo(s)\n", fallos == 0 ? "TODO OK" : "HAY FALLOS", fallos);
    return fallos == 0 ? 0 : 1;
}

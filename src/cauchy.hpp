// src/cauchy.hpp -- Sketch de Cauchy de Indyk (Algoritmo 1 del enunciado).
//
// La matriz C (k x n) NO se almacena: queda definida implícitamente por
//     C[j][i] = entrada(sigma, j, i)
// y se regenera cuando hace falta.
//
//   Matriz : todo lo que depende de (k, sigma).  Inmutable y compartida por
//            todos los sketches que se vayan a comparar entre sí.
//   Sketch : el vector y (el estado, 2k doubles para dos intervalos).
//
// Esa separación es la que hace explícito que dos sketches sólo se
// pueden comparar si tienen el mismo k y la misma sigma
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace cauchy {

// fijamos el valor de pi
inline constexpr double PI = 3.14159265358979323846264338327950288;

// Mezclar
// Finalizador de SplitMix64 Algoritmo 1 línea 1.
//
// Todo el cálculo es módulo 2^64. En C++ la aritmética de un entero unsigned está definida como
// reducción módulo 2^N, de modo que los bits que pasan de 64 se descartan
// solos. Por eso no hace falta usar __int128:
//
// El tipo debe ser uint64_t, o sea exactamente 64 bits:
//  - con int64_t el desbordamiento sería comportamiento indefinido
inline uint64_t mezclar(uint64_t z) {
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// ---------------------------------------------------------------- Matriz
// Representa C sin guardarla.  Lo único que se guarda es la semilla por fila
// g[j] (k enteros de 64 bits = 4 KiB con k = 512).
//
// s = Mezclar(sigma) y
// g = Mezclar(s ^ j)
//
// no dependen del paquete ni de y, sólo de (sigma, j).
// Memoizarlos evita 2 de las 3
// llamadas a Mezclar por (paquete, fila).
class Matriz {
public:
    Matriz(uint32_t k, uint64_t sigma): k_(k), sigma_(sigma), g_(k) {
        if (k == 0) throw std::invalid_argument("k debe ser >= 1");
        const uint64_t s = mezclar(sigma); // super-semilla para generar las otras k semillas
        for (uint32_t j = 0; j < k; ++j)
            g_[j] = mezclar(s ^ static_cast<uint64_t>(j + 1)); // fila j+1: 1-based
    }

    uint32_t k() const { return k_; }
    uint64_t sigma() const { return sigma_; }

    // C[j][i], con j en 1..k (igual que el pseudocódigo).
    // Las filas se numeran desde 1 a propósito usar 0-based cambiaría TODOS los pesos
    // y no coincidiría con los valores de referencia del enunciado.
    double entrada(uint32_t j, uint32_t ip) const {
        const uint64_t h = mezclar(g_[j - 1] ^ static_cast<uint64_t>(ip));
        // u = (floor(h / 2^12) + 1/2) * 2^-52  (Algoritmo 1, línea 11)
        //   + 0.5    : centra la celda -> u nunca vale 0 ni 1, y tan() es finita
        //   * 2^-52  : escala exacta (potencia de dos, no redondea)
        const double u = (static_cast<double>(h >> 12) + 0.5) * 0x1p-52;
        return std::tan(PI * (u - 0.5));
    }

    // Columna completa de una IP, para verificaciones y para el caché.
    void columna(uint32_t ip, double* out) const {
        for (uint32_t j = 1; j <= k_; ++j) out[j - 1] = entrada(j, ip);
    }

private:
    uint32_t k_;
    uint64_t sigma_;
    std::vector<uint64_t> g_; // semilla de cada fila
};

// ----------------------------------------------------------------- Sketch
// S = (y, k, sigma) del enunciado.  y vive en un vector propio; k y sigma
// viven en la Matriz compartida.
class Sketch {
public:
    explicit Sketch(const Matriz& M) : M_(&M), y_(M.k(), 0.0) {}

    const Matriz& matriz() const { return *M_; }
    uint32_t k() const { return M_->k(); }
    uint64_t sigma() const { return M_->sigma(); }

    const double* datos() const { return y_.data(); }
    double* datos() { return y_.data(); }
    double& operator[](uint32_t j) { return y_[j - 1]; }      // 1-based
    double operator[](uint32_t j) const { return y_[j - 1]; }

    // Actualizar(S, i, c): suma c veces la columna de la IP i (línea 21).
    // El caso c == 1 es el del stream; c > 1 lo usa el caché.
    void actualizar(uint32_t ip, double c = 1.0) {
        const uint32_t k = M_->k();
        double* y = y_.data();
        for (uint32_t j = 1; j <= k; ++j) y[j - 1] += c * M_->entrada(j, ip);
    }

    // Poner y en ceros conservando (k, sigma), como en la línea 13.
    void reiniciar() { std::fill(y_.begin(), y_.end(), 0.0); }

private:
    const Matriz* M_;
    std::vector<double> y_;
};

// -------------------------------------------------------------- Estimador
// Mediana de un vector, in situ.  Para k par (32, 128, 512) usamos la
// definición estándar: promedio de los dos valores centrales.  Es la misma
// que usa numpy.median, para que las figuras y el informe coincidan.
inline double mediana(std::vector<double>& v) {
    const std::size_t n = v.size();
    if (n == 0) throw std::invalid_argument("mediana de un vector vacío");
    const std::size_t m = n / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    const double hi = v[m];
    if (n % 2 == 1) return hi;
    const double lo = *std::max_element(v.begin(), v.begin() + m);
    return 0.5 * (lo + hi);
}

// EstimarDistancia(Sa, Sb): mediana_j |ya[j] - yb[j]|  (líneas 24-31).
//
// k_usado permite usar sólo las primeras k_usado filas.  Es válido porque
// Entrada(sigma, j, i) no depende de k: las primeras k' filas de un sketch de
// k filas son exactamente un sketch de k' filas (nota del enunciado).  Así un
// solo recorrido con k = 512 sirve también para k = 128 y k = 32.
inline double estimar_l1(const Sketch& a, const Sketch& b, uint32_t k_usado = 0) {
    if (a.k() != b.k() || a.sigma() != b.sigma())
        throw std::invalid_argument("los sketches no comparten (k, sigma)");
    const uint32_t k = k_usado ? k_usado : a.k();
    if (k > a.k()) throw std::invalid_argument("k_usado > k");
    std::vector<double> d(k);
    for (uint32_t j = 1; j <= k; ++j) d[j - 1] = std::fabs(a[j] - b[j]);
    return mediana(d);
}

} // namespace cauchy

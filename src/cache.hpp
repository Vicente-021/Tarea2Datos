// src/cache.hpp -- Caché de tamaño fijo para el sketch de Cauchy (Sección 3.7).
//
// El problema que resuelve: Actualizar cuesta k tangentes (13,9 us con k=512),
// y el tráfico se concentra en pocas IPs.  Por linealidad,
//     y += c * C_.,i   ==   sumar C_.,i  c veces
// así que basta acumular la cuenta de cada IP y llamar a Actualizar una sola
// vez con c > 1.
//
// DISEÑO: asociativo por conjuntos, W vías, write-back, desalojo de la MENOR
// CUENTA del conjunto (desempate: índice menor).
//
//   ncj   = B / W conjuntos de W casillas           (B potencia de 2, W potencia de 2)
//   conj  = mezclar(ip) & (ncj - 1)                (hash independiente de sigma)
//   casilla: (ip, cuenta) de 8 bytes, cuenta == 0 significa LIBRE
//
// Desalojar la menor cuenta (y no el más viejo, como LRU) es lo correcto aquí:
// cada llamada a Actualizar corresponde a una casilla que se bota, así que
// botar la de menor cuenta es botar la que menos paquetes agrupó.  Un heavy
// hitter nunca sale mientras haya un ratón en su conjunto.
//
// INVARIANTE (lo que hay que demostrar en el informe).  Sea R el multiconjunto
// de paquetes registrados hasta ahora y x_R sus cuentas por IP:
//
//     y  +  sum_{v en K}  cuenta(v) * C_.,ip(v)  =  C * x_R
//
// Preservación:
//   - acierto / instalación: suman 1*C_.,i a ambos lados (y no cambia, x_R
//     gana un paquete en i);
//   - desalojo: Actualizar(ip_v, c) mueve c*C_.,ip_v del caché a y; la suma
//     del lado izquierdo no cambia, y luego se instala la IP nueva con 1;
//   - Vaciar: vuelca todo lo pendiente y deja el segundo término en 0, de
//     donde y = C * x_R.  Es decir, tras Vaciar el sketch es el mismo que se
//     obtendría con Actualizar(i, 1) por paquete, salvo redondeo de double.
//
// B == 0 significa "sin caché": registrar hace S.actualizar(ip, 1) directo.
// Así el caso base del enunciado sale del mismo binario.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "cauchy.hpp"

namespace cauchy {

class Cache {
public:
    explicit Cache(uint32_t B, uint32_t vias = 4) : B_(B), vias_(vias) {
        //condiciones para valores de B y W
        if (vias_ == 0 || (vias_ & (vias_ - 1)) != 0)
            throw std::invalid_argument("vias debe ser potencia de 2 (1, 2, 4, ...)");
        if (B_ != 0) {
            if ((B_ & (B_ - 1)) != 0)
                throw std::invalid_argument("B debe ser potencia de 2");
            if (B_ < vias_)
                throw std::invalid_argument("B debe ser >= vias");
        }
        //valores que se calculan a partir de B y W
        ncj_ = B_ ? B_ / vias_ : 0;
        masc_ = ncj_ ? ncj_ - 1 : 0;
        //guardando espacio
        ip_.assign(B_, 0);
        cuenta_.assign(B_, 0);
    }

    uint32_t B() const { return B_; }
    uint32_t vias() const { return vias_; }
    uint32_t conjuntos() const { return ncj_; }

    // Registrar(S, K, i): un paquete de la IP i.
    void registrar(Sketch& S, uint32_t ip) {

        ++paquetes_;                      //llevamos la cuenta total de paquetes
        if (B_ == 0) {                    // sin caché
            S.actualizar(ip, 1.0);
            ++llamadas_;                  //llevamos la cuenta de las llamadas
            return;
        }

        const uint32_t base = (mezclar(ip) & masc_) * vias_;
        uint32_t libre = B_;              // B_ = ninguno

        // Un solo recorrido de las W vías: buscar acierto y recordar la libre.
        for (uint32_t w = 0; w < vias_; ++w) {
            const uint32_t i = base + w;
            if (cuenta_[i] == 0) {
                if (libre == B_) libre = i;
            } else if (ip_[i] == ip) {    // acierto
                ++cuenta_[i];
                return;
            }
        }

        if (libre != B_) {                // hay vía libre: instalar
            ip_[libre] = ip;
            cuenta_[libre] = 1;
            return;
        }

        // Conjunto lleno: desalojar la menor cuenta (empate: vía menor).
        uint32_t victima = base;
        for (uint32_t w = 1; w < vias_; ++w)
            if (cuenta_[base + w] < cuenta_[victima]) victima = base + w;

        S.actualizar(ip_[victima], static_cast<double>(cuenta_[victima]));
        ++llamadas_;
        ip_[victima] = ip;
        cuenta_[victima] = 1;
    }

    // Vaciar(S, K): vuelca todo lo pendiente y deja el caché vacío.
    void vaciar(Sketch& S) {
        for (uint32_t i = 0; i < B_; ++i) {
            if (cuenta_[i] == 0) continue;
            S.actualizar(ip_[i], static_cast<double>(cuenta_[i]));
            ++llamadas_;
            cuenta_[i] = 0;
        }
    }

    // Contadores para phi_B = llamadas a Actualizar / paquetes.
    // Cuentan tanto los desalojos como las llamadas de Vaciar.
    uint64_t llamadas() const { return llamadas_; }
    uint64_t paquetes() const { return paquetes_; }
    double phi() const {
        return paquetes_ ? static_cast<double>(llamadas_) / static_cast<double>(paquetes_) : 0.0;
    }

    // Memoria de la tabla: B casillas de 8 bytes (ip + cuenta).
    std::size_t bytes() const { return static_cast<std::size_t>(B_) * 8; }

    // Sólo para pruebas.
    std::size_t ocupadas() const {
        std::size_t n = 0;
        for (uint32_t c : cuenta_) n += (c != 0);
        return n;
    }
    std::size_t libres() const { return B_ - ocupadas(); }

private:
    uint32_t B_;                      // casillas totales
    uint32_t vias_;                   // W
    uint32_t ncj_;                    // conjuntos = B / W
    uint32_t masc_;                   // ncj - 1
    std::vector<uint32_t> ip_;        // clave de cada casilla
    std::vector<uint32_t> cuenta_;    // 0 = libre
    uint64_t llamadas_ = 0;
    uint64_t paquetes_ = 0;
};

} // namespace cauchy

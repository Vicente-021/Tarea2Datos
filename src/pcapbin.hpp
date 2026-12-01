// src/pcapbin.hpp -- Lector de las trazas .bin producidas por pcap2bin.
//
// El formato lo fija pcap2bin de la Tarea 1: registros de 24 bytes, sin
// cabecera, little-endian, uno por paquete IPv4.  Aquí sólo se mapea el
// archivo en memoria y se recorre como un arreglo de structs; no se parsea
// nada, que es justo la razón de existir de pcap2bin.
//
//   offset  tipo      campo
//      0    uint64_t  ts_us    microsegundos desde epoch
//      8    uint32_t  src      IPv4 origen  (uint32 canónico)
//     12    uint32_t  dst      IPv4 destino (uint32 canónico)
//     16    uint16_t  sport
//     18    uint16_t  dport
//     20    uint16_t  len
//     22    uint8_t   proto
//     23    uint8_t   flags
#pragma once

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace traza {

#pragma pack(push, 1)
struct Registro {
    uint64_t ts_us;
    uint32_t src;
    uint32_t dst;
    uint16_t sport;
    uint16_t dport;
    uint16_t len;
    uint8_t  proto;
    uint8_t  flags;
};
#pragma pack(pop)

static_assert(sizeof(Registro) == 24, "el registro debe ocupar exactamente 24 bytes");

// Bits de Registro::flags (ver pcap2bin.cpp).
enum : uint8_t {
    F_SYN = 1u << 0, F_ACK = 1u << 1, F_FIN = 1u << 2, F_RST = 1u << 3,
    F_SINTETICO = 1u << 4, F_IPV6 = 1u << 5
};

// Vista de sólo lectura sobre el archivo .bin completo.
class Traza {
public:
    explicit Traza(const std::string& ruta) {
        fd_ = ::open(ruta.c_str(), O_RDONLY);
        if (fd_ < 0)
            throw std::runtime_error("no se pudo abrir '" + ruta + "': " + std::strerror(errno));

        struct stat st {};
        if (::fstat(fd_, &st) != 0)
            throw std::runtime_error("fstat falló en '" + ruta + "': " + std::strerror(errno));
        if (st.st_size % static_cast<off_t>(sizeof(Registro)) != 0)
            throw std::runtime_error("'" + ruta + "' no es un .bin de pcap2bin "
                                     "(tamaño no múltiplo de 24 bytes)");
        bytes_ = static_cast<std::size_t>(st.st_size);
        n_ = bytes_ / sizeof(Registro);

        if (bytes_ > 0) {
            void* p = ::mmap(nullptr, bytes_, PROT_READ, MAP_PRIVATE, fd_, 0);
            if (p == MAP_FAILED)
                throw std::runtime_error("mmap falló en '" + ruta + "': " + std::strerror(errno));
            base_ = static_cast<const Registro*>(p);
            // El recorrido es estrictamente secuencial: avisamos al kernel.
            ::madvise(const_cast<Registro*>(base_), bytes_, MADV_SEQUENTIAL);
        }
    }

    ~Traza() {
        if (base_) ::munmap(const_cast<Registro*>(base_), bytes_);
        if (fd_ >= 0) ::close(fd_);
    }

    Traza(const Traza&) = delete;
    Traza& operator=(const Traza&) = delete;

    const Registro* begin() const { return base_; }
    const Registro* end() const { return base_ + n_; }
    std::size_t size() const { return n_; }
    std::size_t bytes() const { return bytes_; }

private:
    int fd_ = -1;
    const Registro* base_ = nullptr;
    std::size_t n_ = 0;
    std::size_t bytes_ = 0;
};

} // namespace traza

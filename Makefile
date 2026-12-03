CXX      ?= g++
CXXFLAGS ?= -O2 -march=native -std=c++17 -Wall -Wextra
BIN      := bin

.PHONY: all clean informe
all: $(BIN)/verificar $(BIN)/verificar_cache $(BIN)/intervalos $(BIN)/exacto $(BIN)/pcap2bin

$(BIN):
	mkdir -p $@

# Experimentos y verificaciones: dependen de los headers del sketch.
$(BIN)/%: src/%.cpp src/cauchy.hpp src/cache.hpp src/pcapbin.hpp | $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $<

# Conversor de trazas (material de la Tarea 1, sin cambios).
$(BIN)/pcap2bin: tools/pcap2bin.cpp | $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -rf $(BIN)

informe:
	cd informe && latexmk -pdf -interaction=nonstopmode -quiet main.tex

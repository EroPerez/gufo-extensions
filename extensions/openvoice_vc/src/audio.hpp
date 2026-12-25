// Audio mono para la conversion de voz: leer WAV, mezclar canales y trocear.
#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace openvoice_ext {

struct Audio {
  std::vector<float> samples;  // mono
  int rate = 0;
  double seconds() const {
    return rate > 0 ? static_cast<double>(samples.size()) / rate : 0.0;
  }
};

// PCM de 16, 24 o 32 bits y float de 32 bits; mezcla a mono.
bool ParseWav(std::span<const unsigned char> bytes, Audio* out,
              std::string* error);

// Base64 estandar; admite espacios y saltos de linea.
bool DecodeBase64(const std::string& text, std::vector<unsigned char>* out);

// Longitudes de los trozos (suman `samples.size()`), cortando por la parte mas
// silenciosa. Ninguno pasa de `max_seconds` y ninguno queda por debajo de 1 s
// salvo que todo el audio sea mas corto.
std::vector<std::size_t> SplitLengths(std::span<const float> samples, int rate,
                                      double max_seconds);

}  // namespace openvoice_ext

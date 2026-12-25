// Division de textos largos en trozos que caben en una llamada del motor.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace neutts_ext {

// Numero de caracteres (puntos de codigo) de un texto UTF-8.
std::size_t CodePoints(std::string_view text);

// Trozos de como mucho `max_chars` caracteres, cortados por este orden de
// preferencia: fin de frase, coma, espacio y, si no queda otra, entre
// caracteres. Los trozos que solo tienen puntuacion se descartan; los demas
// simbolos los juzga el motor.
std::vector<std::string> SplitText(std::string_view text, std::size_t max_chars);

}  // namespace neutts_ext

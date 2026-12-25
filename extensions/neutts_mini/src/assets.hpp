// Las voces de serie y los datos del front-end de texto van dentro del modulo
// (`gufo extension install` solo copia el .so) y se vuelcan a una carpeta de
// cache la primera vez.
#pragma once

#include <filesystem>
#include <string>

namespace neutts_ext {

// Devuelve la carpeta con `voices/` y los datos (`base/`, `english/`, ...), o
// una ruta vacia y el motivo en `error`.
std::filesystem::path ExtractAssets(std::string* error);

}  // namespace neutts_ext

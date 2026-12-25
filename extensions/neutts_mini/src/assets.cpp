#include "assets.hpp"

#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unistd.h>

#include "neutts_assets_table.hpp"  // generado por extension.cmake

namespace neutts_ext {
namespace {

namespace fs = std::filesystem;

bool WriteAll(const fs::path& root, std::string* error) {
  for (const Asset& asset : kAssets) {
    const fs::path path = root / asset.name;
    const auto size = static_cast<std::size_t>(asset.end - asset.begin);
    std::error_code ec;
    if (fs::file_size(path, ec) == size && !ec) continue;
    fs::create_directories(path.parent_path(), ec);
    // A un temporal y renombrando: otro proceso nunca ve medio archivo.
    const fs::path tmp = path.string() + ".tmp" + std::to_string(::getpid());
    {
      std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char*>(asset.begin),
                static_cast<std::streamsize>(size));
      if (!out.flush()) {
        *error = "cannot write " + tmp.string();
        fs::remove(tmp, ec);
        return false;
      }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
      *error = "cannot write " + path.string() + ": " + ec.message();
      fs::remove(tmp, ec);
      return false;
    }
  }
  return true;
}

fs::path CacheRoot() {
  if (const char* dir = std::getenv("NEUTTS_MINI_CACHE_DIR"); dir && *dir)
    return dir;
  if (const char* dir = std::getenv("XDG_CACHE_HOME"); dir && *dir)
    return fs::path(dir) / "gufo" / "neutts_mini";
  if (const char* dir = std::getenv("HOME"); dir && *dir)
    return fs::path(dir) / ".cache" / "gufo" / "neutts_mini";
  return {};
}

}  // namespace

std::filesystem::path ExtractAssets(std::string* error) {
  static std::mutex mutex;
  const std::lock_guard<std::mutex> lock(mutex);

  if (const fs::path root = CacheRoot(); !root.empty()) {
    const fs::path dir = root / kAssetsHash;
    if (WriteAll(dir, error)) return dir;
  }
  // Sin cache escribible: una carpeta privada del proceso (mkdtemp, para no
  // confiar en una ruta predecible de /tmp).
  // Se borra al salir el proceso (o descargarse el modulo), cuando ya no queda
  // ningun motor; la cache persistente no se toca.
  static struct Fallback {
    fs::path path;
    ~Fallback() {
      std::error_code ignored;
      if (!path.empty()) fs::remove_all(path, ignored);
    }
  } fallback;
  if (fallback.path.empty()) {
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path(ec);
    if (ec) {
      *error = "cannot find a temporary folder: " + ec.message();
      return {};
    }
    std::string pattern = (tmp / "neutts_mini-XXXXXX").string();
    if (::mkdtemp(pattern.data()) == nullptr) {
      *error = "cannot create a temporary folder for the voices";
      return {};
    }
    fallback.path = pattern;
  }
  return WriteAll(fallback.path, error) ? fallback.path : fs::path{};
}

}  // namespace neutts_ext

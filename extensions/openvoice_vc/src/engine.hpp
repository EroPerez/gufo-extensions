// Conversion de voz con audio.cpp: la voz de `source` pasa a sonar como la del
// hablante de `target`, con las mismas palabras.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio.hpp"

struct audiocpp_registry;
struct audiocpp_model;
struct audiocpp_session;

namespace openvoice_ext {

inline constexpr int kOutputRate = 22050;

// El fichero .gguf del convertidor dentro de `model_root` (o el propio
// fichero); vacio si no esta.
std::filesystem::path FindModel(const std::filesystem::path& model_root);

// Devuelve false para parar: lo pide el cliente.
using Progress = std::function<bool(std::size_t done, std::size_t total)>;

class Engine {
public:
  static std::unique_ptr<Engine> Open(const std::filesystem::path& model_root,
                                      std::string* error);
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // `out` queda en mono a kOutputRate.
  bool Convert(const Audio& source, const Audio& target, std::uint64_t seed,
               double temperature, const Progress& progress,
               std::vector<float>* out, std::string* error);

private:
  Engine() = default;
  audiocpp_registry* registry_ = nullptr;
  audiocpp_model* model_ = nullptr;
  audiocpp_session* session_ = nullptr;
  std::mutex mutex_;
};

}  // namespace openvoice_ext

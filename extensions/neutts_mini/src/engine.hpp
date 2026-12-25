// NeuTTS Mini 1 sobre libneutts (el motor oficial de Neuphonic), sin nada de
// Gufo: idiomas, voces de serie, clonacion, textos largos y cancelacion.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

extern "C" {
typedef struct neutts_model neutts_model;
typedef struct neutts_voice neutts_voice;
}

namespace neutts_ext {

inline constexpr std::string_view kBackboneFile = "neutts-backbone-q8_0.gguf";
inline constexpr std::string_view kDecoderFile = "neutts-decoder-q8_0.gguf";
inline constexpr std::string_view kEncoderFile =
    "neutts-voice-encoder-q8_0.gguf";
inline constexpr int kSampleRate = 24000;

struct Request {
  std::string text;
  // Una voz de serie, "auto" o vacio (la primera del idioma). Se ignora si hay
  // audio de referencia.
  std::string voice;
  // "es", "spanish", "en-GB", "es-MX"... Vacio, "auto" o "english" (lo que
  // pone Gufo cuando la peticion no dice idioma): el de la voz.
  std::string language;
  std::uint64_t seed = 42;
  // Clonacion: audio mono en [-1, 1] y lo que se dice en el.
  std::span<const float> reference;
  int reference_rate = 0;
  std::string reference_text;
};

// Recibe audio a 24 kHz segun se genera; devolver false detiene la sintesis.
using AudioSink = std::function<bool(std::span<const float>)>;
using Cancelled = std::function<bool()>;

class Engine {
public:
  // `model_path`: la carpeta de los .gguf o el propio backbone.
  static std::unique_ptr<Engine> Open(const std::filesystem::path& model_path,
                                      std::string* error);
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Con `sink`, el audio va saliendo por el; sin el, se acumula en `out`.
  // `samples` recibe el total generado. No es seguro llamarlo en paralelo.
  bool Synthesize(const Request& request, const AudioSink& sink,
                  const Cancelled& cancelled, std::vector<float>* out,
                  std::size_t* samples, std::string* error);

  static std::vector<std::string> StockVoices();
  // Codigo de idioma del motor ("es", "en-GB") o vacio si no lo habla.
  static std::string NormalizeLanguage(std::string_view language);

private:
  Engine() = default;
  neutts_voice* StockVoice(const std::string& name, std::string* error);
  neutts_voice* ClonedVoice(const Request& request, const std::string& language,
                            std::string* error);

  neutts_model* model_ = nullptr;
  std::filesystem::path model_dir_;
  std::filesystem::path assets_;
  std::map<std::string, neutts_voice*> stock_;
  // Voces clonadas recientes, la mas nueva al final.
  std::vector<std::pair<std::string, neutts_voice*>> cloned_;
};

}  // namespace neutts_ext

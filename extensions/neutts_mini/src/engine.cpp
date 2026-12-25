#include "engine.hpp"

#include <neutts.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <system_error>
#include <unistd.h>

#include "assets.hpp"
#include "neutts_voices.hpp"  // generado por extension.cmake desde voices.json
#include "text_split.hpp"

namespace neutts_ext {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kClonedVoicesKept = 8;
constexpr std::size_t kMaxInputChars = 20000;
// Silencio entre trozos: cada uno empieza en su primera palabra.
constexpr std::size_t kPauseSamples = kSampleRate * 15 / 100;

const StockVoiceInfo* FindStock(std::string_view name) {
  for (const auto& voice : kStockVoices)
    if (name == voice.name) return &voice;
  return nullptr;
}

std::string Lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c == '_') c = '-';
  }
  return out;
}

// Caracteres por llamada: el motor habla 30 s como mucho; con estos quedan unos
// 20 s, con margen para numeros que se alargan al escribirse.
std::size_t ChunkChars(const std::string& language) {
  if (language == "zh" || language == "ja") return 90;
  if (language == "ko") return 140;
  return 300;
}

std::uint64_t Fnv1a(const void* data, std::size_t size, std::uint64_t hash) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  for (std::size_t i = 0; i < size; ++i) {
    hash ^= bytes[i];
    hash *= 0x100000001b3ULL;
  }
  return hash;
}

struct Stream {
  const AudioSink* sink;
  const Cancelled* cancelled;
  std::vector<float>* out;
  std::size_t* samples;
  bool stopped = false;

  bool Emit(std::span<const float> audio) {
    if (stopped) return false;
    if (*cancelled && (*cancelled)()) {
      stopped = true;
      return false;
    }
    *samples += audio.size();
    if (*sink)
      stopped = !(*sink)(audio);
    else
      out->insert(out->end(), audio.begin(), audio.end());
    return !stopped;
  }
  static int Call(const float* audio, std::size_t n, void* self) {
    return static_cast<Stream*>(self)->Emit({audio, n}) ? 1 : 0;
  }
};

}  // namespace

std::string Engine::NormalizeLanguage(std::string_view language) {
  struct Alias {
    std::string_view name, code;
  };
  static constexpr Alias kAliases[] = {
      {"en", "en"},          {"eng", "en"},        {"english", "en"},
      {"es", "es"},          {"spa", "es"},        {"spanish", "es"},
      {"espa\u00f1ol", "es"}, {"castellano", "es"}, {"fr", "fr"},
      {"fra", "fr"},         {"french", "fr"},     {"de", "de"},
      {"deu", "de"},         {"german", "de"},     {"pt", "pt"},
      {"por", "pt"},         {"portuguese", "pt"}, {"it", "it"},
      {"ita", "it"},         {"italian", "it"},    {"ko", "ko"},
      {"kor", "ko"},         {"korean", "ko"},     {"zh", "zh"},
      {"cmn", "zh"},         {"chinese", "zh"},    {"mandarin", "zh"},
      {"ja", "ja"},          {"jpn", "ja"},        {"japanese", "ja"}};
  const std::string lower = Lower(language);
  if (lower == "en-gb") return "en-GB";
  const std::string base = lower.substr(0, lower.find('-'));
  for (const auto& alias : kAliases)
    if (alias.name == base) return std::string(alias.code);
  return {};
}

std::vector<std::string> Engine::StockVoices() {
  std::vector<std::string> out;
  for (const auto& voice : kStockVoices) out.emplace_back(voice.name);
  return out;
}

std::unique_ptr<Engine> Engine::Open(const fs::path& model_path,
                                     std::string* error) {
  std::error_code ec;
  const fs::path dir = fs::is_directory(model_path, ec)
                           ? model_path
                           : model_path.parent_path();
  std::unique_ptr<Engine> engine(new Engine);
  engine->model_dir_ = dir.empty() ? fs::path(".") : dir;
  engine->assets_ = ExtractAssets(error);
  if (engine->assets_.empty()) return nullptr;

  neutts_options options = neutts_options_default();
  options.telemetry = 0;  // ademas, se compila con la telemetria quitada
  const std::string data = engine->assets_.string();
  options.data_dir = data.c_str();
  if (const char* threads = std::getenv("NEUTTS_MINI_THREADS"))
    options.n_threads = std::atoi(threads);
  // El diccionario japones (107 MB) acompana al modelo, no al modulo, y
  // libneutts lo busca en la carpeta de los .gguf si no esta en data_dir.
  const fs::path backbone = engine->model_dir_ / kBackboneFile;
  const fs::path decoder = engine->model_dir_ / kDecoderFile;
  if (neutts_model_open(backbone.c_str(), decoder.c_str(), &options,
                        &engine->model_) != NEUTTS_OK) {
    *error = neutts_last_error();
    return nullptr;
  }
  return engine;
}

Engine::~Engine() {
  for (auto& [name, voice] : stock_) neutts_voice_close(voice);
  for (auto& [key, voice] : cloned_) neutts_voice_close(voice);
  neutts_model_close(model_);
}

neutts_voice* Engine::StockVoice(const std::string& name, std::string* error) {
  if (const auto found = stock_.find(name); found != stock_.end())
    return found->second;
  const StockVoiceInfo* info = FindStock(name);
  if (info == nullptr) {
    *error = "unknown voice \"" + name + "\"";
    return nullptr;
  }
  const fs::path path = assets_ / "voices" / (name + ".mtv");
  neutts_voice* voice = nullptr;
  if (neutts_voice_open(model_, path.c_str(), info->transcript, info->language,
                        &voice) != NEUTTS_OK) {
    *error = neutts_last_error();
    return nullptr;
  }
  stock_.emplace(name, voice);
  return voice;
}

neutts_voice* Engine::ClonedVoice(const Request& request,
                                  const std::string& language,
                                  std::string* error) {
  if (request.reference_text.empty()) {
    *error = "voice cloning needs reference_text: the words said in the audio";
    return nullptr;
  }
  std::uint64_t hash = 0xcbf29ce484222325ULL;
  hash = Fnv1a(request.reference.data(), request.reference.size_bytes(), hash);
  hash = Fnv1a(&request.reference_rate, sizeof request.reference_rate, hash);
  const std::string key = std::to_string(hash) + '\n' +
                          std::to_string(request.reference.size()) + '\n' +
                          language + '\n' + request.reference_text;
  for (auto it = cloned_.begin(); it != cloned_.end(); ++it) {
    if (it->first != key) continue;
    std::rotate(it, it + 1, cloned_.end());
    return cloned_.back().second;
  }

  const fs::path encoder = model_dir_ / kEncoderFile;
  std::error_code ec;
  if (!fs::is_regular_file(encoder, ec)) {
    *error = "voice cloning needs " + encoder.string();
    return nullptr;
  }
  const fs::path tmp = fs::temp_directory_path(ec);
  if (ec) {
    *error = "cannot find a temporary folder: " + ec.message();
    return nullptr;
  }
  std::string pattern = (tmp / "neutts_voice-XXXXXX").string();
  if (::mkdtemp(pattern.data()) == nullptr) {
    *error = "cannot create a temporary folder for the cloned voice";
    return nullptr;
  }
  const fs::path file = fs::path(pattern) / "voice.mtv";
  std::uint32_t warnings = 0;
  neutts_voice* voice = nullptr;
  neutts_status status = neutts_voice_create_ex(
      model_, encoder.c_str(), request.reference.data(),
      request.reference.size(), request.reference_rate,
      request.reference_text.c_str(), language.c_str(), file.c_str(),
      &warnings);
  if (status == NEUTTS_OK)
    status = neutts_voice_open(model_, file.c_str(),
                               request.reference_text.c_str(), language.c_str(),
                               &voice);
  if (status != NEUTTS_OK) *error = neutts_last_error();
  fs::remove_all(pattern, ec);  // la voz abierta ya esta en memoria
  if (status != NEUTTS_OK) return nullptr;
  if (warnings != 0)
    std::fprintf(stderr,
                 "neutts_mini: the cloned voice has quality warnings (0x%x); "
                 "see NEUTTS_VOICE_WARN_* in neutts.h\n",
                 warnings);
  if (cloned_.size() >= kClonedVoicesKept) {
    neutts_voice_close(cloned_.front().second);
    cloned_.erase(cloned_.begin());
  }
  cloned_.emplace_back(key, voice);
  return voice;
}

bool Engine::Synthesize(const Request& request, const AudioSink& sink,
                        const Cancelled& cancelled, std::vector<float>* out,
                        std::size_t* samples, std::string* error) {
  *samples = 0;
  out->clear();
  if (CodePoints(request.text) > kMaxInputChars) {
    *error = "text is too long (limit: " + std::to_string(kMaxInputChars) +
             " characters)";
    return false;
  }
  if (request.text.find('\0') != std::string::npos) {
    *error = "text contains a NUL character";
    return false;
  }

  const bool cloning = !request.reference.empty();
  const StockVoiceInfo* stock = nullptr;
  if (!cloning && !request.voice.empty() && request.voice != "auto") {
    stock = FindStock(request.voice);
    if (stock == nullptr) {
      *error = "unknown voice \"" + request.voice + "\"";
      return false;
    }
  }

  const std::string asked = Lower(request.language);
  const bool unset =
      asked.empty() || asked == "auto" || asked == "english";
  std::string language = NormalizeLanguage(asked);
  if (unset) language = stock != nullptr ? stock->language : "en";
  if (language.empty()) {
    *error = "unsupported language: " + request.language;
    return false;
  }
  const std::string base = language.substr(0, language.find('-'));
  if (!neutts_supports_language(model_, language.c_str())) {
    *error = base == "ja"
                 ? "Japanese needs its dictionary: the folder japanese beside "
                   "the model files"
                 : "unsupported language: " + request.language;
    return false;
  }

  neutts_voice* voice = nullptr;
  if (cloning) {
    voice = ClonedVoice(request, language, error);
  } else {
    if (stock == nullptr) {
      for (const auto& candidate : kStockVoices) {
        if (base == candidate.language) {
          stock = &candidate;
          break;
        }
      }
    }
    // Las voces japonesas necesitan el diccionario aunque el texto no sea
    // japones: su transcripcion se lee con el.
    voice = StockVoice(stock != nullptr ? stock->name : "amelia", error);
  }
  if (voice == nullptr) return false;

  auto pieces = SplitText(request.text, ChunkChars(base));
  if (pieces.empty()) {
    *error = "nothing to say in the text";
    return false;
  }

  Stream stream{&sink, &cancelled, out, samples};
  const std::vector<float> pause(kPauseSamples, 0.0F);
  bool spoken = false;
  for (std::size_t i = 0; i < pieces.size() && !stream.stopped; ++i) {
    if (cancelled && cancelled()) {
      stream.stopped = true;
      break;
    }
    if (spoken && !stream.Emit(pause)) break;
    const std::string piece = pieces[i];
    const std::size_t before = *samples;
    neutts_audio* audio = nullptr;
    // En streaming se usa la API de streaming; si no, la de una vez, que es la
    // que usa el paquete oficial para generar un archivo.
    const neutts_status status =
        sink ? neutts_synthesize_stream(model_, voice, piece.c_str(),
                                        language.c_str(), request.seed,
                                        &Stream::Call, &stream, &audio)
             : neutts_synthesize(model_, voice, piece.c_str(), language.c_str(),
                                 request.seed, &audio);
    const bool cut = status == NEUTTS_OK && audio != nullptr &&
                     neutts_audio_cut_short(audio) != 0;
    const std::string why =
        status == NEUTTS_OK ? std::string() : neutts_last_error();
    // Demasiado largo para una llamada: partirlo y repetir, mientras no haya
    // salido audio suyo.
    const bool too_long = status == NEUTTS_ERR_INVALID_ARG &&
                          why.find("split") != std::string::npos;
    if (too_long || (cut && !sink)) {
      const auto halves = SplitText(piece, (CodePoints(piece) + 1) / 2);
      if (halves.size() > 1 && *samples == before) {
        neutts_audio_free(audio);
        if (spoken) {
          // La pausa ya puesta sirve para la primera mitad.
          spoken = false;
        }
        pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(i));
        pieces.insert(pieces.begin() + static_cast<std::ptrdiff_t>(i),
                      halves.begin(), halves.end());
        --i;
        continue;
      }
    }
    // Un trozo que solo tiene simbolos (una flecha, un emoji) se salta; el
    // motor decide que se lee ("\u20ac" si, "\u2192" no).
    if (status == NEUTTS_ERR_INVALID_ARG &&
        why.find("nothing to say") != std::string::npos) {
      neutts_audio_free(audio);
      spoken = false;  // la pausa ya puesta sirve para el siguiente
      continue;
    }
    if (status != NEUTTS_OK) {
      *error = why;
      return false;
    }
    // Cortado y sin poder repetirlo: no dar el audio por completo.
    if (cut) {
      neutts_audio_free(audio);
      *error = "incomplete speech: a piece reached the 30 s limit and was cut";
      return false;
    }
    if (!sink) {
      std::size_t n = 0;
      const float* pcm = neutts_audio_samples(audio, &n);
      stream.Emit({pcm, n});
    }
    neutts_audio_free(audio);
    spoken = true;
  }
  if (stream.stopped) {
    *error = "cancelled";
    return false;
  }
  if (*samples == 0) {
    *error = "nothing to say in the text";
    return false;
  }
  return true;
}

}  // namespace neutts_ext

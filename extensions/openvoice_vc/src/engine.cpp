#include "engine.hpp"

#include <audiocpp.h>

#include <algorithm>

#include <cstdio>
#include <cstdlib>
#include <system_error>

namespace openvoice_ext {
namespace {

namespace fs = std::filesystem;

// La memoria crece con la longitud: 90 s de una vez piden unos 3 GB.
constexpr double kChunkSeconds = 12.0;
// De la voz objetivo basta con este trozo para sacar el timbre.
constexpr double kTargetSeconds = 30.0;

void Log(audiocpp_log_level level, const char* text, void*) {
  if (level == AUDIOCPP_LOG_LEVEL_ERROR && text != nullptr)
    std::fprintf(stderr, "openvoice_vc: %s", text);
}

std::string LastError(const char* what) {
  const char* why = audiocpp_last_error();
  return std::string(what) + ": " + (why != nullptr ? why : "unknown error");
}

struct RequestFree {
  void operator()(audiocpp_request* r) const { audiocpp_request_free(r); }
};
struct ResultFree {
  void operator()(audiocpp_result* r) const { audiocpp_result_free(r); }
};

}  // namespace

fs::path FindModel(const fs::path& model_root) {
  std::error_code ec;
  if (fs::is_regular_file(model_root, ec)) {
    const std::string name = model_root.filename().string();
    return name.starts_with("tone-color-vc") &&
                   model_root.extension() == ".gguf"
               ? model_root
               : fs::path{};
  }
  for (const char* name :
       {"tone-color-vc-f32.gguf", "tone-color-vc-f16.gguf"}) {
    const fs::path file = model_root / name;
    if (fs::is_regular_file(file, ec)) return file;
  }
  return {};
}

std::unique_ptr<Engine> Engine::Open(const fs::path& model_root,
                                     std::string* error) {
  const fs::path file = FindModel(model_root);
  if (file.empty()) {
    *error = "no tone-color-vc-f32.gguf or tone-color-vc-f16.gguf in " +
             model_root.string();
    return nullptr;
  }
  audiocpp_log_set(&Log, nullptr);
  std::unique_ptr<Engine> engine(new Engine);
  if (audiocpp_registry_create(nullptr, &engine->registry_) != AUDIOCPP_OK) {
    *error = LastError("cannot start audio.cpp");
    return nullptr;
  }
  const audiocpp_model_config config{"tone_color_vc", nullptr, nullptr,
                                     nullptr};
  if (audiocpp_model_load(engine->registry_, file.c_str(), &config, nullptr,
                          &engine->model_) != AUDIOCPP_OK) {
    *error = LastError("cannot load the model");
    return nullptr;
  }
  int threads = 4;
  if (const char* value = std::getenv("OPENVOICE_VC_THREADS"))
    threads = std::atoi(value);
  if (threads <= 0) threads = 4;
  // "auto" usa la GPU si el modulo se compilo con ella y hay una.
  std::string wanted = "auto";
  if (const char* value = std::getenv("OPENVOICE_VC_BACKEND"))
    if (*value != '\0') wanted = value;
  if (wanted != "auto" && wanted != "cpu" && wanted != "vulkan") {
    *error = "OPENVOICE_VC_BACKEND must be auto, cpu or vulkan";
    return nullptr;
  }
  int device = 0;
  bool chosen = false;
  if (const char* value = std::getenv("OPENVOICE_VC_DEVICE"))
    if (*value != '\0') {
      device = std::atoi(value);
      chosen = true;
    }
  const auto open = [&](const char* name) {
    const audiocpp_backend_config backend{name, device, threads};
    return audiocpp_session_create(engine->model_, "vc", "offline", &backend,
                                   nullptr, &engine->session_) == AUDIOCPP_OK;
  };
  // "best" no mira el indice: con OPENVOICE_VC_DEVICE se pide esa GPU.
  const char* first = wanted.c_str();
  if (wanted == "auto") first = chosen ? "vulkan" : "best";
  bool opened = open(first);
  if (!opened && wanted == "auto") {
    std::fprintf(stderr, "openvoice_vc: %s; using the CPU\n",
                 LastError("GPU not usable").c_str());
    device = 0;
    opened = open("cpu");
  }
  if (!opened) {
    *error = LastError("cannot open a session");
    return nullptr;
  }
  const char* used = nullptr;
  const char* description = nullptr;
  if (audiocpp_session_backend(engine->session_, &used, nullptr, nullptr,
                               &description) == AUDIOCPP_OK)
    std::fprintf(stderr, "openvoice_vc: backend %s (%s)\n", used,
                 description != nullptr ? description : "");
  return engine;
}

Engine::~Engine() {
  audiocpp_session_free(session_);
  audiocpp_model_free(model_);
  audiocpp_registry_free(registry_);
}

bool Engine::Convert(const Audio& source, const Audio& target,
                     std::uint64_t seed, double temperature,
                     const Progress& progress, std::vector<float>* out,
                     std::string* error) {
  const std::lock_guard<std::mutex> lock(mutex_);
  out->clear();
  const auto pieces =
      SplitLengths(source.samples, source.rate, kChunkSeconds);
  const std::size_t target_frames =
      std::min(target.samples.size(),
               static_cast<std::size_t>(kTargetSeconds * target.rate));
  const std::string seed_text = std::to_string(seed % 2147483647ULL);
  const std::string temperature_text = std::to_string(temperature);

  std::size_t at = 0;
  for (std::size_t i = 0; i < pieces.size(); at += pieces[i], ++i) {
    if (progress && !progress(i, pieces.size())) {
      *error = "cancelled";
      return false;
    }
    std::unique_ptr<audiocpp_request, RequestFree> request(
        audiocpp_request_create());
    if (!request ||
        audiocpp_request_set_audio(request.get(), source.samples.data() + at,
                                   pieces[i], source.rate,
                                   1) != AUDIOCPP_OK ||
        audiocpp_request_set_voice_audio(request.get(), target.samples.data(),
                                         target_frames, target.rate,
                                         1) != AUDIOCPP_OK ||
        audiocpp_request_set_option(request.get(), "seed",
                                    seed_text.c_str()) != AUDIOCPP_OK ||
        audiocpp_request_set_option(request.get(), "temperature",
                                    temperature_text.c_str()) != AUDIOCPP_OK) {
      *error = LastError("cannot build the request");
      return false;
    }
    audiocpp_result* raw = nullptr;
    if (audiocpp_session_prepare(session_, request.get()) != AUDIOCPP_OK ||
        audiocpp_session_run(session_, request.get(), &raw) != AUDIOCPP_OK) {
      *error = LastError("conversion failed");
      return false;
    }
    const std::unique_ptr<audiocpp_result, ResultFree> result(raw);
    const float* samples = nullptr;
    std::size_t frames = 0;
    int rate = 0, channels = 0;
    if (audiocpp_result_audio(result.get(), &samples, &frames, &rate,
                              &channels) != AUDIOCPP_OK ||
        rate != kOutputRate || channels != 1) {
      *error = "the model returned no mono 22050 Hz audio";
      return false;
    }
    out->insert(out->end(), samples, samples + frames);
  }
  // Cancelado durante el ultimo trozo.
  if (progress && !progress(pieces.size(), pieces.size())) {
    *error = "cancelled";
    return false;
  }
  return true;
}

}  // namespace openvoice_ext

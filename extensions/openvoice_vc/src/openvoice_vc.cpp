// Proveedor audio_generation de Gufo: POST /v1/audio/sound-effects con el audio
// hablado en `reference_audio` y la voz objetivo en `prompt` (un fichero de
// --vc-voices) o en `gufo.target_audio` (un WAV en base64).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <utility>

#include <gufo/ext/experimental/audio_generation.hpp>
#include <gufo/ext/generated/openvoice_vc_constants.hpp>
#include <gufo/ext/registry.hpp>

#include "audio.hpp"
#include "engine.hpp"

namespace {

namespace fs = std::filesystem;
namespace ext = gufo::ext;
namespace experimental = gufo::ext::experimental;
using openvoice_ext::Audio;

constexpr double kMaxSourceSeconds = 600.0;
constexpr double kMinSourceSeconds = 0.5;
constexpr double kMinTargetSeconds = 1.0;
constexpr std::uint64_t kDefaultSeed = 1234;
constexpr double kDefaultTemperature = 0.3;

bool ReadWavFile(const fs::path& path, Audio* out, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<unsigned char> bytes(
      (std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!in || bytes.empty()) {
    *error = "cannot read " + path.string();
    return false;
  }
  if (!openvoice_ext::ParseWav(bytes, out, error)) {
    *error = path.string() + ": " + *error;
    return false;
  }
  if (out->seconds() < kMinTargetSeconds) {
    *error = path.string() + ": a voice needs at least 1 s of audio";
    return false;
  }
  return true;
}

class Runner final : public experimental::AudioGenerationRunner {
public:
  Runner(std::unique_ptr<openvoice_ext::Engine> engine,
         std::map<std::string, Audio> voices)
      : engine_(std::move(engine)), voices_(std::move(voices)) {}

  experimental::AudioGenerationCapabilities Capabilities() const override {
    experimental::AudioGenerationCapabilities c;
    c.music = false;
    c.sound_effects = true;
    c.prompt = experimental::MediaSupport::kOptional;
    c.reference_audio = experimental::MediaSupport::kRequired;
    c.duration = experimental::AudioDurationControl::kNone;
    c.request_options = {
        {.name = "target_audio", .type = ext::OptionType::kString,
         .help = "Base64 WAV of the target voice, instead of 'prompt'"},
        {.name = "temperature", .type = ext::OptionType::kNumber,
         .help = "Sampling noise, 0 to 1 (default 0.3)"}};
    return c;
  }

  bool ValidateRequest(const experimental::AudioGenerationRequest& request,
                       std::string* field, std::string* error) const override {
    const auto fail = [&](const char* name, std::string why) {
      if (field != nullptr) *field = name;
      *error = std::move(why);
      return false;
    };
    const auto& source = request.reference_audio;
    const double seconds =
        source.sample_rate > 0 && source.channels > 0
            ? static_cast<double>(source.samples.size()) / source.channels /
                  source.sample_rate
            : 0.0;
    if (seconds < kMinSourceSeconds || seconds > kMaxSourceSeconds)
      return fail("reference_audio",
                  "reference_audio must last between 0.5 and 600 seconds");
    if (const auto* value = Temperature(request);
        value != nullptr && !(*value >= 0.0 && *value <= 1.0))
      return fail("gufo", "temperature must be between 0 and 1");
    const bool inline_target =
        ext::FindOption<std::string>(request.options, "target_audio") !=
        nullptr;
    if (inline_target == !request.prompt.empty())
      return fail("prompt",
                  "give the target voice: 'prompt' or gufo.target_audio, "
                  "not both");
    if (!inline_target && !voices_.contains(request.prompt))
      return fail("prompt", "unknown voice \"" + request.prompt + "\"" +
                                VoiceList());
    return true;
  }

  bool Generate(const experimental::AudioGenerationRequest& request,
                const ext::CancellationCheck& is_cancelled,
                const experimental::MediaProgress& progress,
                experimental::AudioGenerationResult* result,
                std::string* error) override {
    if (!ValidateRequest(request, nullptr, error)) return false;

    Audio source;
    const auto& in = request.reference_audio;
    source.rate = static_cast<int>(in.sample_rate);
    source.samples.resize(in.samples.size() / in.channels);
    for (std::size_t i = 0; i < source.samples.size(); ++i) {
      float sum = 0.0F;
      for (std::size_t c = 0; c < in.channels; ++c)
        sum += in.samples[i * in.channels + c];
      source.samples[i] = sum / static_cast<float>(in.channels);
    }

    Audio inline_voice;
    const Audio* target = nullptr;
    if (const auto* encoded =
            ext::FindOption<std::string>(request.options, "target_audio")) {
      std::vector<unsigned char> bytes;
      if (!openvoice_ext::DecodeBase64(*encoded, &bytes)) {
        *error = "gufo.target_audio is not valid base64";
        return false;
      }
      if (!openvoice_ext::ParseWav(bytes, &inline_voice, error)) {
        *error = "gufo.target_audio: " + *error;
        return false;
      }
      if (inline_voice.seconds() < kMinTargetSeconds) {
        *error = "gufo.target_audio needs at least 1 s of audio";
        return false;
      }
      target = &inline_voice;
    } else {
      target = &voices_.at(request.prompt);
    }

    const double* temperature = Temperature(request);
    const std::uint64_t seed = request.seed.value_or(kDefaultSeed);
    std::vector<float> audio;
    const auto step = [&](std::size_t done, std::size_t total) {
      if (is_cancelled && is_cancelled()) return false;
      return !progress || progress("convert", done, total);
    };
    if (!engine_->Convert(source, *target, seed,
                          temperature != nullptr ? *temperature
                                                 : kDefaultTemperature,
                          step, &audio, error))
      return false;
    for (float& sample : audio) sample = std::clamp(sample, -1.0F, 1.0F);
    result->audio.sample_rate = openvoice_ext::kOutputRate;
    result->audio.channels = 1;
    result->audio.samples = std::move(audio);
    result->seed = seed;
    return true;
  }

  std::uint32_t SampleRate() const override {
    return openvoice_ext::kOutputRate;
  }
  std::uint32_t Channels() const override { return 1; }
  std::string ModelId() const override { return "openvoice-vc"; }

private:
  static const double* Temperature(
      const experimental::AudioGenerationRequest& request) {
    return ext::FindOption<double>(request.options, "temperature");
  }
  std::string VoiceList() const {
    if (voices_.empty()) return " (no voices loaded: start with --vc-voices)";
    std::string out = " (available:";
    for (const auto& [name, audio] : voices_) out += " " + name;
    return out + ")";
  }

  std::unique_ptr<openvoice_ext::Engine> engine_;
  const std::map<std::string, Audio> voices_;
};

bool Probe(std::string_view model_root) {
  return !openvoice_ext::FindModel(fs::path(model_root)).empty();
}

bool Resolve(std::string_view model_root, std::string* error) {
  if (Probe(model_root)) return true;
  if (error != nullptr)
    *error = "not an OpenVoice tone color converter: " +
             std::string(model_root);
  return false;
}

std::unique_ptr<experimental::AudioGenerationRunner> Create(
    const experimental::AudioGenerationRunnerOptions& options,
    std::string* error) {
  std::map<std::string, Audio> voices;
  if (const auto* dir =
          ext::FindOption<std::string>(options.options, "--vc-voices")) {
    std::error_code ec;
    fs::directory_iterator it(*dir, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
      if (it->path().extension() != ".wav") continue;
      Audio audio;
      if (!ReadWavFile(it->path(), &audio, error)) return nullptr;
      voices.emplace(it->path().stem().string(), std::move(audio));
    }
    if (ec) {
      *error = "--vc-voices " + *dir + ": " + ec.message();
      return nullptr;
    }
  }
  auto engine = openvoice_ext::Engine::Open(options.model_root, error);
  if (!engine) return nullptr;
  return std::make_unique<Runner>(std::move(engine), std::move(voices));
}

}  // namespace

// Entrada de la extension: no hay nada comun que registrar.
void openvoice_vc_register(gufo::ext::Registry&) {}

void openvoice_vc_provider_register(gufo::ext::Registry& registry) {
  registry.AddProvider(
      gufo::ext::generated::extension_openvoice_vc::kProvider_openvoice_vc);
  gufo::ext::experimental::RegisterAudioGenerationProvider({
      .id = "openvoice-vc",
      .probe = &Probe,
      .resolve = &Resolve,
      .create = &Create,
  });
}

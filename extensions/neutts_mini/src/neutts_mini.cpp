// Extension de Gufo para NeuTTS Mini 1 (texto a voz, CPU).
//
// Aqui solo esta la union con Gufo; la sintesis vive en src/engine.cpp.
#include <gufo/ext/generated/neutts_mini_constants.hpp>
#include <gufo/ext/gguf_reader.hpp>
#include <gufo/ext/registry.hpp>
#include <gufo/ext/tts.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "engine.hpp"

namespace {

namespace fs = std::filesystem;

bool HasArchitecture(const fs::path& file, std::string_view expected,
                     std::string* error) {
  std::error_code ec;
  if (!fs::is_regular_file(file, ec)) {
    if (error != nullptr) *error = "missing " + file.string();
    return false;
  }
  const auto reader = gufo::core::GgufReader::OpenFile(file, error);
  if (!reader) return false;
  const auto architecture = reader->GetMetadataString("general.architecture");
  if (!architecture || *architecture != expected) {
    if (error != nullptr)
      *error = file.string() + ": general.architecture is not " +
               std::string(expected);
    return false;
  }
  return true;
}

// model_root es la carpeta de los .gguf o el propio backbone.
bool Resolve(std::string_view model_root, std::string* error) {
  const fs::path root{std::string(model_root)};
  std::error_code ec;
  fs::path dir = root;
  if (!fs::is_directory(root, ec)) {
    if (root.filename() != neutts_ext::kBackboneFile) {
      if (error != nullptr) *error = root.string() + " is not a NeuTTS Mini 1 model";
      return false;
    }
    dir = root.has_parent_path() ? root.parent_path() : fs::path(".");
  }
  return HasArchitecture(dir / neutts_ext::kBackboneFile, "minitts", error) &&
         HasArchitecture(dir / neutts_ext::kDecoderFile, "minidec", error);
}

bool Probe(std::string_view model_root) {
  std::string ignored;
  return Resolve(model_root, &ignored);
}

class NeuttsMiniRunner final : public gufo::ext::TtsRunner {
public:
  explicit NeuttsMiniRunner(std::unique_ptr<neutts_ext::Engine> engine)
      : engine_(std::move(engine)) {}

  bool Synthesize(const gufo::ext::SynthesisRequest& request,
                  const gufo::ext::CancellationCheck& is_cancelled,
                  gufo::ext::SynthesisResult* result,
                  std::string* error) override {
    std::string local_error;
    std::string* why = error != nullptr ? error : &local_error;
    if (request.speaker_embedding_only) {
      *why = "NeuTTS Mini 1 clones from the audio and its transcript: "
             "voice_clone_mode speaker_embedding_only is not supported";
      return false;
    }

    neutts_ext::Request wanted;
    wanted.text = request.text;
    wanted.voice = request.speaker;
    wanted.language = request.language;
    wanted.seed = request.sampling.seed;
    wanted.reference_text = request.reference_text;

    // El motor clona desde audio mono.
    std::vector<float> mono;
    const auto& reference = request.reference_audio;
    if (!reference.samples.empty()) {
      const std::size_t channels = reference.channels > 0 ? reference.channels : 1;
      mono.resize(reference.samples.size() / channels);
      for (std::size_t i = 0; i < mono.size(); ++i) {
        float sum = 0.0F;
        for (std::size_t c = 0; c < channels; ++c)
          sum += reference.samples[i * channels + c];
        mono[i] = sum / static_cast<float>(channels);
      }
      wanted.reference = mono;
      wanted.reference_rate = static_cast<int>(reference.sample_rate);
    }

    std::size_t samples = 0;
    if (!engine_->Synthesize(wanted, request.on_audio, is_cancelled,
                             &result->samples, &samples, why)) {
      if (*why != "cancelled") *why = "neutts-mini-1: " + *why;
      return false;
    }
    result->sample_rate = neutts_ext::kSampleRate;
    result->sample_count = samples;
    return true;
  }

  std::vector<std::string> Voices() const override {
    std::vector<std::string> voices{"auto"};
    for (auto& name : neutts_ext::Engine::StockVoices())
      voices.push_back(std::move(name));
    return voices;
  }
  gufo::ext::TtsVariant Variant() const override {
    return gufo::ext::TtsVariant::kCustomVoice;
  }
  std::uint32_t SampleRate() const override { return neutts_ext::kSampleRate; }
  gufo::ext::TtsConditioningCapabilities Conditioning() const override {
    gufo::ext::TtsConditioningCapabilities c;
    c.unconditioned = true;
    c.require_voice = false;
    c.default_voice = "auto";
    c.reference_audio = gufo::ext::TtsConditioningMode::kOptional;
    c.reference_presets = true;
    c.instructions = gufo::ext::TtsConditioningMode::kUnsupported;
    return c;
  }
  std::string ModelId() const override { return "neutts-mini-1"; }

private:
  std::unique_ptr<neutts_ext::Engine> engine_;
};

std::unique_ptr<gufo::ext::TtsRunner> Create(const std::string& model_root,
                                             std::size_t /*maximum_context*/,
                                             std::string* error) {
  if (!Resolve(model_root, error)) return nullptr;
  auto engine = neutts_ext::Engine::Open(model_root, error);
  if (!engine) return nullptr;
  return std::make_unique<NeuttsMiniRunner>(std::move(engine));
}

}  // namespace

// Entrada de la extension: no hay nada comun que registrar.
void neutts_mini_register(gufo::ext::Registry&) {}

void neutts_mini_provider_register(gufo::ext::Registry& registry) {
  registry.AddProvider(
      gufo::ext::generated::extension_neutts_mini::kProvider_neutts_mini_1);
  registry.AddTtsProvider({
      .id = "neutts-mini-1",
      .probe = &Probe,
      .resolve = &Resolve,
      .create = &Create,
  });
}

# gufo-extensions

Extensions for [Gufo](https://github.com/gufo-org/gufo). The SeamlessM4T ones are written in plain
C++ (no ggml, no torch), with optional AMD GPU (HIP) acceleration. Extracted from
[strix-serve](https://github.com/EroPerez/strix-serve), with its history.

**En español:** [resumen de las extensiones y cómo usarlas](EXTENSIONES.md).

| Folder | What it is |
|---|---|
| [`extensions/seamless_m4t_v2`](extensions/seamless_m4t_v2/README.md) | SeamlessM4T v2 large: speech recognition and translation, text translation, TTS and speech to speech (`seamless-m4t-v2`, `seamless-m4t-v2-tts`) |
| [`extensions/seamless_expressive`](extensions/seamless_expressive/README.md) | SeamlessExpressive extension |
| [`extensions/neutts_mini`](extensions/neutts_mini/README.md) | NeuTTS Mini 1: text to speech on the CPU, 9 languages, 22 voices, voice cloning (`neutts-mini-1`) |
| [`extensions/openvoice_vc`](extensions/openvoice_vc/README.md) | OpenVoice V2 tone color converter: voice conversion on the CPU or a Vulkan GPU (`openvoice-vc`) |
| [`bench`](bench/README.md) | Test bench for the speech extensions: speed, errors, intelligibility and speaker similarity |
| [`tools/seamless_to_gguf.py`](tools/SEAMLESS_GGUF.md) | Converter from the Hugging Face weights of `facebook/seamless-m4t-v2-large` to GGUF (`f32`, `f16`, `q8_0`) with verification |
| [`tools/create-gufo-extension.sh`](tools/create-gufo-extension.sh) | Generator of skeletons for new Gufo extensions |

## Quick start

1. Make the GGUF (needs Python 3 and numpy): see [`tools/SEAMLESS_GGUF.md`](tools/SEAMLESS_GGUF.md).
2. Build and install an extension with `gufo extension install extensions/seamless_m4t_v2 --yes`
   (details in its README, section "Build and install"). With strix-serve:
   `strix-serve gufo extension install extensions/seamless_m4t_v2 --yes`.

## Licenses

The code of each extension is MIT (see each `LICENSE`). NeuTTS Mini 1 and
its engine are under the NeuTTS Open License 1.1 (see that extension's README). The SeamlessM4T v2 weights are
CC-BY-NC 4.0 (non-commercial use only); a GGUF made from them inherits that license. Weights
and GGUF files are never stored in this repository.

# openvoice_vc: Gufo extension

Voice conversion for Gufo: speech in, the same words out in another speaker's voice.
It runs the tone color converter of [OpenVoice V2](https://huggingface.co/myshell-ai/OpenVoiceV2)
with [audio.cpp](https://github.com/0xShug0/audio.cpp) (ggml) on the CPU or, through Vulkan, on a GPU.

* Zero-shot: the target voice is any recording of at least 1 s (up to 30 s are used).
* Language independent. Output is 22.05 kHz mono.
* Model: one 63 MB GGUF. Licences: converter weights MIT, audio.cpp Apache-2.0.

Only convert to a voice whose owner has agreed to it. This build adds **no watermark**
to the audio.

## Build and run

The first build downloads about 120 MB of audio.cpp from GitHub.

    gufo extension install ./extensions/openvoice_vc
    extensions/openvoice_vc/tools/get_model.sh ~/models/openvoice_vc
    gufo serve audio-generation --model ~/models/openvoice_vc --vc-voices ~/voices --port 8081

`--vc-voices` is optional: a folder of WAV files, each one a voice named after the file.
`OPENVOICE_VC_THREADS` sets the CPU threads (default 4).

## GPU (Vulkan)

Works with AMD, NVIDIA and Intel GPUs. The build includes Vulkan when the machine that
compiles has the SDK (on Ubuntu: `libvulkan-dev glslc spirv-headers`); the install log says
`openvoice_vc: Vulkan ON` or `OFF`. `OPENVOICE_VC_VULKAN=ON gufo extension install ...`
fails if it cannot, and `OFF` leaves it out. A module built with Vulkan needs
`libvulkan.so.1` to load, and the machine needs its GPU's Vulkan driver.

| Variable (when serving) | Meaning |
|---|---|
| `OPENVOICE_VC_BACKEND` | `auto` (default: a GPU if there is one, else the CPU), `cpu` or `vulkan` |
| `OPENVOICE_VC_DEVICE` | GPU index (default: chosen automatically; `0` with `vulkan`) |

The server log shows what is used: `openvoice_vc: backend vulkan (...)`.

**Not tested on a physical GPU**, so no speed figure is given. The Vulkan path was run on
Mesa's software device (llvmpipe, `GGML_VK_VISIBLE_DEVICES=0`): same transcript and about
the same speaker similarity as on the CPU, at a real-time factor of 12 (it is emulation).

## API

Gufo has no voice conversion endpoint, so this uses its experimental `audio_generation`
capability on `POST /v1/audio/sound-effects`. It may change with Gufo.

| Field | Meaning |
|---|---|
| `reference_audio` | the speech to convert (0.5 to 600 s) |
| `prompt` | a voice from `--vc-voices` |
| `gufo.target_audio` | or a WAV in base64 as the target voice (give one of the two) |
| `gufo.temperature` | sampling noise, 0 to 1 (default 0.3) |
| `seed` | default 1234 |

The request is a job: create it, poll it and download the result.

    curl -s http://127.0.0.1:8081/v1/audio/sound-effects \
      -F model=openvoice-vc -F prompt=lucia -F reference_audio=@speech.wav   # -> {"id": "audio_..."}
    curl -s http://127.0.0.1:8081/v1/audio/sound-effects/audio_...           # -> status
    curl -s http://127.0.0.1:8081/v1/audio/sound-effects/audio_.../content -o converted.wav

Long audio is cut at its quietest points into pieces of at most 12 s, which keeps the
memory flat (converting 90 s in one piece needs about 3 GB).

## Status

Checked on Gufo built from source (CPU only, extension API 0.3.139), x86-64, 4 threads,
with [`bench/`](../../bench).

| Check | Result |
|---|---|
| Speed | real-time factor 0.8 to 1.0 |
| 90 s of audio | 75 s, peak 560 MB, character error rate 0.02 |
| Synthetic source speech (NeuTTS) | words kept (CER 0.00 to 0.05), voice moves to the target |
| Human recordings (LibriSpeech) | usually CER under 0.2, but **0.34 to 0.40 on a 2 s clip** |
| Speaker similarity to the target | rises, but moderately (0.3 to 0.65 cosine) |
| Cancel, seed, invalid requests | work; a cancelled job stops after its current piece |

The loss on short human clips is the same with the `audiocpp_cli` tool alone, so it comes
from the model or the engine, not from this extension. It was not compared with the
original PyTorch OpenVoice. Not tested: ARM64, the `gufo-runtime` container, concurrent
jobs, and how natural the result sounds.

    cd extensions/openvoice_vc   # from the repository root
    g++ -std=c++20 -Isrc tests/audio_test.cpp src/audio.cpp && ./a.out

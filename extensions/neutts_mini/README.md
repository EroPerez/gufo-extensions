# neutts_mini: Gufo extension

Text to speech for Gufo (`/v1/audio/speech`) with
[NeuTTS Mini 1](https://huggingface.co/neuphonic/neutts-mini-1) from Neuphonic
([code](https://github.com/neuphonic/neutts)). Provider and model ID: `neutts-mini-1`.
It runs on the CPU (x86-64 needs AVX2, FMA and F16C); it does not use the GPU.

Unlike the other extensions of this repository it does not reimplement the model: it
builds Neuphonic's own C++ engine, `libneutts` (with ggml and ICU), at a pinned commit
inside the module.

## What it does

| Feature | How |
|---|---|
| Languages | `language`: `en`, `en-GB`, `es`, `fr`, `de`, `pt`, `it`, `ko`, `zh`, `ja` (names such as `spanish` and locales such as `es-MX` work too) |
| Plain text | numbers, dates, times and prices are read out by libneutts' text front-end |
| 22 stock voices | `voice`: `auto` (default: the first voice of the language) or a name, see below |
| Voice cloning | `reference_audio` (base64 WAV) with `reference_text`, or a `--voice` preset |
| Long text | split at sentences (then commas, then spaces), up to 20000 characters, 150 ms pause between pieces |
| Streaming | audio is sent as it is made; disconnecting stops the synthesis |
| Seed | the request's `seed` (Gufo's default is 42): the same request gives the same audio |

Output is 24 kHz mono.

Voices: `amelia`, `oscar` (en); `lucia`, `carmen`, `diego` (es); `camille`, `chloe`,
`louis` (fr); `jonas`, `lena`, `felix` (de); `rafael`, `beatriz` (pt); `giulia`, `marco`
(it); `minji`, `junho` (ko); `wei`, `mei`, `hao` (zh); `haruka`, `kenji` (ja).

A request without `language` takes the language of its voice, or English with `auto`.
Gufo fills a missing `language` with `english`, so to make a non-English voice speak
English send `"language":"en"`.

`temperature`, `top_k` and the other sampling fields have no effect, and `instructions`
are rejected: libneutts has no such settings.

## Model

The model is gated: accept the terms on its
[page](https://huggingface.co/neuphonic/neutts-mini-1), log in (`hf auth login` or
`HF_TOKEN`), then:

    tools/get_model.sh models/neutts-mini-1              # add --japanese for Japanese (107 MB more)

The extension downloads nothing at run time.

## Build and install

The first build needs access to github.com (NeuTTS, ggml, ICU 78.3 and Open JTalk
sources, each checked against a pinned hash).

    EXT=$HOME/.local/share/gufo/extensions
    mkdir -p "$EXT"
    podman run --rm --userns=keep-id:uid=1000,gid=1000 \
      -e GUFO_EXTENSIONS_DIR=/ext-out \
      -v "$PWD/extensions/neutts_mini:/src/neutts_mini:z" \
      -v "$EXT:/ext-out:z" \
      ghcr.io/gufo-org/toolboxes/gufo-runtime:latest \
      gufo extension install /src/neutts_mini --yes

## Try it

    gufo serve tts --model models/neutts-mini-1
    curl -s http://127.0.0.1:8080/v1/audio/speech -H 'Content-Type: application/json' \
      -d '{"model":"neutts-mini-1","input":"Hola, cuesta 5 € el 3 de mayo.",
           "voice":"lucia","response_format":"wav"}' -o hola.wav

Cloning a voice (5 to 8 s of one person with little noise, at most 20 s):

    jq -n --arg audio "$(base64 -w0 me.wav)" '{model:"neutts-mini-1", language:"es",
      input:"Esta es mi voz clonada.", reference_audio:$audio,
      reference_text:"Las palabras exactas de la grabación.", response_format:"wav"}' |
      curl -s http://127.0.0.1:8080/v1/audio/speech \
        -H 'Content-Type: application/json' -d @- -o clone.wav

Only clone a voice you have the right to use.

## Settings

| Environment variable | Meaning |
|---|---|
| `NEUTTS_MINI_THREADS` | CPU threads (default: chosen by libneutts) |
| `NEUTTS_MINI_CACHE_DIR` | where the stock voices and text data are unpacked (default `~/.cache/gufo/neutts_mini`) |

## Notes

* `gufo extension install` keeps only the `.so`, so the voices and text data are
  embedded in it and unpacked to the cache folder on first use.
* Telemetry: libneutts is built with it removed (`NEUTTS_TELEMETRY_DEFAULT=-1`, no URL).
* The audio is not watermarked (the Python package's Perth watermark is not part of libneutts).
* The build patches libneutts' CMake so that it uses its own ICU 78.3 instead of
  clashing with Gufo's system ICU, and to drop one compile option Gufo does not accept.
  No source file of the engine is changed.

## License

The extension code is MIT. libneutts, the stock voices and the model are under the
[NeuTTS Open License 1.1](https://github.com/neuphonic/neutts/blob/main/LICENSE):
free for research and for organizations with annual revenue under USD 1,000,000;
above that, commercial use needs a license from Neuphonic (it also covers the
generated audio).

## Tests

`tests/text_split_test.cpp` checks the text splitting and needs neither Gufo nor the model.

## Status

Checked with Gufo built from source (CPU only, extension API 0.3.139, commit `c49fc82`):

| Check | Result |
|---|---|
| Text splitting test | passes |
| `gufo extension install` of this folder | builds and installs |
| `gufo extension list` / `diagnose` | provider `neutts-mini-1` available |
| `gufo serve tts` with placeholder GGUF files | the provider claims them, unpacks its 30 data and voice files and libneutts rejects them (`missing metadata`) |
| **Speech with the real model** | **not tested yet** (the model is gated) |
| Streaming, cancellation, voice cloning, Japanese | **not tested yet** |
| Build inside the `gufo-runtime` container, ARM64 | **not tested** (the manifest says `linux`; only x86-64 was built) |

#!/usr/bin/env bash
# Descarga NeuTTS Mini 1 (la version con la que se probo la extension).
#
# Antes: acepta los terminos en https://huggingface.co/neuphonic/neutts-mini-1
# y entra con `hf auth login` (o exporta HF_TOKEN).
#
#   tools/get_model.sh DIR [--japanese]
set -euo pipefail

REPO=neuphonic/neutts-mini-1
REVISION=0d00c58515ae2063ef41a9781a64005a0bab6ed0

dir=${1:?usage: get_model.sh DIR [--japanese]}
files=(config.json LICENSE THIRD_PARTY_NOTICES.md SHA256SUMS
  neutts-backbone-q8_0.gguf neutts-decoder-q8_0.gguf
  neutts-voice-encoder-q8_0.gguf)
if [[ ${2:-} == --japanese ]]; then
  for f in COPYING char.bin left-id.def matrix.bin pos-id.def rewrite.def \
    right-id.def sys.dic unk.dic; do
    files+=("japanese/$f")
  done
fi

command -v hf >/dev/null || {
  echo "hf not found: pip install -U huggingface_hub" >&2
  exit 1
}
hf download "$REPO" "${files[@]}" --revision "$REVISION" --local-dir "$dir"
(cd "$dir" && sha256sum --check --ignore-missing SHA256SUMS)
echo "Model ready: gufo serve tts --model $dir"

#!/bin/sh
# Descarga el convertidor de tono de OpenVoice V2 en formato GGUF (63 MB).
# Uso: get_model.sh CARPETA
set -eu
dir=${1:?usage: get_model.sh DIR}
rev=b0cc520b36ebcf0434a97184224a670677379895
file=tone-color-vc-f16.gguf
sha=7dcaff0888e2cdc3468a5a402287edb4f04c461e38a0e7ce69bf73a5c227fe70
mkdir -p "$dir"
# A un temporal: un fallo no toca el modelo que ya hubiera.
tmp=$(mktemp "$dir/.$file.XXXXXX")
trap 'rm -f "$tmp"' EXIT
curl -fL -o "$tmp" \
  "https://huggingface.co/audio-cpp/audio.cpp-gguf/resolve/$rev/Tone-Color-VC-GGUF/$file"
echo "$sha  $tmp" | sha256sum -c -
chmod 644 "$tmp"
mv "$tmp" "$dir/$file"

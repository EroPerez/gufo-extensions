# Extensiones: resumen y uso

Guía rápida. El detalle de cada una está en el README de su carpeta.

| Extensión | Qué hace | Modelo (`model`) | Hardware | Licencia del modelo |
|---|---|---|---|---|
| [`neutts_mini`](extensions/neutts_mini/README.md) | Texto a voz, 9 idiomas, 22 voces, clonación | `neutts-mini-1` | CPU | NeuTTS Open License 1.1 (con límite de facturación) |
| [`openvoice_vc`](extensions/openvoice_vc/README.md) | Conversión de voz: mismas palabras, otra voz | `openvoice-vc` | CPU o GPU (Vulkan: AMD, NVIDIA, Intel) | MIT |
| [`seamless_m4t_v2`](extensions/seamless_m4t_v2/README.md) | Voz a texto, traducción y texto a voz | `seamless-m4t-v2`, `seamless-m4t-v2-tts` | CPU o GPU AMD | CC-BY-NC 4.0 (no comercial) |
| [`seamless_expressive`](extensions/seamless_expressive/README.md) | **Esqueleto, sin terminar**: aún no se puede usar | `seamless-expressive` | — | No comercial |

## Requisitos comunes

* Linux con [Gufo](https://github.com/gufo-org/gufo).
* Ejecuta los comandos desde la raíz del repositorio.
* Instalar: `gufo extension install ./extensions/NOMBRE --yes`. La primera compilación
  descarga código de GitHub. Vuelve a instalar al actualizar Gufo.
* Comprobar: `gufo extension list`.
* Sin Gufo en el equipo, el README de `neutts_mini` y el de `seamless_m4t_v2` explican cómo
  compilar dentro del contenedor `gufo-runtime` (ruta no probada con `neutts_mini`).

Los servidores de los ejemplos escuchan en `127.0.0.1`; usa un `--port` distinto para cada
uno si los arrancas a la vez.

## Texto a voz: `neutts_mini`

El modelo pide aceptar sus términos en su
[página](https://huggingface.co/neuphonic/neutts-mini-1) y entrar con `hf auth login`.

    gufo extension install ./extensions/neutts_mini --yes
    extensions/neutts_mini/tools/get_model.sh models/neutts-mini-1     # --japanese para japonés
    gufo serve tts --model models/neutts-mini-1 --port 8080

    curl -s http://127.0.0.1:8080/v1/audio/speech -H 'Content-Type: application/json' \
      -d '{"model":"neutts-mini-1","input":"Hola, ¿qué tal?","voice":"lucia",
           "response_format":"wav"}' -o hola.wav

* **Idiomas** (`language`): `en`, `en-GB`, `es`, `fr`, `de`, `pt`, `it`, `ko`, `zh`, `ja`.
* **Voces** (`voice`): `amelia`, `oscar`, `lucia`, `carmen`, `diego`, `camille`, `chloe`,
  `louis`, `jonas`, `lena`, `felix`, `rafael`, `beatriz`, `giulia`, `marco`, `minji`,
  `junho`, `wei`, `mei`, `hao`, `haruka`, `kenji`, o `auto`.
* **Clonar una voz**: `reference_audio` (WAV en base64, 5 a 8 s) junto con `reference_text`
  (las palabras exactas).

## Conversión de voz: `openvoice_vc`

    gufo extension install ./extensions/openvoice_vc --yes
    extensions/openvoice_vc/tools/get_model.sh models/openvoice_vc     # 63 MB
    mkdir -p voces                                                     # un WAV por voz: voces/ana.wav
    gufo serve audio-generation --model models/openvoice_vc --vc-voices voces --port 8081

**GPU:** instala antes `libvulkan-dev glslc spirv-headers` (nombres de Ubuntu); al compilar
debe salir `openvoice_vc: Vulkan ON`. Al servir, `OPENVOICE_VC_BACKEND=auto|cpu|vulkan`
(por defecto `auto`: GPU si la hay). Aún no se ha probado en una GPU física.

Es un trabajo asíncrono: se crea, se consulta y se descarga.

    curl -s http://127.0.0.1:8081/v1/audio/sound-effects \
      -F model=openvoice-vc -F prompt=ana -F reference_audio=@habla.wav    # devuelve {"id":"audio_..."}
    curl -s http://127.0.0.1:8081/v1/audio/sound-effects/ID                # estado
    curl -s http://127.0.0.1:8081/v1/audio/sound-effects/ID/content -o convertido.wav

* `reference_audio` es el habla a convertir (0,5 a 600 s); `prompt`, la voz de destino.
* Usa la capacidad experimental de Gufo, que puede cambiar.
* La calidad es moderada: en grabaciones humanas muy cortas se pierden palabras, y el
  parecido con la voz de destino sube solo en parte.

## Voz a texto y traducción: `seamless_m4t_v2`

Primero hay que convertir los pesos a GGUF (Python 3 y numpy); ver
[`tools/SEAMLESS_GGUF.md`](tools/SEAMLESS_GGUF.md).

    hf download facebook/seamless-m4t-v2-large \
      model-00001-of-00002.safetensors model-00002-of-00002.safetensors \
      config.json generation_config.json preprocessor_config.json \
      sentencepiece.bpe.model spm_char_lang38_tc.model --local-dir SRC
    python3 -I tools/seamless_to_gguf.py convert SRC models/seamless/m4t-f16.gguf --type f16
    gufo extension install ./extensions/seamless_m4t_v2 --yes

Transcribir o traducir (`language` es el idioma de **salida**):

    gufo serve asr --model models/seamless --port 8082
    curl -F file=@audio.wav -F language=es -F model=seamless-m4t-v2 \
      http://127.0.0.1:8082/v1/audio/transcriptions

Texto a voz, con traducción (`language` es el idioma del texto y `voice` el de salida):

    gufo serve tts --model models/seamless --port 8083
    curl -s http://127.0.0.1:8083/v1/audio/speech -H 'Content-Type: application/json' \
      -d '{"model":"seamless-m4t-v2-tts","input":"Hello, how are you?","language":"en",
           "voice":"spa","response_format":"wav"}' -o hola.wav

Voz a voz no existe en Gufo: se usa el servidor aparte `seamless_server`
(ver su [README](extensions/seamless_m4t_v2/README.md)).

## Con strix-serve

Con [strix-serve](https://github.com/EroPerez/strix-serve) la extensión se compila dentro del
contenedor de Gufo y los modelos van en `~/.strix-serve/engines/gufo/models`.
**Estos pasos salen del código de `strix-serve`, pero aún no se han ejecutado con él.**

    pip install -U huggingface_hub
    M=~/.strix-serve/engines/gufo/models

### NeuTTS

Acepta antes los términos del modelo (ver arriba).

    hf auth login
    strix-serve gufo extension install extensions/neutts_mini --yes
    extensions/neutts_mini/tools/get_model.sh $M/neutts-mini-1
    echo "--model /models/neutts-mini-1" > $M/neutts-mini-1/strix-serve.args
    strix-serve add tts neutts-mini-1

La línea de `strix-serve.args` es necesaria: la carpeta tiene tres `.gguf` y `strix-serve`
podría pasar el equivocado.

### OpenVoice

    strix-serve gufo extension install extensions/openvoice_vc --yes   # mira si dice Vulkan ON u OFF
    extensions/openvoice_vc/tools/get_model.sh $M/openvoice-vc
    mkdir -p $M/openvoice-vc/voces                                     # un WAV por voz
    printf '%s\n' "--vc-voices /models/openvoice-vc/voces" "--root /tmp/media-jobs" \
      > $M/openvoice-vc/strix-serve.args
    strix-serve add audio-generation openvoice-vc

Con `Vulkan OFF` funciona en CPU. Para forzar la CPU en un módulo con Vulkan, añade
`OPENVOICE_VC_BACKEND=cpu` a `~/.strix-serve/engines/gufo/config`.

### SeamlessM4T v2

Genera antes el GGUF (ver [Voz a texto y traducción](#voz-a-texto-y-traducción-seamless_m4t_v2)).

    strix-serve gufo extension install extensions/seamless_m4t_v2 --yes
    mkdir -p $M/seamless-m4t-v2
    cp models/seamless/m4t-f16.gguf $M/seamless-m4t-v2/
    strix-serve add asr seamless-m4t-v2
    strix-serve add tts seamless-m4t-v2

### Probar

`add` muestra la dirección de cada servicio (8081, 8082…); usa el puerto que te dé.

    strix-serve gufo extension list
    curl -s http://127.0.0.1:8081/v1/audio/speech -H 'Content-Type: application/json' \
      -d '{"model":"gufo/neutts-mini-1-tts","input":"Hola","voice":"lucia",
           "response_format":"wav"}' -o hola.wav

* En la API cada modelo se llama `gufo/<id>-<modalidad>`, por ejemplo
  `gufo/openvoice-vc-audio-generation`.
* Sin el stack levantado, usa `strix-serve up --tts neutts-mini-1` en lugar de `add`.
* Registros: `strix-serve logs gufo-neutts-mini-1-tts` (o el del servicio que sea).

## Banco de pruebas: `bench`

Con el servidor ya en marcha:

    cd bench
    python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
    .venv/bin/python bench.py tts --url http://127.0.0.1:8080 --model neutts-mini-1

Para conversión de voz, ver [`bench/README.md`](bench/README.md).

## Uso responsable

Clona o convierte solo voces de personas que te hayan dado permiso. El audio generado no
lleva marca de agua. Antes de un uso comercial (por ejemplo, anuncios), revisa la columna
de licencias.

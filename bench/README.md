# Banco de pruebas

Mide las extensiones de voz contra un `gufo serve` en marcha. No compila ni arranca nada.

    python3 -m venv .venv && .venv/bin/pip install -r requirements.txt

## Texto a voz

    .venv/bin/python bench.py tts --url http://127.0.0.1:8080 --model neutts-mini-1

Los casos están en `cases.json` (idiomas, números, texto largo, streaming y peticiones
que deben fallar). Usa las voces de NeuTTS; para otro modelo, pasa otro `--cases`.

## Conversión de voz

    curl -LO https://github.com/k2-fsa/sherpa-onnx/releases/download/speaker-recongition-models/wespeaker_en_voxceleb_resnet34_LM.onnx
    .venv/bin/python bench.py vc --url http://127.0.0.1:8081 \
      --source habla1.wav habla2.wav --target voz.wav \
      --speaker-model wespeaker_en_voxceleb_resnet34_LM.onnx

Prueba cada `--source` con cada `--target`. Usa grabaciones propias o con permiso.

## Qué mide

| Columna | Significado |
|---|---|
| `seconds`, `rtf` | tiempo de la petición y tiempo / duración del audio |
| `first_audio_s` | tiempo hasta el primer audio en streaming |
| `cer` | error por carácter entre el texto esperado y lo que entiende Whisper (falla sobre 0,25) |
| `sim_target`, `sim_source`, `sim_before` | coseno de hablante: salida contra objetivo, salida contra fuente, fuente contra objetivo |

Un caso de conversión falla si cambia la duración, si el CER pasa el umbral o si la
salida no se acerca a la voz objetivo. `--json fichero` guarda los resultados;
`--whisper none` omite la transcripción. El CER depende del transcriptor: Whisper escribe
el chino en caracteres tradicionales y acorta frases repetidas.

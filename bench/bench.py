#!/usr/bin/env python3
"""Banco de pruebas de las extensiones de voz contra un `gufo serve` en marcha.

  bench.py tts --url http://127.0.0.1:8080 --model neutts-mini-1
  bench.py vc  --url http://127.0.0.1:8081 --source a.wav --target b.wav

Mide velocidad y errores solo con la libreria estandar. Con faster-whisper
compara ademas el texto, y con sherpa-onnx el parecido de hablante
(ver README.md). Sale con codigo 1 si algun caso falla.
"""
import argparse
import base64
import io
import json
import re
import statistics
import sys
import time
import unicodedata
import urllib.error
import urllib.request
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent


# --- HTTP y audio -----------------------------------------------------------
def http(url, body=None, timeout=900):
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(url, data, {"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return response.status, response.read()
    except urllib.error.HTTPError as error:
        return error.code, error.read()


def read_wav(data):
    with wave.open(io.BytesIO(data)) as w:
        if w.getsampwidth() != 2:
            raise ValueError("expected 16-bit PCM")
        expected = w.getnframes() * w.getsampwidth() * w.getnchannels()
        frames = w.readframes(w.getnframes())
        if not expected or len(frames) != expected:
            raise ValueError(f"truncated or empty WAV: {len(frames)} of {expected} bytes")
        rate, channels = w.getframerate(), w.getnchannels()
    return frames, rate, channels


def seconds(data):
    frames, rate, channels = read_wav(data)
    return len(frames) / 2 / channels / rate


def to_16k(data):
    """float32 mono a 16 kHz, con paso bajo antes de bajar de frecuencia."""
    import numpy as np

    frames, rate, channels = read_wav(data)
    x = np.frombuffer(frames, np.int16).astype(np.float32) / 32768
    x = x.reshape(-1, channels).mean(axis=1)
    if rate != 16000:
        if rate > 16000:
            cut = 16000 / rate
            taps = np.sinc(np.arange(-64, 65) * cut) * np.hamming(129) * cut
            x = np.convolve(x, taps, "same")
        x = np.interp(np.arange(0, len(x), rate / 16000), np.arange(len(x)), x)
    return x.astype(np.float32)


# --- Metricas opcionales ----------------------------------------------------
class Transcriber:
    def __init__(self, size):
        self.model = None
        if size == "none":
            return
        try:
            from faster_whisper import WhisperModel
        except ImportError:
            print("aviso: sin faster-whisper, no se comprueba el texto", file=sys.stderr)
            return
        self.model = WhisperModel(size, device="cpu", compute_type="int8")

    def __call__(self, data, language=None):
        if self.model is None:
            return None, None
        segments, info = self.model.transcribe(to_16k(data), language=language, beam_size=5)
        return " ".join(s.text for s in segments).strip(), info.language


def normalize(text, language):
    text = unicodedata.normalize("NFKC", text).lower()
    text = "".join(c for c in text if c.isalnum() or c.isspace())
    return re.sub(r"\s+", "" if language in ("zh", "ja") else " ", text).strip()


def cer(reference, hypothesis, language):
    """Distancia de edicion por caracter, sobre el texto normalizado."""
    a, b = normalize(reference, language), normalize(hypothesis, language)
    if not a:
        return 0.0 if not b else 1.0
    row = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        previous, row[0] = row[0], i
        for j, cb in enumerate(b, 1):
            previous, row[j] = row[j], min(row[j] + 1, row[j - 1] + 1, previous + (ca != cb))
    return row[-1] / len(a)


class Speaker:
    def __init__(self, model):
        self.extractor = None
        if not model:
            return
        import sherpa_onnx

        config = sherpa_onnx.SpeakerEmbeddingExtractorConfig(model=str(model), num_threads=2)
        self.extractor = sherpa_onnx.SpeakerEmbeddingExtractor(config)

    def embed(self, data):
        import numpy as np

        stream = self.extractor.create_stream()
        stream.accept_waveform(16000, to_16k(data))
        stream.input_finished()
        e = np.array(self.extractor.compute(stream))
        return e / np.linalg.norm(e)

    def similarity(self, a, b):
        if self.extractor is None:
            return None
        return float(self.embed(a) @ self.embed(b))


# --- Texto a voz ------------------------------------------------------------
def stream_first_audio(url, body):
    request = urllib.request.Request(
        url + "/v1/audio/speech",
        json.dumps({**body, "response_format": "pcm", "stream_format": "audio"}).encode(),
        {"Content-Type": "application/json"},
    )
    start = time.time()
    with urllib.request.urlopen(request, timeout=900) as response:
        if not response.read1(65536):
            raise ValueError("empty stream")
        first = time.time() - start
        # Sin tamano: asi una respuesta cortada lanza IncompleteRead.
        response.read()
    return first


def run_tts(args, transcribe):
    cases = json.loads(Path(args.cases).read_text(encoding="utf-8"))
    rows = []
    for case in cases["speech"]:
        body = {"model": args.model, "input": case["input"] * case.get("repeat", 1)}
        body.update({k: case[k] for k in ("voice", "language") if k in case})
        row = {"case": case["name"], "ok": True}
        start = time.time()
        status, data = http(args.url + "/v1/audio/speech", {**body, "response_format": "wav"})
        row["seconds"] = round(time.time() - start, 3)
        if status != 200:
            row.update(ok=False, error=f"HTTP {status}: {data[:160]!r}")
            rows.append(row)
            continue
        try:
            row["audio_s"] = round(seconds(data), 2)
        except (ValueError, EOFError, wave.Error) as error:
            row.update(ok=False, error=f"WAV: {error}")
            rows.append(row)
            continue
        row["rtf"] = round(row["seconds"] / max(row["audio_s"], 1e-6), 3)
        language = case.get("asr")
        heard, _ = transcribe(data, language)
        if heard is not None and language:
            expected = case.get("heard", body["input"])
            row["cer"] = round(cer(expected, heard, language), 3)
            row["ok"] = row["cer"] <= case.get("max_cer", args.max_cer)
        if case.get("stream"):
            try:
                row["first_audio_s"] = round(stream_first_audio(args.url, body), 3)
            except Exception as error:  # el caso falla, el banco sigue
                row.update(ok=False, error=f"stream: {error}")
        rows.append(row)
    for case in cases["speech_errors"]:
        status, data = http(args.url + "/v1/audio/speech", {"model": args.model, **case["body"]})
        row = {"case": case["name"], "ok": status == case["status"], "status": status}
        if not row["ok"]:
            row["error"] = f"expected {case['status']}: {data[:160]!r}"
        rows.append(row)
    return rows


# --- Conversion de voz ------------------------------------------------------
def convert(url, model, body, timeout=900):
    """Crea el trabajo, espera y descarga: (wav, None) o (None, error)."""
    path = url + "/v1/audio/sound-effects"
    status, data = http(path, {"model": model, **body})
    if status != 202:
        return None, f"HTTP {status}: {data[:200]!r}"
    job = json.loads(data)["id"]
    deadline = time.time() + timeout
    while time.time() < deadline:
        status, data = http(f"{path}/{job}")
        if status != 200:
            return None, f"poll: HTTP {status}: {data[:200]!r}"
        state = json.loads(data)
        if state["status"] == "completed":
            status, data = http(f"{path}/{job}/content")
            return (data, None) if status == 200 else (None, f"content: HTTP {status}")
        if state["status"] not in ("queued", "in_progress", "running"):
            return None, f"{state['status']}: {state.get('error')}"
        time.sleep(0.1)
    return None, "timeout"


def b64(data):
    return base64.b64encode(data).decode()


def data_url(data):
    return "data:audio/wav;base64," + b64(data)


def run_vc(args, transcribe):
    speaker = Speaker(args.speaker_model)
    # Dos ficheros pueden llamarse igual: entonces la etiqueta es la ruta.
    stems = [Path(p).stem for p in args.target]
    targets = [(s if stems.count(s) == 1 else p, Path(p).read_bytes())
               for s, p in zip(stems, args.target)]
    rows = []
    for source_path in args.source:
        source = Path(source_path).read_bytes()
        said, language = transcribe(source)
        for name, target in targets:
            row = {"case": f"{Path(source_path).stem}->{name}", "ok": True}
            start = time.time()
            out, error = convert(args.url, args.model, {
                "reference_audio": data_url(source),
                "gufo": {"target_audio": b64(target)},
            })
            row["seconds"] = round(time.time() - start, 3)
            if error:
                row.update(ok=False, error=error)
                rows.append(row)
                continue
            try:
                row["audio_s"] = round(seconds(out), 2)
            except (ValueError, EOFError, wave.Error) as error:
                row.update(ok=False, error=f"WAV: {error}")
                rows.append(row)
                continue
            row["rtf"] = round(row["seconds"] / max(row["audio_s"], 1e-6), 3)
            row["ok"] = abs(row["audio_s"] - seconds(source)) <= 0.1 + 0.01 * seconds(source)
            heard, _ = transcribe(out, language)
            if heard is not None:
                row["cer"] = round(cer(said, heard, language), 3)
                row["ok"] = row["ok"] and row["cer"] <= args.max_cer
            similarity = speaker.similarity(out, target)
            if similarity is not None:
                row["sim_target"] = round(similarity, 3)
                row["sim_source"] = round(speaker.similarity(out, source), 3)
                row["sim_before"] = round(speaker.similarity(source, target), 3)
                # Debe acercarse al objetivo respecto al audio sin convertir.
                # Si ya eran el mismo hablante, no hay nada que comprobar.
                if row["sim_before"] < 0.6:
                    row["ok"] = row["ok"] and row["sim_target"] > row["sim_before"]
            rows.append(row)

    voice = data_url(Path(args.source[0]).read_bytes())
    target = {"target_audio": b64(targets[0][1])}
    errors = [
        ("no_source", {"gufo": target}),
        ("no_target", {"reference_audio": voice}),
        ("unknown_voice", {"reference_audio": voice, "prompt": "nobody-here"}),
        ("both_targets", {"reference_audio": voice, "prompt": "x", "gufo": target}),
        ("bad_temperature", {"reference_audio": voice, "gufo": {**target, "temperature": 7}}),
    ]
    for name, body in errors:
        status, _ = http(args.url + "/v1/audio/sound-effects", {"model": args.model, **body})
        rows.append({"case": name, "ok": status == 400, "status": status})
    return rows


# --- Informe ----------------------------------------------------------------
def report(rows, out):
    keys = []
    for row in rows:
        keys += [k for k in row if k not in keys and k != "error"]
    print("| " + " | ".join(keys) + " |")
    print("|" + "---|" * len(keys))
    for row in rows:
        print("| " + " | ".join(str(row.get(k, "")) for k in keys) + " |")
    failed = [r for r in rows if not r["ok"]]
    for row in failed:
        print(f"FALLO {row['case']}: {row.get('error', 'fuera de umbral')}")
    rtf = [r["rtf"] for r in rows if "rtf" in r]
    median = f", RTF mediano {statistics.median(rtf):.3f}" if rtf else ""
    print(f"\n{len(rows) - len(failed)}/{len(rows)} casos bien{median}")
    if out:
        Path(out).write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")
    return 1 if failed else 0


def main():
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--url", required=True)
    common.add_argument("--whisper", default="small", help="tamano de faster-whisper o 'none'")
    common.add_argument("--max-cer", type=float, default=0.25)
    common.add_argument("--json", help="guarda los resultados en este fichero")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="suite", required=True)
    tts = sub.add_parser("tts", parents=[common])
    tts.add_argument("--model", default="neutts-mini-1")
    tts.add_argument("--cases", default=str(HERE / "cases.json"))
    vc = sub.add_parser("vc", parents=[common])
    vc.add_argument("--model", default="openvoice-vc")
    vc.add_argument("--source", nargs="+", required=True, help="WAV con lo que se dice")
    vc.add_argument("--target", nargs="+", required=True, help="WAV con la voz objetivo")
    vc.add_argument("--speaker-model", help="ONNX de verificacion de hablante")
    args = parser.parse_args()
    run = run_tts if args.suite == "tts" else run_vc
    return report(run(args, Transcriber(args.whisper)), args.json)


if __name__ == "__main__":
    sys.exit(main())

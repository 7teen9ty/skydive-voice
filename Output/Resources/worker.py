"""Serve local OCR requests, or explicitly create examples from a fixed phrase."""
import os
import base64
import contextlib
import io
import json
import socket
import signal
import sys
import tempfile
import time
from pathlib import Path

VOICES = ("Vivian", "Serena", "Ono_Anna", "Sohee")
LANGUAGES = ("Russian", "English")
PREVIEW_PHRASE = "Здравствуйте! Это пример женского голоса модели Qwen. Как вам звучание?"


def send(protocol, event, **fields):
    body = json.dumps({"event": event, **fields}, separators=(",", ":"),
                      allow_nan=False).encode("utf-8")
    protocol.write(len(body).to_bytes(4, "big"))
    protocol.write(body)
    protocol.flush()


def offline(event, args):
    if event == "socket.getaddrinfo" or (
        event in {"socket.connect", "socket.sendto"} and args[0].family != socket.AF_UNIX
    ):
        raise PermissionError


def load(root, cache):
    model_dir = root / "model"
    if not root.is_absolute() or not all((model_dir / name).is_file() for name in (
        "config.json", "generation_config.json", "model.safetensors",
        "speech_tokenizer/config.json", "speech_tokenizer/model.safetensors",
    )):
        raise ValueError
    os.environ.update(
        HOME=str(cache), HF_HOME=str(cache / "hf"), HF_HUB_OFFLINE="1",
        TRANSFORMERS_OFFLINE="1", HF_HUB_DISABLE_TELEMETRY="1",
        HF_HUB_DISABLE_IMPLICIT_TOKEN="1", DO_NOT_TRACK="1",
        GRADIO_ANALYTICS_ENABLED="False", TOKENIZERS_PARALLELISM="false",
        NUMBA_CACHE_DIR=str(cache / "numba"), XDG_CACHE_HOME=str(cache / "cache"),
        TORCH_HOME=str(cache / "torch"), PYTORCH_ENABLE_MPS_FALLBACK="0",
    )
    sys.addaudithook(offline)
    import torch
    from qwen_tts import Qwen3TTSModel

    torch.set_num_threads(4)
    torch.manual_seed(42)
    engine = Qwen3TTSModel.from_pretrained(
        str(model_dir), device_map="cpu", dtype=torch.float32,
        attn_implementation="eager", local_files_only=True,
    )
    model = engine.model.eval()
    if (model.tts_model_type != "custom_voice" or model.tts_model_size != "0b6"
            or model.tokenizer_type != "qwen3_tts_tokenizer_12hz"
            or not set(map(str.lower, VOICES)) <= set(engine.get_supported_speakers())
            or not set(map(str.lower, LANGUAGES)) <= set(engine.get_supported_languages())):
        raise ValueError
    for module in (model, model.speech_tokenizer.model):
        if module.device.type != "cpu" or module.dtype != torch.float32:
            raise ValueError
    return engine


def receive(stream):
    line = stream.readline(8193)
    if not line:
        return None
    if len(line) > 8192 or not line.endswith(b"\n"):
        raise ValueError
    req = json.loads(line.decode("utf-8"))
    if not isinstance(req, dict) or req.keys() != {"text", "language", "speaker"}:
        raise ValueError
    text = req["text"]
    if (req["speaker"] not in VOICES or req["language"] not in LANGUAGES
            or not isinstance(text, str) or not text.strip() or len(text) > 400):
        raise ValueError
    return req


def synthesize(engine, text, language, speaker):
    import numpy as np
    import soundfile as sf
    import torch

    # 12.5 codec frames/s. Bound runaway generation and keep the reply below 4 MiB.
    limit = min(720, max(160, 48 + 2 * len(text)))
    start = time.monotonic()
    with torch.inference_mode():
        wavs, rate = engine.generate_custom_voice(
            text=text, speaker=speaker, language=language, max_new_tokens=limit,
        )
    elapsed = time.monotonic() - start
    pcm = np.asarray(wavs[0], dtype=np.float32).reshape(-1)
    if (rate != 24000 or not 0 < pcm.size <= 60 * rate
            or not np.isfinite(pcm).all() or np.max(np.abs(pcm)) < 0.001):
        raise ValueError
    audio = io.BytesIO()
    sf.write(audio, pcm, rate, format="WAV", subtype="PCM_16")
    return audio.getvalue(), round(elapsed, 3), round(pcm.size / rate, 3)


def create_previews(root, engine):
    # Generate on the same filesystem. Expose only a complete set and never
    # merge with an existing directory, even if it contains only one example.
    destination = root / "Previews"
    with tempfile.TemporaryDirectory(prefix=".previews-", dir=root) as stage:
        folder = Path(stage) / "Previews"
        folder.mkdir(mode=0o700)
        for number, speaker in enumerate(VOICES, 1):
            audio, _, _ = synthesize(engine, PREVIEW_PHRASE, "Russian", speaker)
            with (folder / f"{number:02d}-{speaker}.wav").open("xb") as out:
                out.write(audio)
        if os.path.lexists(destination):
            raise FileExistsError
        folder.rename(destination)


@contextlib.contextmanager
def isolated_cache():
    previous = os.getcwd()
    with tempfile.TemporaryDirectory(prefix="skydive-qwen-") as cache:
        try:
            os.chdir(cache)
            yield Path(cache)
        finally:
            os.chdir(previous)


def main(args, stream, protocol):
    previews = len(args) == 2 and args[1] == "--previews"
    stage = "load"
    started = time.monotonic()
    try:
        if len(args) != 1 and not previews:
            raise ValueError
        root = Path(args[0])
        if not root.is_absolute():
            raise ValueError
        if previews and os.path.lexists(root / "Previews"):
            print("Путь Previews уже существует. Файлы оставлены без изменений.", file=sys.stderr)
            return 1
        with isolated_cache() as cache:
            engine = load(root, cache)
            if previews:
                create_previews(root, engine)
                return 0
            send(protocol, "ready", load_s=round(time.monotonic() - started, 3), voices=VOICES)
            while True:
                stage = "request"
                req = receive(stream)
                if req is None:
                    return 0
                stage = "synthesis"
                audio, elapsed, duration = synthesize(engine, **req)
                send(protocol, "audio", speaker=req["speaker"], synthesis_s=elapsed,
                     duration_s=duration, wav=base64.b64encode(audio).decode("ascii"))
                del req
                del audio
    except Exception:
        # Do not forward exception details, which can include recognized text.
        if previews:
            print("Не удалось создать примеры. Проверьте локальную модель и права записи.", file=sys.stderr)
        else:
            send(protocol, "error", code=stage)
        return 1


if __name__ == "__main__":
    os.umask(0o077)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1 if "--previews" in sys.argv else 0))
    # Redirect before importing any third-party libraries, including native ones.
    with os.fdopen(os.dup(1), "wb") as output:
        os.dup2(2, 1)
        sys.exit(main(sys.argv[1:], sys.stdin.buffer, output))

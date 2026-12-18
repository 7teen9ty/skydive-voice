"""One offline MLX Audio session. NDJSON in, length-prefixed JSON with PCM16LE out."""
import base64
import contextlib
import importlib.util
import json
import os
from pathlib import Path
import signal
import socket
import sys
import tempfile
import time

VOICES = ("Vivian", "Serena", "Ono_Anna", "Sohee")
LANGUAGES = ("Russian", "English")
RATE = 24000
MAX_FRAMES = 180 * RATE


def send(output, event, **fields):
    packet = json.dumps({"event": event, **fields}, separators=(",", ":"),
                        allow_nan=False).encode("utf-8")
    output.write(len(packet).to_bytes(4, "big") + packet)
    output.flush()


def offline(event, args):
    if event == "socket.getaddrinfo" or (
        event in {"socket.connect", "socket.sendto"} and args[0].family != socket.AF_UNIX
    ):
        raise PermissionError


def load(root, cache):
    path = root / "model"
    if not root.is_absolute() or not all((path / filename).is_file() for filename in (
        "config.json", "generation_config.json", "model.safetensors",
        "tokenizer_config.json", "vocab.json", "merges.txt",
        "speech_tokenizer/config.json", "speech_tokenizer/model.safetensors",
    )):
        raise ValueError
    os.environ.update(HOME=cache, TMPDIR=cache, XDG_CACHE_HOME=cache, HF_HOME=cache,
                      HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
                      HF_HUB_DISABLE_IMPLICIT_TOKEN="1", HF_HUB_DISABLE_TELEMETRY="1",
                      DO_NOT_TRACK="1", TOKENIZERS_PARALLELISM="false")
    sys.addaudithook(offline)
    # Isolated Python (-I) excludes the script directory from sys.path.
    spec = importlib.util.spec_from_file_location("number_words", Path(__file__).with_name("number_words.py"))
    numbers = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = numbers
    spec.loader.exec_module(numbers)

    import mlx.core as mx
    from mlx_audio.tts.utils import load_model

    if not mx.metal.is_available():
        raise RuntimeError
    mx.set_default_device(mx.gpu)
    mx.random.seed(42)
    model = load_model(path, strict=True)
    if (model.config.model_type != "qwen3_tts" or model.config.tts_model_type != "custom_voice"
            or model.config.tts_model_size != "0b6" or model.sample_rate != RATE
            or model.speech_tokenizer is None or model.tokenizer is None
            or not set(map(str.lower, VOICES)) <= set(model.supported_speakers)
            or not set(map(str.lower, LANGUAGES)) <= set(model.supported_languages)):
        raise ValueError
    mx.synchronize()
    return model, mx, numbers.normalize_numbers


def unique_keys(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError
    return obj


def receive(stream):
    line = stream.readline(8193)
    if not line:
        return None
    if len(line) > 8192 or not line.endswith(b"\n"):
        raise ValueError
    req = json.loads(line.decode("utf-8"), object_pairs_hook=unique_keys)
    if not isinstance(req, dict) or req.keys() != {"id", "text", "language", "speaker"}:
        raise ValueError
    text = req["text"]
    if (type(req["id"]) is not int or req["id"] <= 0
            or req["speaker"] not in VOICES or req["language"] not in LANGUAGES
            or not isinstance(text, str) or not text.strip() or len(text) > 400):
        raise ValueError
    text.encode("utf-8")  # Reject escaped unpaired surrogates before tokenization.
    return req


def parts(text):
    # Expanded numerals may exceed the reader's original 170-character groups.
    text = text.strip()
    while len(text) > 170:
        breaks = [i for i in range(1, 171) if text[i].isspace()]
        ends = [i for i in breaks if i >= 40 and text[i-1] in ".!?…"]
        cut = (ends or breaks or [170])[-1]
        yield text[:cut].rstrip()
        text = text[cut:].lstrip()
    if text:
        yield text


def synthesize(model, mx, normalize, output, req):
    import numpy as np

    started = time.monotonic()
    tag = {"id": req["id"], "speaker": req["speaker"]}
    text = normalize(req["text"], req["language"])
    seq = frames = 0
    send_s = 0.0
    for phrase in parts(text):
        audible = False
        limit = min(720, max(160, 48 + 2 * len(phrase)))
        for result in model.generate(
            text=phrase, lang_code=req["language"], voice=req["speaker"], max_tokens=limit,
            temperature=0.9, top_k=50, top_p=1.0, repetition_penalty=1.05,
            stream=True, streaming_interval=0.48, verbose=False,
        ):
            if result.sample_rate != RATE:
                raise ValueError
            arr = result.audio.astype(mx.float32)
            mx.eval(arr)
            pcm = np.asarray(arr)
            if (pcm.ndim != 1 or not pcm.size or frames + pcm.size > MAX_FRAMES
                    or not np.isfinite(pcm).all()):
                raise ValueError
            if np.max(np.abs(pcm)) >= .001:
                audible = True
            for pos in range(0, pcm.size, RATE):
                block = pcm[pos:pos+RATE]
                raw = np.clip(np.rint(block * 32768), -32768, 32767).astype("<i2").tobytes()
                # Do not attribute a full player buffer / blocked pipe to the GPU.
                sending = time.monotonic()
                send(output, "chunk", **tag, seq=seq, pcm=base64.b64encode(raw).decode("ascii"))
                send_s += time.monotonic() - sending
                frames += block.size
                seq += 1
        if not audible:
            raise ValueError
    if not frames:
        raise ValueError
    # Exact multiples of the streaming interval have no final partial chunk.
    send(output, "end", **tag, chunks=seq, frames=frames,
         synthesis_s=round(time.monotonic() - started - send_s, 6), send_s=round(send_s, 6))


def serve(root, stream, output):
    stage = "load"
    started = time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix="skydive-mlx-") as cache, contextlib.chdir(cache):
            model, mx, normalize = load(root, cache)
            send(output, "ready", protocol=2, voices=VOICES, rate=RATE,
                 load_s=round(time.monotonic() - started, 3))
            while True:
                stage = "request"
                req = receive(stream)
                if req is None:
                    return 0
                stage = "synthesis"
                synthesize(model, mx, normalize, output, req)
                del req
    except BrokenPipeError:
        return 0
    except Exception:
        # Exception text and native logs can contain recognized user text.
        with contextlib.suppress(BrokenPipeError):
            send(output, "error", code=stage)
        return 1


def main():
    os.umask(0o077)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    with os.fdopen(os.dup(1), "wb") as output:
        with open(os.devnull, "wb") as sink:
            os.dup2(sink.fileno(), 1)
            os.dup2(sink.fileno(), 2)
        return serve(Path(sys.argv[1]), sys.stdin.buffer, output)


if __name__ == "__main__":
    sys.exit(main())

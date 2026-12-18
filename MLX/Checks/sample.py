"""Check the offline worker on fixed phrases or generate optional local previews."""
import argparse
import base64
import json
import os
from pathlib import Path
import struct
import subprocess
import threading
from time import monotonic
import wave

ROOT = Path(__file__).resolve().parents[1]
SUPPORT = Path.home() / "Library/Application Support/Skydive Voice"
RATE = 24000
PHRASES = ("Встреча в 15 часов 30 минут, кабинет 24.", "Скидка 25 процентов.")
VOICES = ("Vivian", "Serena", "Ono_Anna", "Sohee")
PREVIEW = "Здравствуйте! Это пример голоса для чтения текста."


def home(key, default):
    path = Path(os.environ.get(key, SUPPORT / default))
    if not path.is_absolute():
        raise SystemExit(f"{key} must be an absolute path.")
    return path.resolve()


def receive(pipe):
    size = int.from_bytes(pipe.read(4), "big")
    if not 0 < size <= 65536:
        raise RuntimeError("Invalid worker frame or EOF")
    packet = json.loads(pipe.read(size))
    if packet["event"] == "error":
        raise RuntimeError(packet["code"])
    return packet


def sample(proc, index, speaker, text):
    request = dict(id=index, speaker=speaker, language="Russian", text=text)
    audio = bytearray()
    chunks = 0
    started = monotonic()
    proc.stdin.write(json.dumps(request).encode() + b"\n")
    proc.stdin.flush()
    while True:
        msg = receive(proc.stdout)
        elapsed = monotonic() - started
        assert msg["id"] == index and msg["speaker"] == speaker
        if msg["event"] == "end":
            break
        assert msg["event"] == "chunk" and msg["seq"] == chunks
        data = base64.b64decode(msg["pcm"], validate=True)
        assert 0 < len(data) <= 2 * RATE and len(data) % 2 == 0
        if not chunks:
            first = elapsed
        audio.extend(data)
        chunks += 1
    frames = len(audio) // 2
    assert chunks == msg["chunks"] and 0 < frames == msg["frames"] <= RATE * 180
    samples = [n for n, in struct.iter_unpack("<h", audio)]
    peak = max(map(abs, samples))
    assert peak > 0
    return audio, dict(id=index, speaker=speaker, chunks=chunks, frames=frames, audio_s=round(frames / RATE, 4),
                       first_s=round(first, 4), elapsed_s=round(elapsed, 4),
                       rtf=round(elapsed * RATE / frames, 4), peak=round(peak / 32768, 6),
                       clipped=samples.count(-32768) + samples.count(32767))


def write_wav(path, pcm, exclusive=False):
    with path.open("xb" if exclusive else "wb") as stream, wave.open(stream, "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", ""))
        wav.writeframes(pcm)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--previews", action="store_true", help="Create four WAV files in Previews.")
    previews = parser.parse_args().previews
    source = home("SKYDIVE_QWEN_HOME", "Qwen")
    mlx = home("SKYDIVE_MLX_HOME", "MLX")
    res = ROOT / "Skydive Voice MLX.app/Contents/Resources"
    requests = [("Sohee", text) for text in PHRASES]
    if previews:
        folder = ROOT / "Previews"
        paths = [folder / f"{i:02d}-{voice}.wav" for i, voice in enumerate(VOICES, 1)]
        if folder.is_symlink() or any(p.exists() or p.is_symlink() for p in paths):
            raise SystemExit("Move existing preview files or the Previews symlink before generating new audio.")
        requests = [(voice, PREVIEW) for voice in VOICES]
    if previews or not res.is_dir():
        res = ROOT / "Resources"
    if not (source / "model").is_dir() or not os.access(mlx / ".venv/bin/python", os.X_OK):
        raise SystemExit("Check the local Qwen model and MLX environment. See MLX/README.md.")
    cmd = ["/usr/bin/sandbox-exec", "-D", f"SOURCE={source}", "-D", f"MLX={mlx}",
           "-f", res / "offline.sb", mlx / ".venv/bin/python", "-I", "-B", "-u",
           res / "worker.py", source]
    started = monotonic()
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        timer = threading.Timer(300, proc.kill)
        timer.start()
        try:
            ready = receive(proc.stdout)
            startup = monotonic() - started
            assert ready["event"] == "ready" and ready["protocol"] == 2 and ready["rate"] == RATE
            results = [sample(proc, i, voice, text) for i, (voice, text) in enumerate(requests, 1)]
            proc.stdin.close()
            if proc.wait(timeout=15) != 0:
                raise RuntimeError("Worker failed at shutdown")
        finally:
            timer.cancel()
            if proc.poll() is None:
                proc.kill()
    if previews:
        folder.mkdir(exist_ok=True)
        for path, (pcm, _) in zip(paths, results):
            write_wav(path, pcm, exclusive=True)
        print("Created four local voice previews in Previews.")
        return
    path = ROOT / "Results/sample.wav"
    path.parent.mkdir(exist_ok=True)
    write_wav(path, bytes(2 * RATE // 4).join(audio for audio, _ in results))
    print(json.dumps(dict(startup_s=round(startup, 4), phrases=[m for _, m in results]), indent=2))


if __name__ == "__main__":
    main()

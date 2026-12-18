"""Real device, zeroed output, fixed data. Also interrupt our own child mid-play."""
import os
from pathlib import Path
import signal
import subprocess
import threading
from time import monotonic, sleep

APP = Path(__file__).resolve().parents[1] / "Skydive Voice MLX.app/Contents/MacOS/SkydiveVoice"


def check(cancel=False, long_text=False):
    command = [APP, "--qa-stream-check"]
    if long_text:
        command.append("long")
    with subprocess.Popen(command, stdout=subprocess.PIPE, text=True) as process:
        watchdog = threading.Timer(210, process.kill)
        watchdog.start()
        try:
            sent = None
            result = None
            for line in process.stdout:
                print(line.rstrip(), flush=True)
                if cancel and line.startswith("PLAY ") and sent is None:
                    sleep(0.35)
                    sent = monotonic()
                    process.send_signal(signal.SIGINT)
                if line.startswith("CHECK "):
                    result = dict(kv.split("=", 1) for kv in line.split()[1:])
            status = process.wait(timeout=5)
            if cancel:
                assert sent and result is None and status == 130
                elapsed = monotonic() - sent
                print(f"cancel_to_process_exit_s={elapsed:.3f}", flush=True)
                assert elapsed < 3
            else:
                assert status == 0 and result and result["finished"] == result["muted"] == "YES"
                assert int(result["parts"]) >= 2 and int(result["chunks"]) >= 3
                assert int(result["frames"]) > 0 and result["frames"] == result["played"]
                assert float(result["peak_buffer_s"]) <= 8
                if long_text:
                    assert int(result["frames"]) > 2 * 8 * 24000
                assert float(result["render_s"]) < float(result["synthesis_s"])
                assert int(result["underruns"]) == 0
        finally:
            watchdog.cancel()
            if process.poll() is None:
                process.kill()


if __name__ == "__main__":
    for key in ("SKYDIVE_QWEN_HOME", "SKYDIVE_MLX_HOME"):
        if key in os.environ and not Path(os.environ[key]).is_absolute():
            raise SystemExit(f"{key} must be an absolute path.")
    check()
    check(long_text=True)
    check(cancel=True)

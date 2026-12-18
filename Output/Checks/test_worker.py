"""Standard-library tests. No TTS packages, weights or audio devices required."""
import base64
import contextlib
import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SCRIPT = Path(__file__).resolve().parents[1] / "Resources" / "worker.py"
spec = importlib.util.spec_from_file_location("worker", SCRIPT)
worker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(worker)

REQUEST = {"text": "Секрет экрана", "language": "Russian", "speaker": "Sohee"}
VOICES = ["Vivian", "Serena", "Ono_Anna", "Sohee"]


def line(**changes):
    return (json.dumps({**REQUEST, **changes}, ensure_ascii=False) + "\n").encode()


def frames(data):
    rows = []
    while data:
        n = int.from_bytes(data[:4], "big")
        if not 0 < n <= len(data) - 4:
            raise AssertionError("invalid frame length")
        rows.append(json.loads(data[4:4+n].decode("utf-8")))
        data = data[4+n:]
    return rows


class WorkerTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.load = mock.Mock(return_value=object())
        self.synth = mock.Mock(return_value=(b"sample", 0.25, 1.25))

    def run_worker(self, data, *flags):
        out, errors = io.BytesIO(), io.StringIO()
        with mock.patch.object(worker, "load", self.load), \
             mock.patch.object(worker, "synthesize", self.synth), \
             contextlib.redirect_stderr(errors):
            status = worker.main([str(self.root), *flags], io.BytesIO(data), out)
        self.assertNotIn(REQUEST["text"], errors.getvalue())
        replies = frames(out.getvalue())
        self.assertNotIn(REQUEST["text"], str(replies))
        return status, replies

    def test_persistent_framing_and_eof(self):
        status, replies = self.run_worker(line() + line(text="Hi", language="English", speaker="Vivian"))
        self.assertEqual(status, 0)
        self.load.assert_called_once()
        self.assertEqual([r["event"] for r in replies], ["ready", "audio", "audio"])
        self.assertEqual(replies[0]["voices"], VOICES)
        self.assertGreaterEqual(replies[0]["load_s"], 0)
        self.assertEqual([r["speaker"] for r in replies[1:]], ["Sohee", "Vivian"])
        self.assertEqual(base64.b64decode(replies[1]["wav"]), b"sample")
        self.assertEqual(list(self.root.iterdir()), [])
        self.assertFalse(self.load.call_args.args[1].exists())

    def test_validation(self):
        self.assertEqual(worker.receive(io.BytesIO(line(text="я" * 400)))["text"], "я" * 400)
        for bad in (line(text=" "), line(text=None), line(text="я" * 401), line(speaker="sohee"),
                    line(language="Auto"), line(extra=True), b"{}\n", b"[]\n", b"\xff\n",
                    line().rstrip(), b" " * 8192 + line()):
            with self.subTest(bad=bad[:32]), self.assertRaises(ValueError):
                worker.receive(io.BytesIO(bad))

    def test_request_error_stops_before_next_line(self):
        status, replies = self.run_worker(line(speaker="unknown") + line())
        self.assertEqual(status, 1)
        self.assertEqual(replies[1:], [{"event": "error", "code": "request"}])
        self.synth.assert_not_called()

    def test_synthesis_error_never_echoes_input(self):
        self.synth.side_effect = RuntimeError(REQUEST["text"])
        status, replies = self.run_worker(line() + line())
        self.assertEqual(status, 1)
        self.synth.assert_called_once()
        self.assertEqual(replies[1:], [{"event": "error", "code": "synthesis"}])
        self.assertEqual(list(self.root.iterdir()), [])

    def test_cli_without_model_reports_only_load_error(self):
        # The empty root fails the local file check before external imports.
        proc = subprocess.run([sys.executable, "-I", "-B", "-u", str(SCRIPT), str(self.root)],
                              input=line(), capture_output=True, timeout=10)
        self.assertEqual(proc.returncode, 1)
        self.assertEqual(frames(proc.stdout), [{"event": "error", "code": "load"}])
        self.assertEqual(proc.stderr, b"")

    def test_previews_use_only_fixed_text_and_never_overwrite(self):
        self.assertEqual(self.run_worker(line(), "--previews"), (0, []))
        folder = self.root / "Previews"
        expected = ["01-Vivian.wav", "02-Serena.wav", "03-Ono_Anna.wav", "04-Sohee.wav"]
        self.assertEqual(sorted(p.name for p in folder.iterdir()), expected)
        self.assertEqual(self.synth.call_args_list, [
            mock.call(self.load.return_value,
                      "Здравствуйте! Это пример женского голоса модели Qwen. Как вам звучание?",
                      "Russian", voice) for voice in VOICES
        ])
        for name in expected:
            self.assertEqual((folder / name).read_bytes(), b"sample")
        (folder / expected[0]).write_bytes(b"user data")
        self.assertEqual(self.run_worker(b"", "--previews"), (1, []))
        self.assertEqual((folder / expected[0]).read_bytes(), b"user data")
        self.load.assert_called_once()

    def test_preview_failure_leaves_no_partial_set(self):
        self.synth.side_effect = [(b"one", 0, 1), RuntimeError(REQUEST["text"])]
        self.assertEqual(self.run_worker(line(), "--previews"), (1, []))
        self.assertEqual(list(self.root.iterdir()), [])

    def test_interrupted_preview_cleans_up(self):
        before = Path.cwd()
        self.synth.side_effect = [(b"one", 0, 1), SystemExit(1)]
        with self.assertRaises(SystemExit):
            self.run_worker(b"", "--previews")
        self.assertEqual(Path.cwd(), before)
        self.assertFalse(self.load.call_args.args[1].exists())
        self.assertEqual(list(self.root.iterdir()), [])

    def test_preview_destination_created_during_synthesis(self):
        folder = self.root / "Previews"

        def concurrent_write(engine, text, language, speaker):
            if speaker == "Sohee":
                folder.mkdir()
                (folder / "other").write_bytes(b"user data")
            return b"sample", 0, 1

        self.synth.side_effect = concurrent_write
        self.assertEqual(self.run_worker(b"", "--previews"), (1, []))
        self.assertEqual(list(folder.iterdir()), [folder / "other"])
        self.assertEqual((folder / "other").read_bytes(), b"user data")
        self.assertEqual(list(self.root.iterdir()), [folder])

    def test_preview_does_not_follow_broken_link(self):
        folder = self.root / "Previews"
        folder.symlink_to(self.root / "absent")
        self.assertEqual(self.run_worker(b"", "--previews"), (1, []))
        self.assertTrue(folder.is_symlink())
        self.load.assert_not_called()


if __name__ == "__main__":
    unittest.main()

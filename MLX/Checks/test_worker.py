"""Exercise the bundled worker with in-memory pipes and a stub audio generator."""
import base64
import importlib.util
import io
import json
from pathlib import Path
import struct
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np

FILE = Path(__file__).resolve().parents[1] / "Resources/worker.py"
spec = importlib.util.spec_from_file_location("worker", FILE)
w = importlib.util.module_from_spec(spec)
spec.loader.exec_module(w)
MX = SimpleNamespace(float32=np.float32, eval=lambda _: None)
REQUEST = dict(id=1, speaker="Sohee", language="Russian", text="Кабинет 24.")


def line(**overrides):
    return json.dumps({**REQUEST, **overrides}).encode() + b"\n"


def result(pcm, rate=24000):
    return SimpleNamespace(audio=np.array(pcm, dtype=np.float32), sample_rate=rate)


def packets(buffer):
    stream = io.BytesIO(buffer.getvalue())
    while prefix := stream.read(4):
        length, = struct.unpack(">I", prefix)
        data = stream.read(length)
        assert len(data) == length
        yield json.loads(data)


class WorkerTest(unittest.TestCase):
    def test_request_validation(self):
        self.assertIsNone(w.receive(io.BytesIO()))
        self.assertEqual(w.receive(io.BytesIO(line())), REQUEST)
        for data in (b"{", b"{}\n", b"[]\n", b"\xff\n", line()[:-1],
                     b" " * 8193 + line(), line(id=True), line(id=0), line(id=3.5),
                     line(id="2"), line(extra="x"), line(language="auto"), line(speaker="Ryan"),
                     line(text=None), line(text=" "), line(text="я" * 401), line(text="\ud800"),
                     line().replace(b"{", b'{"id": 7,')):
            with self.subTest(data=data[:60]), self.assertRaises(ValueError):
                w.receive(io.BytesIO(data))

    def run_worker(self, generator, data, normalizer=lambda text, lang: text):
        output = io.BytesIO()
        backend = SimpleNamespace(generate=generator)
        with patch.object(w, "load", return_value=(backend, MX, normalizer)) as loader:
            status = w.serve(Path("/unused"), io.BytesIO(data), output)
            loader.assert_called_once()
        decoded = list(packets(output))
        ready = decoded.pop(0)
        self.assertEqual((ready["event"], ready["rate"], ready["protocol"], ready["voices"]),
                         ("ready", 24000, 2, ["Vivian", "Serena", "Ono_Anna", "Sohee"]))
        return status, decoded

    def test_pcm_order_and_multiple_requests(self):
        calls = []
        def generate(**args):
            self.assertTrue(args["stream"])
            self.assertEqual(args["streaming_interval"], .48)
            calls.append((args["text"], args["lang_code"], args["voice"]))
            yield result([0, 1.1, -1.1, .5])
            yield result([-.5])
        status, events = self.run_worker(
            generate, line() + line(id=2, speaker="Ono_Anna", text="Check", language="English"),
            lambda text, lang: text.replace("24", "двадцать четыре"))
        self.assertEqual(status, 0)
        self.assertEqual(calls, [("Кабинет двадцать четыре.", "Russian", "Sohee"),
                                 ("Check", "English", "Ono_Anna")])
        self.assertEqual([x["event"] for x in events], ["chunk", "chunk", "end"] * 2)
        for i in range(2):
            first, last, end = events[3*i:3*i+3]
            for e in (first, last, end):
                self.assertEqual((e["id"], e["speaker"]), (i+1, calls[i][2]))
            self.assertEqual((first["seq"], last["seq"], end["frames"], end["chunks"]), (0, 1, 5, 2))
            self.assertGreaterEqual(end["synthesis_s"], 0)
            self.assertEqual(base64.b64decode(first["pcm"]), struct.pack("<4h", 0, 32767, -32768, 16384))
            self.assertEqual(base64.b64decode(last["pcm"]), struct.pack("<h", -16384))

    def test_flush_before_next_result(self):
        output = io.BytesIO()
        def generate(**args):
            yield result(np.ones(24001))
            self.assertEqual([x["seq"] for x in packets(output)], [0, 1])
            yield result([.75])
        w.synthesize(SimpleNamespace(generate=generate), MX, lambda s,l:s, output, REQUEST)
        first, last, tail, end = list(packets(output))
        self.assertEqual([len(base64.b64decode(x["pcm"])) for x in (first, last, tail)], [48000, 2, 2])
        self.assertEqual((end["frames"], end["chunks"]), (24002, 3))

    def test_post_normalization_split(self):
        expanded = "Начало. " + ("сто двадцать четыре " * 30) + "конец!"
        spoken = []
        def generate(**args):
            spoken.append(args["text"])
            yield result([.2])
        status, events = self.run_worker(generate, line(), lambda s,l: expanded)
        self.assertEqual(status, 0)
        self.assertTrue(all(0 < len(x) <= 170 for x in spoken))
        self.assertEqual(" ".join(spoken), expanded)
        self.assertEqual([e["seq"] for e in events[:-1]], list(range(len(spoken))))
        self.assertEqual(events[-1]["frames"], len(spoken))
        self.assertEqual("".join(w.parts("x"*349)), "x"*349)

    def test_fail_closed(self):
        def broken(**kw):
            yield result([0, .5])
            raise RuntimeError(kw["text"])
        for generate in (lambda **kw: [], lambda **kw: [result([])], lambda **kw: [result([0]*32)],
                         lambda **kw: [result([np.nan])], lambda **kw: [result([np.inf])],
                         lambda **kw: [result([.3], 44100)], lambda **kw: [result([[.1], [.3]])], broken):
            with self.subTest(generate=generate):
                status, events = self.run_worker(generate, line() + line(id=2))
                self.assertEqual(status, 1)
                self.assertEqual(events[-1], {"event":"error", "code":"synthesis"})
                self.assertFalse(any(e["event"] == "end" for e in events))
                self.assertNotIn(REQUEST["text"], str(events))
        with patch.object(w, "MAX_FRAMES", 3):
            status, events = self.run_worker(lambda **kw:[result([.3]*2)]*2, line())
            self.assertEqual(status, 1)
            self.assertEqual(events[-1]["event"], "error")
        status, events = self.run_worker(lambda **kw: [], line(id=0))
        self.assertEqual((status, events), (1, [{"event":"error", "code":"request"}]))

    def test_missing_model(self):
        output = io.BytesIO()
        status = w.serve(Path("/missing-model"), io.BytesIO(), output)
        self.assertEqual(status, 1)
        self.assertEqual(list(packets(output)), [{"event":"error", "code":"load"}])


if __name__ == "__main__":
    unittest.main()

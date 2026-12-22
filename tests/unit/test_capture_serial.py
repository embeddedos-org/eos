# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""sim/qemu_esp32/capture_serial.py must run on Python 3.8.

CONTRIBUTING.md supports Python 3.8 for tooling. capture_serial.py paired up
the heartbeat timestamps with itertools.pairwise(), which only exists from
3.10. On 3.8 and 3.9 the script recorded the whole board run, printed the
verdict line, and then died with AttributeError before checking the
heartbeat spacing -- after the board had already been reset and run.

This drives main() against a stand-in serial port and clock, with pairwise
removed from itertools as on 3.8/3.9.
"""

import importlib.util
import itertools
import sys
import types
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "sim" / "qemu_esp32" / "capture_serial.py"


class _Clock:
    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


def _load(monkeypatch, chunks, clock):
    class FakeSerial:
        def __init__(self, *args, **kwargs):
            self.dtr = self.rts = False
            self._chunks = list(chunks)

        def reset_input_buffer(self):
            pass

        def read(self, _n):
            clock.now += 1.0  # one line per simulated second
            return self._chunks.pop(0) if self._chunks else b""

        def close(self):
            pass

    monkeypatch.setitem(sys.modules, "serial", types.SimpleNamespace(Serial=FakeSerial))
    spec = importlib.util.spec_from_file_location("capture_serial_under_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    monkeypatch.setattr(module, "time", clock)
    return module


def test_main_checks_heartbeats_without_itertools_pairwise(monkeypatch, capsys):
    monkeypatch.delattr(itertools, "pairwise", raising=False)
    clock = _Clock()
    chunks = [
        b"rst:0x1 (POWERON_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)\n",
        b"SCHEDULER TEST PASSED\n",
        b"heartbeat tick=1000\n",
        b"heartbeat tick=2000\n",
        b"heartbeat tick=3000\n",
    ]
    module = _load(monkeypatch, chunks, clock)
    monkeypatch.setattr(sys, "argv", ["capture_serial.py", "/dev/fake", "10"])

    status = module.main()

    out = capsys.readouterr().out
    assert "heartbeat spacing: mean 1.0000s" in out, out
    assert status == 0, out

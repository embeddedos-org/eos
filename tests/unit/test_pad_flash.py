"""Tests for sim/qemu_esp32/pad_flash.py: the padded image is byte-identical."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "sim" / "qemu_esp32" / "pad_flash.py"


def _expected(data: bytes, off: int, size: int) -> bytes:
    """What the script has always written: erased flash with data at off."""
    return b"\xff" * off + data + b"\xff" * (size - off - len(data))


class TestPadFlash(unittest.TestCase):
    def _run(self, data: bytes, off: str, size: str):
        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / "in.bin"
            out = Path(td) / "out.bin"
            src.write_bytes(data)
            proc = subprocess.run(
                [sys.executable, str(SCRIPT), str(src), str(out), off, size],
                capture_output=True, text=True,
            )
            return proc, (out.read_bytes() if out.exists() else None)

    def test_image_at_offset(self):
        # Offsets on, just off, and well past the 64 KiB padding block size,
        # and an image that is not a multiple of anything.
        data = bytes((i * 7 + 3) & 0xFF for i in range(70001))
        for off in (0, 0x1000, 0xFFFF, 0x10000, 0x10001, 0x123457):
            proc, out = self._run(data, hex(off), "4MB")
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out, _expected(data, off, 4 << 20), hex(off))

    def test_image_fills_flash_exactly(self):
        data = b"\x00" * ((1 << 20) - 0x1000)
        proc, out = self._run(data, "0x1000", "1")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(out, _expected(data, 0x1000, 1 << 20))

    def test_empty_image(self):
        proc, out = self._run(b"", "0", "1MB")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(out, b"\xff" * (1 << 20))

    def test_image_too_big_is_refused(self):
        proc, _ = self._run(b"\x00" * 10, hex((1 << 20) - 9), "1MB")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("does not fit", proc.stderr)


if __name__ == "__main__":
    unittest.main()

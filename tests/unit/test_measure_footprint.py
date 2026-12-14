"""Tests for scripts/measure_footprint.py — compare() regression exit code."""

from __future__ import annotations

import json
import textwrap
import unittest
from pathlib import Path
from unittest.mock import patch

import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from scripts.measure_footprint import compare


class TestCompareExitCode(unittest.TestCase):
    """compare() must return 1 when flash or RAM grew."""

    def _write_baseline(self, tmp: Path, flash: int = 1000, ram: int = 500) -> Path:
        p = tmp / "baseline.json"
        p.write_text(json.dumps({"total": {"flash": flash, "ram": ram},
                                 "size_tool": "size"}),
                     encoding="utf-8")
        return p

    def _report(self, flash: int = 1000, ram: int = 500) -> dict:
        return {"total": {"flash": flash, "ram": ram},
                "size_tool": "size", "libraries": {}}

    def test_compare_returns_one_on_regression(self):
        """Flash grew → compare() must return 1."""
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            baseline = self._write_baseline(Path(td), flash=1000, ram=500)
            now = self._report(flash=1200, ram=500)
            result = compare(now, baseline)
        self.assertEqual(result, 1)

    def test_compare_returns_zero_when_no_growth(self):
        """No growth → compare() must return 0."""
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            baseline = self._write_baseline(Path(td), flash=1000, ram=500)
            now = self._report(flash=1000, ram=500)
            result = compare(now, baseline)
        self.assertEqual(result, 0)


class TestMainUsesCompareResult(unittest.TestCase):
    """main() must propagate compare()'s exit code into its return value."""

    def test_main_exits_one_on_regression(self):
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            build_dir = Path(td) / "build"
            build_dir.mkdir()
            baseline = Path(td) / "baseline.json"
            baseline.write_text(
                json.dumps({"total": {"flash": 1000, "ram": 500},
                             "size_tool": "size"}),
                encoding="utf-8",
            )
            fake_report = {
                "total": {"flash": 2000, "ram": 500},
                "size_tool": "size",
                "libraries": {},
            }
            with patch("scripts.measure_footprint.collect", return_value=fake_report), \
                 patch("scripts.measure_footprint.find_size_tool", return_value="size"), \
                 patch("scripts.measure_footprint.render"), \
                 patch("sys.argv", ["measure_footprint.py",
                                    "--build-dir", str(build_dir),
                                    "--compare", str(baseline)]):
                from scripts.measure_footprint import main
                status = main()
            self.assertEqual(status, 1)


class TestRenderSeparatorWidth(unittest.TestCase):
    """render()'s separator lines must span the full header width."""

    def _render_lines(self, report):
        from io import StringIO
        from scripts.measure_footprint import render
        buf = StringIO()
        with patch("sys.stdout", buf):
            render(report)
        return buf.getvalue().splitlines()

    def _sample_report(self):
        return {
            "components": {
                "eos_kernel": {"text": 1024, "data": 128, "bss": 256},
            },
            "total": {"text": 1024, "data": 128, "bss": 256,
                      "flash": 1152, "ram": 384},
        }

    def test_separator_matches_header_width(self):
        """Both separator lines must be the same length as the header."""
        lines = self._render_lines(self._sample_report())
        header = lines[0]
        top_sep = lines[1]
        # The bottom separator sits just above the TOTAL row.
        bottom_sep = next(l for l in lines[2:] if set(l) == {"-"})
        self.assertEqual(
            len(top_sep), len(header),
            f"top separator is {len(top_sep)} chars but header is {len(header)}"
        )
        self.assertEqual(
            len(bottom_sep), len(header),
            f"bottom separator is {len(bottom_sep)} chars but header is "
            f"{len(header)}"
        )


class TestScriptErrorsExitTwo(unittest.TestCase):
    """The docstring gives script errors exit code 2, distinct from the 1 of
    a budget or baseline failure. `raise SystemExit("error: ...")` exits 1,
    so a missing build directory, size tool or library looked like a
    footprint regression to the CI step reading the code."""

    def test_missing_build_dir_exits_two(self):
        from scripts.measure_footprint import main
        with patch("sys.argv", ["measure_footprint.py",
                                "--build-dir", "no-such-build-dir-eos"]):
            with self.assertRaises(SystemExit) as cm:
                main()
        self.assertEqual(cm.exception.code, 2)

    def test_missing_size_tool_exits_two(self):
        from scripts.measure_footprint import find_size_tool
        with self.assertRaises(SystemExit) as cm:
            find_size_tool("no-such-size-tool-eos")
        self.assertEqual(cm.exception.code, 2)

    def test_no_static_libraries_exits_two(self):
        import tempfile
        from scripts.measure_footprint import collect
        with tempfile.TemporaryDirectory() as td:
            with self.assertRaises(SystemExit) as cm:
                collect(Path(td), "size")
        self.assertEqual(cm.exception.code, 2)


if __name__ == "__main__":
    unittest.main()

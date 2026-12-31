# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""run_all_tests.py works from any directory and without pytest on PATH."""

import os
import subprocess
import sys
from pathlib import Path

RUNNER = Path(__file__).resolve().parents[2] / "run_all_tests.py"


def _run(tmp_path, *args):
    return subprocess.run(
        [sys.executable, str(RUNNER), "--collect-only", *args], cwd=tmp_path,
        env={**os.environ, "PATH": str(tmp_path)}, capture_output=True, text=True)


def test_finds_the_suites_from_another_directory(tmp_path):
    result = _run(tmp_path, "-k", "test_finds_the_suites")
    assert result.returncode == 0, result.stdout + result.stderr
    assert "test_run_all_tests.py" in result.stdout


def test_passes_on_the_exit_status(tmp_path):
    assert _run(tmp_path, "-k", "no_test_has_this_name").returncode == 5

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The weekly Valgrind job must be able to fail.

Both of its test steps ended in `|| true`, and `ctest -T memcheck` had no
DartConfiguration.tcl to read, so it checked nothing and reported success.
"""

from pathlib import Path

import yaml

WEEKLY = Path(__file__).resolve().parents[2] / ".github" / "workflows" / "weekly.yml"


def _scripts():
    doc = yaml.safe_load(WEEKLY.read_text(encoding="utf-8"))
    return [s["run"] for s in doc["jobs"]["valgrind"]["steps"] if "run" in s]


def test_no_step_hides_its_exit_status():
    for script in _scripts():
        assert "|| true" not in script


def test_valgrind_errors_change_the_exit_status():
    text = "\n".join(_scripts())
    assert "valgrind;" in text and "--error-exitcode=" in text
    assert "--no-tests=error" in text
    assert "-T memcheck" not in text, "needs include(CTest), which eos does not use"

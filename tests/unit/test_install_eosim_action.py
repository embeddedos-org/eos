# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""install-eosim: inputs are data, and the commit is a full SHA."""

import os
import shutil
import subprocess
from pathlib import Path

import pytest
import yaml

ACTION = (Path(__file__).resolve().parents[2]
          / ".github" / "actions" / "install-eosim" / "action.yml")
STEPS = yaml.safe_load(ACTION.read_text(encoding="utf-8"))["runs"]["steps"]


def test_no_expression_is_pasted_into_a_script():
    for step in STEPS:
        assert "${{" not in step["run"], step["name"]


@pytest.mark.skipif(os.name == "nt" or not shutil.which("bash"),
                    reason="needs a POSIX bash")
@pytest.mark.parametrize("commit", ["", "master", "7dec346", "a" * 41, "A" * 40])
def test_a_ref_that_is_not_a_full_sha_is_refused(tmp_path, commit):
    git = tmp_path / "git"
    git.write_text("#!/bin/sh\necho git ran >&2\n", encoding="utf-8")
    git.chmod(0o755)
    result = subprocess.run(
        ["bash", "-c", STEPS[0]["run"]], capture_output=True, text=True,
        env={**os.environ, "EOSIM_COMMIT": commit, "RUNNER_TEMP": str(tmp_path),
             "PATH": f"{tmp_path}{os.pathsep}{os.environ['PATH']}"})
    assert result.returncode == 1
    assert "full 40-character SHA" in result.stdout
    assert "git ran" not in result.stderr

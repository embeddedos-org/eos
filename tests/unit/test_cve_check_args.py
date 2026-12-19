"""Regression tests for scripts/cve_check.sh — bad arguments exit 2."""

import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
SCRIPT = REPO_ROOT / "scripts" / "cve_check.sh"


def find_bash():
    """A bash that understands Windows paths: Git's, not WSL's System32 shim."""
    bash = shutil.which("bash")
    if sys.platform == "win32":
        git = shutil.which("git")
        if git:
            candidate = Path(git).resolve().parent.parent / "bin" / "bash.exe"
            if candidate.is_file():
                return str(candidate)
        if bash and "system32" in bash.lower():
            return None
    return bash


BASH = find_bash()
pytestmark = pytest.mark.skipif(BASH is None, reason="needs bash")


def run(*args):
    return subprocess.run([BASH, SCRIPT.as_posix(), *args],
                          capture_output=True, text=True)


@pytest.mark.parametrize("args", [
    ("--severty", "high"),          # misspelt option
    ("--report",),                  # option without its value
    ("--severity",),
    ("--severity", "hgh"),          # not one of low|medium|high|critical
])
def test_bad_arguments_exit_2_without_scanning(args):
    result = run(*args)
    assert result.returncode == 2, result.stdout + result.stderr
    assert "Checking" not in result.stdout


def test_help_still_exits_0():
    result = run("--help")
    assert result.returncode == 0
    assert "Usage:" in result.stdout

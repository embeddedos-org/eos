"""Regression tests for scripts/cve_check.sh — which versions it flags."""

import os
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


def run_scan(tmp_path, replace=None):
    """Run a copy of the script, optionally with one dependency's version
    swapped, inside tmp_path so the report and the scan stay there."""
    scripts = tmp_path / "scripts"
    scripts.mkdir()
    text = SCRIPT.read_text(encoding="utf-8")
    if replace:
        old, new = replace
        assert old in text
        text = text.replace(old, new)
    copy = scripts / "cve_check.sh"
    copy.write_bytes(text.encode("utf-8"))
    report = tmp_path / "report.txt"
    env = dict(os.environ)
    # Keep any external scanner on the host out of it: only the built-in
    # database is under test.
    env["PATH"] = os.pathsep.join(
        p for p in env.get("PATH", "").split(os.pathsep)
        if not any((Path(p) / tool).exists() or (Path(p) / (tool + ".exe")).exists()
                   for tool in ("trivy", "grype", "osv-scanner"))
    )
    result = subprocess.run(
        [BASH, copy.as_posix(), "--report", report.as_posix()],
        capture_output=True, text=True, env=env,
    )
    return result, report.read_text(encoding="utf-8", errors="replace")


def test_versions_newer_than_every_affected_one_pass(tmp_path):
    # Every shipped version is above every "affected <= vX" entry, e.g.
    # mbedTLS 3.4.0 against 2.28.0, 3.1.0 and 3.2.0.
    result, report = run_scan(tmp_path)
    assert "CVE-" not in report, report
    assert result.returncode == 0, result.stdout + result.stderr


def test_an_affected_version_is_flagged(tmp_path):
    # mbedTLS 3.1.0 is affected by the "<= 3.1.0" and "<= 3.2.0" entries,
    # and not by the "<= 2.28.0" one.
    result, report = run_scan(tmp_path, ('"mbedTLS:3.4.0:', '"mbedTLS:3.1.0:'))
    assert result.returncode == 1, result.stdout + result.stderr
    assert "CVE-2022-46392" in report
    assert "CVE-2022-46393" in report
    assert "CVE-2023-43615" not in report

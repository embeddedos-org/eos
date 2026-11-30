"""Regression tests for scripts/check_traceability.py."""
import subprocess
import sys
from pathlib import Path

REPO_ROOT = str(Path(__file__).resolve().parents[2])


def test_explicit_matrix_path_nonexistent_no_nameerror():
    """Passing --matrix with a nonexistent file must print an error message
    and exit 2, not crash with a NameError on the undefined `candidates`
    variable."""
    result = subprocess.run(
        [sys.executable, "scripts/check_traceability.py",
         "--matrix", "/tmp/does-not-exist-29nov.md"],
        capture_output=True, text=True, cwd=REPO_ROOT,
    )
    assert result.returncode == 2
    assert "NameError" not in result.stderr
    assert "does-not-exist-29nov.md" in result.stdout

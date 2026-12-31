#!/usr/bin/env python3
"""Run the Python test suites. Works from any directory.

Extra arguments go to pytest: python3 run_all_tests.py -k gate
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SUITES = ["tests/unit", "tests/functional", "tests/performance", "tests/simulation"]


def main():
    print("=== Running all production-ready tests via pytest ===", flush=True)
    # sys.executable -m pytest, not a bare `pytest`: the one on PATH may belong
    # to another Python, or not exist. cwd, because SUITES are relative.
    result = subprocess.run(
        [sys.executable, "-m", "pytest", *SUITES, "-v", *sys.argv[1:]], cwd=ROOT
    )
    return result.returncode


if __name__ == "__main__":
    sys.exit(main())

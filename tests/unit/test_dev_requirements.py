# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""requirements-dev.txt must not admit a pytest with a known vulnerability.

The file pinned `pytest>=7,<9`. python-tests.yml installs the latest pytest
and then `pip install -r requirements-dev.txt`, so the cap downgraded every
CI run -- and every developer following the file -- to 8.x. pytest through
9.0.2 creates its base temporary directory under the predictable
/tmp/pytest-of-{user} name on UNIX, which lets another local user cause a
denial of service or possibly gain privileges (PYSEC-2026-1845, fixed in
9.0.3). No 8.x release has the fix, so the floor has to be 9.0.3.

Parsed as text, so no packaging library is needed.
"""

import re
from pathlib import Path

REQUIREMENTS = Path(__file__).resolve().parents[2] / "requirements-dev.txt"
FIXED_PYTEST = (9, 0, 3)


def _specifiers(name):
    for line in REQUIREMENTS.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        match = re.match(r"([A-Za-z0-9._-]+)\s*(.*)", line)
        if match and match.group(1).lower() == name:
            return [s.strip() for s in match.group(2).split(",") if s.strip()]
    raise AssertionError(f"{name} is not in {REQUIREMENTS.name}")


def _version(text):
    parts = [int(p) for p in text.split(".")]
    return tuple(parts + [0] * (3 - len(parts)))


def test_pytest_floor_excludes_pysec_2026_1845():
    floors = [_version(s[2:]) for s in _specifiers("pytest") if s.startswith(">=")]
    assert floors and max(floors) >= FIXED_PYTEST, _specifiers("pytest")


def test_pytest_cap_admits_the_fixed_release():
    for spec in _specifiers("pytest"):
        if spec.startswith("<") and not spec.startswith("<="):
            assert _version(spec[1:]) > FIXED_PYTEST, spec

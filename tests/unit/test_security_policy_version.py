# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""SECURITY.md must list the current release series as supported.

It said 0.1.x while the project was at 0.5.0, so a reporter reading it would
conclude that the version they were running was not covered.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def test_the_project_version_is_a_supported_version():
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    major, minor = re.search(
        r"project\(EoS\s+VERSION (\d+)\.(\d+)\.", cmake).groups()
    policy = (ROOT / "SECURITY.md").read_text(encoding="utf-8")
    supported = re.findall(r"^\|\s*(\S+)\s*\|\s*Yes\s*\|", policy, re.MULTILINE)
    assert f"{major}.{minor}.x" in supported, supported

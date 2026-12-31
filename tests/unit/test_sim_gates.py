# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The two simulation gates run the shared gate script, after a checkout.

They carried their own copies of the rule, and the copies missed the guard the
script has since gained: `{}` printed "all succeeded" with no job checked.
"""

from pathlib import Path

import pytest
import yaml

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


@pytest.mark.parametrize("name", ["eosim-sanity.yml", "simulation-test.yml"])
def test_gate_uses_the_shared_script(name):
    jobs = yaml.safe_load((WORKFLOWS / name).read_text(encoding="utf-8"))["jobs"]
    gate = jobs["sanity-gate"]
    checkout, check = gate["steps"]
    assert checkout["uses"].startswith("actions/checkout@")
    assert check["run"].strip().endswith("| .github/scripts/ci-gate-check.sh")
    assert check["env"]["GATE_NAME"] == gate["name"]

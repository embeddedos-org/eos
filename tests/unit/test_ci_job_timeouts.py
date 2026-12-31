# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every job in the two required build workflows has a time limit.

Without one GitHub waits 6 hours, and the gate that needs the job waits too.
"""

from pathlib import Path

import pytest
import yaml

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


@pytest.mark.parametrize("name", ["ci.yml", "build.yml"])
def test_every_job_has_a_timeout(name):
    jobs = yaml.safe_load((WORKFLOWS / name).read_text(encoding="utf-8"))["jobs"]
    assert jobs
    missing = [j for j, job in jobs.items() if not job.get("timeout-minutes")]
    assert not missing, f"{name}: no timeout-minutes on {missing}"

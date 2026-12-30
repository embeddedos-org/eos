# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Every workflow states the GITHUB_TOKEN permissions it runs with.

ci.yml, python-tests.yml, eos-simulation.yml and cross-repo-dispatch.yml had
no permissions: block, so their jobs ran with the repository's default token
-- read/write on any repository whose default was never tightened. A push to
master therefore handed contents: write (push commits, move tags, edit
releases) to every build script and third-party action in those jobs, though
only ci.yml's release job writes anything.

The rule checked here: a workflow declares top-level permissions, and the
top-level grant never includes write -- a job that needs write asks for it
in its own permissions: block, where a reviewer sees exactly which job holds
it.
"""

from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"
FILES = sorted(WORKFLOWS.glob("*.yml"))

def _load(path):
    return yaml.safe_load(path.read_text(encoding="utf-8"))


def _writes(perms):
    if perms == "write-all":
        return True
    if isinstance(perms, dict):
        return any(v == "write" for v in perms.values())
    return False


@pytest.mark.parametrize("path", FILES, ids=lambda p: p.name)
def test_workflow_declares_top_level_permissions(path):
    assert "permissions" in _load(path), (
        f"{path.name} has no top-level permissions:, so its jobs get the "
        "repository's default GITHUB_TOKEN")


@pytest.mark.parametrize("name", ["ci.yml", "python-tests.yml",
                                  "eos-simulation.yml",
                                  "cross-repo-dispatch.yml"])
def test_top_level_grant_is_read_only(name):
    assert not _writes(_load(WORKFLOWS / name).get("permissions")), name


def test_only_the_ci_release_job_writes_contents():
    jobs = _load(WORKFLOWS / "ci.yml")["jobs"]
    writers = sorted(j for j, job in jobs.items()
                     if _writes(job.get("permissions")))
    assert writers == ["release"], writers
    assert jobs["release"]["permissions"] == {"contents": "write"}

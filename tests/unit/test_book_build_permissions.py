# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""book-build.yml: write access and untrusted text stay where they belong."""

from pathlib import Path

import yaml

BOOK = Path(__file__).resolve().parents[2] / ".github" / "workflows" / "book-build.yml"
DOC = yaml.safe_load(BOOK.read_text(encoding="utf-8"))
PUBLISHES = {"attach-to-release", "dev-release"}


def test_only_the_publishing_jobs_can_write():
    assert DOC["permissions"] == {"contents": "read"}
    writers = {n for n, j in DOC["jobs"].items()
               if (j.get("permissions") or {}).get("contents") == "write"}
    assert writers == PUBLISHES


def test_title_version_and_tag_are_not_pasted_into_a_script():
    for name, job in DOC["jobs"].items():
        for step in job["steps"]:
            for expr in ("outputs.title", "outputs.version", "outputs.tag",
                         "release.tag_name"):
                assert expr not in step.get("run", ""), (name, step.get("name"), expr)

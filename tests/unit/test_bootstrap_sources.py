# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""scripts/bootstrap.sh runs code from the repositories it clones.

It pip-installs ebuild, so the script decides whose code runs on a developer's
machine. It used to clone a GitHub account that does not exist, by branch name:
whoever registered that name would have been the one choosing. Every source must
be the project's own organisation, at a full commit SHA.
"""

import re
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "bootstrap.sh"
TEXT = SCRIPT.read_text(encoding="utf-8")


def _settings(suffix):
    return dict(re.findall(rf'^(\w+)_{suffix}="([^"]*)"', TEXT, re.MULTILINE))


def test_every_repository_belongs_to_the_project():
    repos = _settings("REPO")
    assert repos, "no *_REPO setting found; this test is checking nothing"
    for name, url in repos.items():
        assert url.startswith("https://github.com/embeddedos-org/"), (name, url)


def test_every_repository_is_pinned_to_a_full_commit():
    commits = _settings("COMMIT")
    assert set(commits) == set(_settings("REPO"))
    for name, commit in commits.items():
        assert re.fullmatch(r"[0-9a-f]{40}", commit), (name, commit)

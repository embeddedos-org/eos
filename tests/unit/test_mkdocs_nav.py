# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""mkdocs.yml must describe this repository.

It was a template: 18 of its 20 nav entries named pages that do not exist, and
its links went to github.com/example/eos.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Not yaml.safe_load: the file carries a !!python/name tag for mermaid.
TEXT = (ROOT / "mkdocs.yml").read_text(encoding="utf-8")


def test_every_nav_page_exists():
    nav = TEXT.split("\nnav:\n", 1)[1].split("\n\n", 1)[0]
    pages = re.findall(r":\s+(\S+\.md)$", nav, re.MULTILINE)
    assert pages, "no nav pages found; this test is checking nothing"
    missing = [p for p in pages if not (ROOT / "docs" / p).is_file()]
    assert not missing


def test_links_name_this_repository():
    assert "github.com/example/" not in TEXT
    assert "repo_url: https://github.com/embeddedos-org/eos\n" in TEXT

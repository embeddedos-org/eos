# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""scripts/generate_sbom.py: what an untagged dependency is called in the SBOM.

third_party/README.md has `version: none` mark a dependency pinned to an
untagged revision, and check_third_party.py requires the field to be present,
so `none` is the only way a valid record says "no release". The generator
fell back to the revision only for an *empty* version, so such a dependency
went into the SBOM as version "none" with purl `pkg:generic/<name>@none`:
an identifier that says nothing about which code was imported, and the same
one for every untagged import of that name.
"""

import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))

from generate_sbom import component  # noqa: E402

REVISION = "0123456789abcdef0123456789abcdef01234567"


def _fields(version):
    return {
        "name": "lwip", "kind": "source", "version": version,
        "repository": "https://github.com/lwip-tcpip/lwip.git",
        "revision": REVISION, "license": "BSD-3-Clause", "linked": "yes",
        "imported": "2026-01-01", "importer": "someone", "purpose": "TCP/IP",
    }


def test_untagged_dependency_is_identified_by_its_revision():
    entry = component(_fields("none"))
    assert entry["version"] == REVISION[:12]
    assert entry["purl"].startswith(f"pkg:generic/lwip@{REVISION[:12]}?")
    assert entry["bom-ref"] == entry["purl"]


def test_tagged_dependency_keeps_its_release_version():
    entry = component(_fields("2.2.0"))
    assert entry["version"] == "2.2.0"
    assert entry["purl"].startswith("pkg:generic/lwip@2.2.0?")

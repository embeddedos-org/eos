"""Tests for scripts/generate_sbom.py — CycloneDX licence encoding."""

from __future__ import annotations

import unittest

import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from scripts.generate_sbom import component


def _fields(kind: str, licence: str, linked: str = "yes") -> dict:
    return {
        "name": "dep",
        "kind": kind,
        "version": "1.0.0",
        "repository": "https://example.invalid/dep.git",
        "revision": "0123456789abcdef0123456789abcdef01234567",
        "license": licence,
        "linked": linked,
        "imported": "2026-12-01",
        "importer": "someone",
        "purpose": "test",
        "redistribution": "no",
    }


class TestComponentLicence(unittest.TestCase):
    """CycloneDX 1.5 restricts license.id to the SPDX licence list."""

    def test_spdx_licence_is_emitted_as_id(self):
        entry = component(_fields("source", "MIT"))
        self.assertEqual(entry["licenses"], [{"license": {"id": "MIT"}}])

    def test_non_spdx_weights_licence_is_emitted_as_name(self):
        # check_third_party.py accepts these bespoke model licences; none is an
        # SPDX identifier, so putting one in license.id makes sbom.json fail
        # CycloneDX schema validation.
        for licence in ("Gemma-Terms", "Qwen-License", "Mistral-Research"):
            with self.subTest(licence=licence):
                entry = component(_fields("weights", licence, linked="no"))
                self.assertEqual(entry["licenses"],
                                 [{"license": {"name": licence}}])


if __name__ == "__main__":
    unittest.main()

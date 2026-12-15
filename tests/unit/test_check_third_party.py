"""Regression tests for scripts/check_third_party.py — the NOTICE check."""

import sys
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

from check_third_party import check_dependency


SHA = "0123456789abcdef0123456789abcdef01234567"


def make_dependency(root: Path, name: str) -> Path:
    """A dependency that conforms in every respect except, possibly, NOTICE."""
    directory = root / name
    directory.mkdir()
    (directory / "UPSTREAM").write_text(
        f"name: {name}\n"
        "kind: source\n"
        "version: 1.0\n"
        f"repository: https://example.org/{name}\n"
        f"revision: {SHA}\n"
        "license: MIT\n"
        "linked: yes\n"
        "imported: 2026-01-01\n"
        "importer: someone\n"
        "purpose: testing\n",
        encoding="utf-8",
    )
    (directory / "LICENSE").write_text("MIT License\n", encoding="utf-8")
    return directory


def notice_problems(problems):
    return [p for p in problems if "NOTICE" in p]


def test_dependency_listed_in_notice_conforms(tmp_path):
    directory = make_dependency(tmp_path, "lwip")
    notice = "Third-party components\n\n  lwip  2.2.0  BSD-3-Clause\n"
    assert check_dependency(directory, notice) == []


def test_name_inside_a_longer_name_is_not_a_mention(tmp_path):
    """'lwip' was satisfied by an entry for 'lwip-contrib' alone."""
    directory = make_dependency(tmp_path, "lwip")
    notice = "Third-party components\n\n  lwip-contrib  2.2.0  BSD-3-Clause\n"
    assert len(notice_problems(check_dependency(directory, notice))) == 1


def test_name_inside_an_ordinary_word_is_not_a_mention(tmp_path):
    """A dependency named 'model' was satisfied by the word 'models' in prose."""
    directory = make_dependency(tmp_path, "model")
    notice = "This includes machine-learning models.\n\n  (none yet)\n"
    assert len(notice_problems(check_dependency(directory, notice))) == 1


def test_name_followed_by_punctuation_or_a_path_is_a_mention(tmp_path):
    directory = make_dependency(tmp_path, "mbedtls")
    for notice in ("  mbedtls, 3.6.0, Apache-2.0\n",
                   "  see third_party/mbedtls/LICENSE\n",
                   "  (mbedtls)\n"):
        assert notice_problems(check_dependency(directory, notice)) == [], notice


def test_prose_mention_is_not_an_inventory_entry(tmp_path):
    """The real NOTICE says "machine-learning model weights" in its prose.

    A dependency named 'model' was satisfied by that sentence: the name
    appears as a whole word, just not as an entry. Inventory entries are
    indented and the prose is not, so the entry has to be on an indented
    line.
    """
    directory = make_dependency(tmp_path, "model")
    notice = REPO_ROOT.joinpath("NOTICE").read_text(encoding="utf-8")
    assert "machine-learning model weights" in notice, "NOTICE prose changed"
    assert len(notice_problems(check_dependency(directory, notice))) == 1


def test_an_indented_entry_is_a_mention(tmp_path):
    directory = make_dependency(tmp_path, "model")
    notice = "Third-party components\n\n  model  1.0  Bespoke\n"
    assert notice_problems(check_dependency(directory, notice)) == []


def test_name_ending_a_sentence_is_a_mention(tmp_path):
    """An entry that ends with a full stop still names the dependency."""
    directory = make_dependency(tmp_path, "mbedtls")
    for notice in ("  TLS is provided by mbedtls.\n",
                   "  TLS is provided by mbedtls. Apache-2.0\n",
                   "  Apache-2.0: mbedtls."):
        assert notice_problems(check_dependency(directory, notice)) == [], notice


def test_name_with_a_dotted_suffix_is_not_a_mention(tmp_path):
    """'mbedtls.h' or 'mbedtls.org' names something else, not the dependency."""
    directory = make_dependency(tmp_path, "mbedtls")
    for notice in ("  see mbedtls.h\n", "  https://mbedtls.org/\n"):
        assert len(notice_problems(check_dependency(directory, notice))) == 1, notice

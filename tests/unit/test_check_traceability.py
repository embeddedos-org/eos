"""Regression tests for scripts/check_traceability.py."""

import sys
import textwrap
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

from check_traceability import parse_matrix


def test_parse_matrix_preserves_empty_middle_cells(tmp_path):
    """An empty design_doc column must not shift later columns left."""
    matrix = tmp_path / "matrix.md"
    matrix.write_text(textwrap.dedent("""\
        | Req ID | Requirement | Design Doc | Source File | Test Case | Release |
        |--------|-------------|------------|-------------|-----------|---------|
        | REQ-001 | Do the thing | | scheduler.c | test_sched.py | v1.0 |
    """), encoding="utf-8")

    rows = parse_matrix(str(matrix))
    assert len(rows) == 1
    row = rows[0]
    assert row.req_id == "REQ-001"
    assert row.design_doc == ""
    assert row.source_file == "scheduler.c"
    assert row.test_case == "test_sched.py"
    assert row.release == "v1.0"

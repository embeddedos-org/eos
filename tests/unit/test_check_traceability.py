"""Regression tests for scripts/check_traceability.py."""

import sys
import textwrap
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

from check_traceability import parse_matrix, validate_references, TraceabilityRow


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


def test_na_test_case_appears_in_skipped(tmp_path):
    """A test_case of 'N/A' should appear in skipped_entries, not vanish."""
    rows = [TraceabilityRow(
        req_id="REQ-099", requirement="Some req", design_doc="",
        source_file="—", test_case="N/A", release="v1.0", line_number=3,
    )]
    result = validate_references(rows, str(tmp_path))
    assert any("REQ-099" in entry[0] for entry in result.skipped_entries)

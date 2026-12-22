# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Tooling scripts must import on the oldest Python CONTRIBUTING.md supports.

CONTRIBUTING.md puts the floor for test scripts and tooling at Python 3.8.
CI runs 3.11, where `list[str]` is a valid expression, so nothing there
notices an annotation that only works from 3.9 on: Python evaluates function
annotations when the `def` runs, and on 3.8 `list[...]` raises
"TypeError: 'type' object is not subscriptable" while the module is still
being imported. scripts/check_traceability.py did exactly that, and so could
not run at all on 3.8.

`from __future__ import annotations` (3.7+) stores annotations unevaluated,
which is how the other scripts here already use the built-in generics. This
checks the source, so it fails on any interpreter, not only on 3.8.
"""

import ast
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
TOOLING = sorted(
    p for pattern in ("scripts/*.py", "tools/*.py", "sim/**/*.py", "run_all_tests.py")
    for p in REPO.glob(pattern)
)

# Subscripting these at run time needs Python 3.9 (PEP 585).
BUILTIN_GENERICS = {"list", "dict", "tuple", "set", "frozenset", "type"}


def _has_future_annotations(tree):
    return any(
        isinstance(node, ast.ImportFrom) and node.module == "__future__"
        and any(alias.name == "annotations" for alias in node.names)
        for node in tree.body
    )


def _evaluated_annotations(tree):
    """Annotations Python evaluates at definition time: function signatures."""
    for node in ast.walk(tree):
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            args = node.args
            for arg in (args.posonlyargs + args.args + args.kwonlyargs
                        + [a for a in (args.vararg, args.kwarg) if a]):
                if arg.annotation is not None:
                    yield arg.annotation
            if node.returns is not None:
                yield node.returns


def _builtin_subscripts(annotation):
    for node in ast.walk(annotation):
        if (isinstance(node, ast.Subscript) and isinstance(node.value, ast.Name)
                and node.value.id in BUILTIN_GENERICS):
            yield node


def test_tooling_scripts_were_found():
    assert any(p.name == "check_traceability.py" for p in TOOLING), TOOLING


@pytest.mark.parametrize("script", TOOLING, ids=lambda p: p.relative_to(REPO).as_posix())
def test_annotations_do_not_need_python_3_9(script):
    tree = ast.parse(script.read_text(encoding="utf-8"))
    if _has_future_annotations(tree):
        return
    offending = [
        f"line {node.lineno}: {ast.get_source_segment(script.read_text(encoding='utf-8'), node)}"
        for annotation in _evaluated_annotations(tree)
        for node in _builtin_subscripts(annotation)
    ]
    assert not offending, (
        f"{script.relative_to(REPO).as_posix()} subscripts a built-in type in a "
        f"signature without `from __future__ import annotations`; on Python 3.8 "
        f"the module fails to import: {offending}"
    )

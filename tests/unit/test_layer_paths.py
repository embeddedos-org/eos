"""Every layer an example or a board file names exists in layers/."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAYER = re.compile(r"^[^#\n]*?\b(layers/[\w./-]+)", re.M)


def test_named_layers_exist():
    files = sorted(ROOT.glob("examples/*/eos.yaml")) + sorted(ROOT.glob("boards/*.yaml"))
    found = [
        (path, layer)
        for path in files
        for layer in LAYER.findall(path.read_text(encoding="utf-8"))
    ]
    assert found, "no layer paths found; has the format changed?"
    missing = [
        f"{path.relative_to(ROOT)}: {layer}"
        for path, layer in found
        if not (ROOT / layer / "layer.yaml").is_file()
    ]
    assert not missing, "\n".join(missing)

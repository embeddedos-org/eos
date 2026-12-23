"""Every function named in schemas/hal_map.yaml is declared in the HAL headers.

ebuild reads the file to learn which calls exist, so a wrong name there ends up
in generated code that does not compile.
"""

import re
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
HAL_MAP = yaml.safe_load((ROOT / "schemas" / "hal_map.yaml").read_text(encoding="utf-8"))
INTERFACES = HAL_MAP["hal_interfaces"]


def declared(header):
    text = (ROOT / "hal" / "include" / header).read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return set(re.findall(r"\b(eos_\w+)\s*\(", text))


def test_every_function_is_declared_in_the_named_header():
    assert INTERFACES
    missing = [
        f"{name}: {entry['api_prefix']}{function}() is not in {entry['header']}"
        for name, entry in INTERFACES.items()
        for function in entry["functions"]
        if entry["api_prefix"] + function not in declared(entry["header"])
    ]
    assert not missing, "\n".join(missing)


def test_the_readme_gives_the_right_count():
    readme = (ROOT / "schemas" / "README.md").read_text(encoding="utf-8")
    counts = {int(n) for n in re.findall(r"(\d+) HAL interfaces", readme)}
    assert counts == {len(INTERFACES)}

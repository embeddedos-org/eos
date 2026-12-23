"""CMake files must not build in-tree paths from CMAKE_SOURCE_DIR.

CMAKE_SOURCE_DIR is the folder of the top-level project. When eos is pulled in
with add_subdirectory(), that is the application, and the path points at a
folder that does not exist. EoS_SOURCE_DIR is always this repository.

The mistake was fixed in tests/ twice (#184, #404) and came back, because the
build of eos on its own cannot show it.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
USE = re.compile(r"\$\{CMAKE_SOURCE_DIR\}")


def cmake_files():
    skip = {"build", "node_modules"}
    for pattern in ("CMakeLists.txt", "*.cmake"):
        for path in ROOT.rglob(pattern):
            rel = path.relative_to(ROOT)
            if not any(p in skip or p.startswith((".", "build")) for p in rel.parts):
                yield path


def test_no_cmake_file_uses_the_top_level_source_dir():
    files = list(cmake_files())
    assert len(files) > 20, "found too few CMake files; is ROOT right?"
    uses = [
        f"{path.relative_to(ROOT)}:{number}"
        for path in files
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
        if USE.search(line.split("#", 1)[0])
    ]
    assert not uses, "use ${EoS_SOURCE_DIR} instead: " + ", ".join(uses)

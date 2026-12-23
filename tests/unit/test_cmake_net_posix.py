"""eos_net must use the POSIX socket backend on every UNIX target.

net/src/net_posix.c was added only when CMAKE_CROSSCOMPILING was false. CMake
sets that variable for any build that names a target system, so a product built
with toolchains/aarch64-linux-gnu.cmake got the freestanding stubs, whose
eos_net_connect() is ``return -1``, on a target that has sockets.

These configure the project and read the compile commands. Nothing is
compiled, so no cross compiler is needed.
"""

import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]

pytestmark = pytest.mark.skipif(
    os.name == "nt" or shutil.which("cmake") is None,
    reason="needs cmake and a UNIX host",
)


def net_sources(build, system_name):
    subprocess.run(
        ["cmake", "-S", str(ROOT), "-B", str(build), "-G", "Unix Makefiles",
         f"-DCMAKE_SYSTEM_NAME={system_name}", "-DCMAKE_C_COMPILER_WORKS=1",
         "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],
        check=True, capture_output=True, text=True, timeout=300)
    commands = json.loads((build / "compile_commands.json").read_text())
    return {Path(c["file"]).name: c["command"] for c in commands
            if Path(c["file"]).parent == ROOT / "net" / "src"}


def test_linux_cross_build_uses_posix_sockets(tmp_path):
    sources = net_sources(tmp_path, "Linux")
    assert "net_posix.c" in sources
    assert "EOS_NET_POSIX=1" in sources["net.c"]


def test_bare_metal_build_keeps_the_freestanding_fallback(tmp_path):
    sources = net_sources(tmp_path, "Generic")
    assert "net_posix.c" not in sources
    assert "EOS_NET_POSIX" not in sources["net.c"]

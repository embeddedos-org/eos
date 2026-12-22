# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""scripts/build_qemu.sh must build from the repository it lives in.

DEPLOYMENT.md tells users to run `bash scripts/build_qemu.sh`. The script
began with `cd /home/spatchava/embeddedos-org/eos` -- one contributor's
checkout -- and runs under `set -e`, so on every other machine it stopped at
that line before compiling anything.

The script is run here from a copy placed in a scratch tree, from an
unrelated working directory, with stand-ins for the ARM toolchain and QEMU on
PATH. It must put its objects under the scratch tree's `_build_qemu/`, which
it can only do if it locates the repository from its own path.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "build_qemu.sh"

# Writes the file named after -o (or the last argument for objcopy), so every
# later step finds the input it expects.
FAKE_TOOL = """#!/usr/bin/env bash
out=""
prev=""
for a in "$@"; do
    if [ "$prev" = "-o" ]; then out=$a; fi
    prev=$a
done
[ -n "$out" ] || out=$prev
[ -n "$out" ] && : >"$out"
exit 0
"""


@pytest.mark.skipif(shutil.which("bash") is None, reason="needs bash")
def test_build_qemu_builds_in_the_repository_holding_the_script(tmp_path):
    tree = tmp_path / "eos"
    (tree / "scripts").mkdir(parents=True)
    shutil.copy(SCRIPT, tree / "scripts" / "build_qemu.sh")

    bindir = tmp_path / "bin"
    bindir.mkdir()
    for tool in ("arm-none-eabi-gcc", "arm-none-eabi-objcopy",
                 "arm-none-eabi-size", "qemu-system-arm"):
        path = bindir / tool
        path.write_text(FAKE_TOOL, newline="\n")
        path.chmod(0o755)

    elsewhere = tmp_path / "cwd"
    elsewhere.mkdir()
    env = dict(os.environ)
    env["PATH"] = str(bindir) + os.pathsep + env["PATH"]

    result = subprocess.run(
        ["bash", (tree / "scripts" / "build_qemu.sh").as_posix()],
        cwd=elsewhere, env=env, capture_output=True, text=True, timeout=60,
    )

    assert result.returncode == 0, result.stdout + result.stderr
    assert (tree / "_build_qemu" / "eos_qemu.elf").is_file(), result.stdout
    assert not (elsewhere / "_build_qemu").exists()

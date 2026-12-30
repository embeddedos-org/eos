# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The ESP32 secure-boot scripts must check file sizes without GNU stat.

`stat -c` fails on macOS. In secure_burn.sh that made the flash-key length
check pass for any file, right before permanent eFuse burns. A `stat` that
always fails stands in for the missing one here, so this runs anywhere.
"""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

SIM = Path(__file__).resolve().parents[2] / "sim" / "qemu_esp32"

pytestmark = pytest.mark.skipif(
    os.name == "nt" or not shutil.which("bash"), reason="needs a POSIX bash")


def _tool(path, body):
    path.write_text("#!/bin/sh\n" + body, encoding="utf-8")
    path.chmod(0o755)
    return str(path)


@pytest.fixture
def env(tmp_path):
    bindir = tmp_path / "bin"
    bindir.mkdir()
    _tool(bindir / "stat", "echo 'stat: illegal option -- c' >&2\nexit 1\n")
    return {**os.environ, "PATH": f"{bindir}{os.pathsep}{os.environ['PATH']}"}


def _burn(tmp_path, env, key_len):
    sign, flash, called = (tmp_path / n for n in ("s.pem", "f.bin", "called"))
    sign.write_text("key", encoding="utf-8")
    flash.write_bytes(b"\0" * key_len)
    fuse = _tool(tmp_path / "espefuse", f'echo "$@" >> "{called}"\nexit 1\n')
    result = subprocess.run(
        ["bash", str(SIM / "secure_burn.sh"), "socket://x", str(sign), str(flash)],
        env={**env, "ESPEFUSE": fuse, "EOS_BURN_CONFIRM": "burn-permanently"},
        capture_output=True, text=True)
    return result, called.exists()


@pytest.mark.parametrize("key_len", [0, 10, 31, 33])
def test_burn_refuses_a_key_of_the_wrong_length(tmp_path, env, key_len):
    result, reached_chip = _burn(tmp_path, env, key_len)
    assert result.returncode == 1
    assert "is not a 256-bit key" in result.stderr
    assert not reached_chip, "espefuse ran with a bad key"


def test_burn_accepts_a_256_bit_key(tmp_path, env):
    result, reached_chip = _burn(tmp_path, env, 32)
    assert "is not a 256-bit key" not in result.stderr
    assert reached_chip


@pytest.mark.parametrize("size, ok", [(4096, True), (4000, False)])
def test_image_checks_the_signed_size(tmp_path, env, size, ok):
    image, key, out = (tmp_path / n for n in ("in.bin", "s.pem", "out.bin"))
    image.write_bytes(b"x")
    key.write_text("key", encoding="utf-8")
    # sign_data writes SIZE bytes to the path after --output; verify succeeds.
    sec = _tool(tmp_path / "espsecure", f"""[ "$1" = sign_data ] || exit 0
while [ "$1" != --output ]; do shift; done
head -c {size} /dev/zero > "$2"
""")
    result = subprocess.run(
        ["bash", str(SIM / "secure_image.sh"), str(image), str(out), str(key)],
        env={**env, "ESPSECURE": sec}, capture_output=True, text=True)
    assert (result.returncode == 0) is ok, result.stderr
    assert out.exists() is ok

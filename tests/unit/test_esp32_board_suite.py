# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""sim/qemu_esp32/board_suite.sh must honour a relative OUTDIR.

The script creates OUTDIR, then changes into the repository root so the
test sources resolve, and only then writes its build logs, images and serial
captures under "$out". A relative OUTDIR therefore named a different
directory after the `cd`: every redirection failed with "No such file or
directory" and every test reported FAIL (build), unless the caller happened
to start in the repository root.

A copy of the script runs here from a scratch tree whose build.sh, run.sh,
esptool and capture_serial.py are stand-ins that succeed, so the only thing
that can make a test fail is where the script writes.
"""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "sim" / "qemu_esp32" / "board_suite.sh"

FAKE_BUILD = """#!/usr/bin/env bash
out=$1
stem=${out%.elf}
: >"$out" && : >"$stem.bin" && : >"$stem.flash.bin"
"""

FAKE_OK = "#!/usr/bin/env bash\nexit 0\n"

# Stands in for `python3 capture_serial.py PORT SECONDS`: prints every
# verdict board_suite.sh greps for.
FAKE_PYTHON = """#!/usr/bin/env bash
printf '%s\\n' "SCHEDULER TEST PASSED" "CONTEXT TEST PASSED" "EOS FATAL code=7" \\
    "PERIPH TEST PASSED" "BUS TEST PASSED" "RTC TEST PASSED" "SMP TEST PASSED"
"""


def _script(path: Path, text: str) -> Path:
    path.write_text(text, newline="\n")
    path.chmod(0o755)
    return path


@pytest.mark.skipif(shutil.which("bash") is None, reason="needs bash")
def test_board_suite_writes_under_a_relative_outdir(tmp_path):
    sim = tmp_path / "eos" / "sim" / "qemu_esp32"
    sim.mkdir(parents=True)
    shutil.copy(SCRIPT, sim / "board_suite.sh")
    _script(sim / "build.sh", FAKE_BUILD)
    _script(sim / "run.sh", FAKE_OK)
    fake_esptool = _script(tmp_path / "esptool", FAKE_OK)
    fake_python = _script(tmp_path / "python", FAKE_PYTHON)

    caller = tmp_path / "caller"
    caller.mkdir()
    env = dict(os.environ, ESPTOOL=fake_esptool.as_posix(),
               PYTHON=fake_python.as_posix())

    result = subprocess.run(
        ["bash", (sim / "board_suite.sh").as_posix(), "results", "/dev/null"],
        cwd=caller, env=env, capture_output=True, text=True, timeout=120,
    )

    assert "FAIL" not in result.stdout, result.stdout + result.stderr
    assert result.returncode == 0, result.stdout + result.stderr
    assert (caller / "results" / "q_sched.log").is_file()
    assert (caller / "results" / "b_sched.log").is_file()

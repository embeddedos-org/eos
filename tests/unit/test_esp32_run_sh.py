# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""sim/qemu_esp32/run.sh must not lose a verdict QEMU printed just before exiting.

run.sh polls the log: it looks for a failure marker, then for the expected
text, then checks QEMU is still alive, and sleeps. If QEMU printed the
expected text and exited after the text check but before the liveness check,
the loop broke out with no verdict and the run was reported as a failure
("timeout") although the guest had passed.

The interleaving is forced here rather than left to timing: a stand-in for
grep answers "not found" to the first search for the expected text, but only
after the stand-in QEMU has printed it and exited. That is exactly the window
described above, every time.
"""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "sim" / "qemu_esp32" / "run.sh"
EXPECT = "SCHEDULER TEST PASSED"

FAKE_QEMU = """#!/usr/bin/env bash
printf '%s\\n' "{expect}"
: >"{done}"
exit 0
"""

# The first search for the expected text waits until the stand-in QEMU has
# printed and gone, then reports "not found". Every other call is the real
# grep, so the failure-marker checks and later searches behave normally.
FAKE_GREP = """#!/usr/bin/env bash
for a in "$@"; do
    if [ "$a" = "{expect}" ] && [ ! -e "{first}" ]; then
        : >"{first}"
        while [ ! -e "{done}" ]; do sleep 0.05; done
        sleep 0.5
        exit 1
    fi
done
exec "{real_grep}" "$@"
"""


def _script(path: Path, text: str) -> Path:
    path.write_text(text, newline="\n")
    path.chmod(0o755)
    return path


@pytest.mark.skipif(shutil.which("bash") is None or shutil.which("grep") is None,
                    reason="needs bash and grep")
def test_run_sh_keeps_a_pass_printed_just_before_qemu_exits(tmp_path):
    done = (tmp_path / "qemu.done").as_posix()
    first = (tmp_path / "grep.first").as_posix()
    real_grep = Path(shutil.which("grep")).as_posix()

    fake_bin = tmp_path / "bin"
    fake_bin.mkdir()
    qemu = _script(tmp_path / "qemu", FAKE_QEMU.format(expect=EXPECT, done=done))
    _script(fake_bin / "grep", FAKE_GREP.format(expect=EXPECT, first=first,
                                                done=done, real_grep=real_grep))

    env = dict(os.environ, QEMU=qemu.as_posix(),
               PATH=str(fake_bin) + os.pathsep + os.environ.get("PATH", ""))
    result = subprocess.run(
        ["bash", SCRIPT.as_posix(), "unused.flash.bin", "10"],
        env=env, capture_output=True, text=True, timeout=60,
    )

    assert os.path.exists(first), "the forced interleaving did not happen"
    assert result.returncode == 0, result.stdout + result.stderr
    assert EXPECT in result.stdout


@pytest.mark.skipif(shutil.which("bash") is None, reason="needs bash")
def test_run_sh_still_fails_when_qemu_exits_without_the_text(tmp_path):
    qemu = _script(tmp_path / "qemu", "#!/usr/bin/env bash\necho booting\nexit 0\n")
    result = subprocess.run(
        ["bash", SCRIPT.as_posix(), "unused.flash.bin", "10"],
        env=dict(os.environ, QEMU=qemu.as_posix()),
        capture_output=True, text=True, timeout=60,
    )
    assert result.returncode == 1, result.stdout + result.stderr
    assert "not confirmed" in result.stderr


@pytest.mark.skipif(shutil.which("bash") is None, reason="needs bash")
def test_run_sh_fails_on_a_marker_printed_just_before_qemu_exits(tmp_path):
    qemu = _script(tmp_path / "qemu",
                   "#!/usr/bin/env bash\nprintf '%s\\n' 'TEST FAILED' '" + EXPECT + "'\nexit 0\n")
    result = subprocess.run(
        ["bash", SCRIPT.as_posix(), "unused.flash.bin", "10"],
        env=dict(os.environ, QEMU=qemu.as_posix()),
        capture_output=True, text=True, timeout=60,
    )
    assert result.returncode == 1, result.stdout + result.stderr

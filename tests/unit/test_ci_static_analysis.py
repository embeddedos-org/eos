"""The static-analysis job in ci.yml must point cppcheck at real paths.

It ran `cppcheck ... -I include/ src/`, but there is no top-level src/, so
cppcheck stopped with "could not find or open any of the paths given" on every
run and analysed nothing -- while the job, which is continue-on-error and
pipes into tee, stayed green and uploaded a log holding only that error.
"""

import shlex
from pathlib import Path

import yaml


ROOT = Path(__file__).resolve().parents[2]
CI = ROOT / ".github" / "workflows" / "ci.yml"


def _cppcheck_command():
    doc = yaml.safe_load(CI.read_text(encoding="utf-8"))
    for step in doc["jobs"]["static-analysis"]["steps"]:
        run = step.get("run", "")
        if run.lstrip().startswith("cppcheck"):
            # Join continuation lines and drop the redirection/pipe tail.
            command = run.replace("\\\n", " ").split("2>&1")[0]
            return shlex.split(command)
    raise AssertionError("ci.yml static-analysis has no cppcheck step")


def test_cppcheck_is_given_paths_that_exist():
    args = iter(_cppcheck_command()[1:])
    includes, sources = [], []
    for arg in args:
        if arg == "-I":
            includes.append(next(args))
        elif arg.startswith("-I"):
            includes.append(arg[2:])
        elif not arg.startswith("-"):
            sources.append(arg)
    assert sources, "cppcheck is given no source paths"
    missing = [p for p in includes + sources if not (ROOT / p).exists()]
    assert not missing, (
        f"ci.yml runs cppcheck on paths that do not exist: {missing}. "
        f"cppcheck then analyses nothing."
    )

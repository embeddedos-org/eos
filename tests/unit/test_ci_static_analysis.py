"""The static-analysis job in ci.yml must point cppcheck at real paths.

It ran `cppcheck ... -I include/ src/`, but there is no top-level src/, so
cppcheck stopped with "could not find or open any of the paths given" on every
run and analysed nothing -- while the job, which is continue-on-error and
pipes into tee, stayed green and uploaded a log holding only that error.
"""

import re
import shlex
from pathlib import Path

import yaml


ROOT = Path(__file__).resolve().parents[2]
CI = ROOT / ".github" / "workflows" / "ci.yml"
CPPCHECK_CMAKE = ROOT / "cmake" / "cppcheck.cmake"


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

def _cmake_paths():
    """The include and source paths cmake/cppcheck.cmake gives cppcheck.

    Both lists are hand-maintained, in two files, for the same tool. That is
    exactly the shape that drifts: a module added to one is silently missing
    from the other, and the report goes quiet about it rather than failing.
    """
    text = CPPCHECK_CMAKE.read_text(encoding="utf-8")
    body = text.split("set(CPPCHECK_ARGS", 1)[1].split("\n        )", 1)[0]
    includes, sources = [], []
    tokens = body.split()
    i = 0
    while i < len(tokens):
        token = tokens[i]
        if token == "-I" and i + 1 < len(tokens):
            includes.append(tokens[i + 1])
            i += 2
            continue
        if token.startswith("${CMAKE_SOURCE_DIR}/"):
            sources.append(token)
        i += 1
    strip = lambda ps: sorted(
        p.replace("${CMAKE_SOURCE_DIR}/", "").strip("/") for p in ps
    )
    return strip(includes), strip(sources)


def _workflow_paths():
    args = iter(_cppcheck_command()[1:])
    includes, sources = [], []
    for arg in args:
        if arg == "-I":
            includes.append(next(args))
        elif arg.startswith("-I"):
            includes.append(arg[2:])
        elif not arg.startswith("-"):
            sources.append(arg)
    return sorted(p.strip("/") for p in includes), sorted(
        p.strip("/") for p in sources
    )


def _built_top_level_dirs():
    """Top-level directories the root CMakeLists.txt adds with add_subdirectory().

    cmd/ was the live case: the eos CLI is built from cmd/eos/*.c, which is
    not a `<module>/src/` directory, so the scan below never looked for it.
    """
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    dirs = set()
    for path in re.findall(r"^\s*add_subdirectory\(\s*([\w./-]+)", text, re.M):
        top = path.split("/", 1)[0]
        if top != "tests":
            dirs.add(top)
    return dirs


def test_every_built_module_is_analysed():
    """A module with sources in the tree must be in the scan list.

    debug/ was the live case: the workflow passed -I debug/include/ but no
    debug/ source path, so gdb_stub.c and coredump.c were never analysed even
    though the build compiles both.
    """
    _, sources = _workflow_paths()
    built = _built_top_level_dirs()
    missing = []
    for module in sorted(d.name for d in ROOT.iterdir() if d.is_dir()):
        src = ROOT / module / "src"
        has_src = src.is_dir() and any(src.rglob("*.c"))
        is_built = module in built and any((ROOT / module).rglob("*.c"))
        if not (has_src or is_built):
            continue
        if not any(module == s or s.startswith(module + "/") for s in sources):
            missing.append(module)
    assert not missing, (
        f"these modules have C sources but cppcheck is never pointed at them: "
        f"{missing}. Their findings are absent from the report on every run."
    )


def test_workflow_and_cmake_scan_the_same_tree():
    """ci.yml and cmake/cppcheck.cmake must not drift apart."""
    cmake_includes, cmake_sources = _cmake_paths()
    wf_includes, wf_sources = _workflow_paths()
    assert cmake_sources, "parsed no source paths out of cmake/cppcheck.cmake"
    assert wf_sources == cmake_sources, (
        f"cppcheck source paths differ.\n"
        f"  ci.yml:               {wf_sources}\n"
        f"  cmake/cppcheck.cmake: {cmake_sources}"
    )
    assert wf_includes == cmake_includes, (
        f"cppcheck include paths differ.\n"
        f"  ci.yml:               {wf_includes}\n"
        f"  cmake/cppcheck.cmake: {cmake_includes}"
    )

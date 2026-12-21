"""Every workflow that reports on a pull request must have one requirable name.

#92 asks for a required status check on `master`. Branch protection can only
require a check *by name*, so "make CI required" is only meaningful if, for
each workflow, there is a single name that is red whenever anything in that
workflow failed.

The first version of this file checked that for `ci.yml` alone. `ci.yml` is one
of nine workflows that trigger on `pull_request` and produces five of the
statuses this repository reports, so requiring `CI Gate` and stopping there
would have left CodeQL, the QEMU boot test, the ARM64 kernel cross-build, the
Python suites and the SBOM validation outside the requirement -- while the test
that existed to prevent exactly that rot only ever read one file. See the
review on #121.

So the scan is over every workflow now, and the mapping from workflow to the
name a maintainer must require is pinned in REQUIRED_CHECKS below. Adding a
workflow, or a job to an existing one, fails these tests until the registry is
updated -- which is the point of the file.

Some checks need no gate job because the workflow they came from defined
exactly one job that can run on a pull request; that job's own name is stable
and requirable.

The workflows have since been consolidated into the fixed set of files that
governance/workflows.json in embeddedos-org/.github allows, so the registry is
keyed by job: each required check lists the jobs it covers, and every job in a
file that reports on pull requests must be covered, required, or excluded with
a reason, so a new job cannot appear beside an uncovered one. On a pull
request the CI/CD jobs wait for an approving review; that is checked here too.

A gate also has to be able to *run*. The first version of
`Full-stack integration summary` invoked the shared rule script with no
`actions/checkout` step, so it exited 127 on a missing file: red for a reason
unrelated to its dependencies and never green, which would have made a required
check on that name block every merge. So the reasons recorded here are checked
against the workflows rather than trusted, and the rule script is executed the
way the workflows invoke it rather than grepped for.
"""

import json
import os
import subprocess
from pathlib import Path

import pytest
import yaml


ROOT = Path(__file__).resolve().parents[2]
WORKFLOW_DIR = ROOT / ".github" / "workflows"
GATE_SCRIPT = ROOT / ".github" / "scripts" / "ci-gate-check.sh"

# (workflow file, job id that must be green) -> (display name to require,
#                                               jobs that gate must wait for)
#
# This is the list a maintainer types into branch protection. It is pinned
# rather than derived, so that adding a workflow or a job is a deliberate
# decision about whether it gates a merge.
#
# Keyed by job rather than by file since the workflows were consolidated into
# the files governance/workflows.json in embeddedos-org/.github allows: ci.yml
# now holds what were ci.yml, build.yml, eos-simulation.yml, python-tests.yml
# and third-party.yml, so it carries five requirable names, each covering the
# jobs of the workflow it came from. An empty set means the check is a single
# job that is its own gate.
REQUIRED_CHECKS = {
    ("ci.yml", "ci-gate"): ("CI Gate", {
        "test", "windows-test", "default-config", "optional-features",
        "build-arm", "static-analysis"}),
    # Was build.yml; its build-arm job is build-build-arm here, because
    # ci.yml already has a build-arm.
    ("ci.yml", "build-gate"): ("Build Gate", {
        "test-host", "build-build-arm", "test-qemu", "test-qemu-esp32"}),
    # Was eos-simulation.yml.
    ("ci.yml", "integration-summary"): ("Full-stack integration summary", {
        "build-kernel", "simulate-qemu", "test-middleware",
        "test-cad-pipeline"}),
    # Was python-tests.yml (job `test`, renamed beside ci.yml's own `test`).
    ("ci.yml", "python-tests-test"): ("Run Python tests", set()),
    # Was third-party.yml.
    ("ci.yml", "policy"): ("Validate third_party/ and the SBOM", set()),
    ("codeql.yml", "analyze"): ("Analyze (C/C++)", set()),
    # Entered when linked-issue.yml moved from `pull_request_target` (which
    # GitHub blocks by default in public repositories since 2026-12-02, so
    # every run ended in startup_failure) to `pull_request`, which is the
    # first trigger this scan can see. The policy decides whether a pull
    # request names the issue it closes, which is a merge precondition, so it
    # is required rather than housekeeping. Now in pr-policy.yml.
    ("pr-policy.yml", "linked-issue-gate"): ("Linked Issue Gate", {"policy"}),
}

# Jobs that deliberately gate nothing: (reason, a condition that makes the
# reason true). A check that is skipped on a pull request cannot be required:
# branch protection waits for a status that never arrives, so the pull request
# hangs rather than going red. The condition must appear in the job's `if:` or
# in the `if:` of a job it needs, so the reason is checked, not trusted.
_EOSIM = (
    "EoSim install check (was eosim-sanity.yml); nightly, and on a pull "
    "request only when it changes ci.yml, the file holding these jobs (#129: "
    "it used to be the two simulation workflow files themselves), so a pull "
    "request that does not reports no status at all",
    "needs.changes.outputs.simulation == 'true'")
_SIMTEST = (
    "nightly EoSim simulation (was simulation-test.yml); same paths filter as "
    "the EoSim install check (#129), so it reports no status on almost every "
    "pull request",
    "needs.changes.outputs.simulation == 'true'")
_BOOK = (
    "documentation build (was book-build.yml); filtered to docs/book/** by "
    "docs.yml's pull_request paths and the changes job, so on a pull request "
    "that touches nothing under that path it reports no status at all",
    "needs.changes.outputs.book == 'true'")
NOT_REQUIRED = {
    ("pr-policy.yml", "assign"): (
        "housekeeping (was auto-assign.yml); skipped on every fork pull "
        "request and on every event but `opened`",
        "github.event.pull_request.head.repo.full_name == github.repository"),
    ("ci.yml", "install-validate"): _EOSIM,
    ("ci.yml", "nested-simulation"): _EOSIM,
    ("ci.yml", "nested-guest-install"): _EOSIM,
    ("ci.yml", "windows-sanity"): _EOSIM,
    ("ci.yml", "macos-sanity"): _EOSIM,
    ("ci.yml", "sanity-gate"): _EOSIM,
    ("ci.yml", "simulate"): _SIMTEST,
    ("ci.yml", "cross-platform"): _SIMTEST,
    ("ci.yml", "simulation-test-sanity-gate"): _SIMTEST,
    ("docs.yml", "validate"): _BOOK,
    ("docs.yml", "build-pdf"): _BOOK,
    ("docs.yml", "summary"): _BOOK,
}

# (workflow, job) pairs that cannot run on a pull request, with the condition
# that ensures it.
#
# Pinned rather than inferred. The previous version asked whether the job's
# `if:` contained the substring "refs/tags", which also matches the *inverted*
# condition -- a job that runs on every pull request would have been classified
# as tag-only and silently dropped from the requirement.
CANNOT_RUN_ON_PR = {
    ("ci.yml", "release"): "startsWith(github.ref, 'refs/tags/v')",
    # Was cross-repo-dispatch.yml.
    ("ci.yml", "notify-dependents"):
        "(github.event_name == 'push' && github.ref == 'refs/heads/master')",
    ("docs.yml", "attach-to-release"):
        "(github.event_name == 'release' || startsWith(github.ref, 'refs/tags/'))",
    ("docs.yml", "dev-release"):
        "(github.event_name == 'push' && (github.ref == 'refs/heads/master'"
        " || github.ref == 'refs/heads/main'))",
    # Was video-build.yml and deploy-pages.yml; neither had a pull_request
    # trigger.
    ("docs.yml", "render-video"):
        "((github.event_name == 'push' && startsWith(github.ref, 'refs/heads/')",
    ("docs.yml", "deploy"):
        "((github.event_name == 'push' && github.ref == 'refs/heads/master'",
}

# Review-stage and plumbing jobs: not CI/CD and not a merge gate here.
#   approval        decides whether CI/CD may run (reusable-approval-gate.yml)
#   changes         computes the per-job path filters
#   workflow-guard  enforces governance/workflows.json on every pull request;
#                   whether to require it is an org-level decision
SUPPORT_JOBS = {"approval", "changes", "workflow-guard"}

# Files whose CI/CD jobs run on a pull request only after an approving review
# ("Only approved PRs go to CI/CD; before that, code review is done by agents
# and people"). pr-policy.yml is review-stage and deliberately not gated.
APPROVAL_GATED = ("ci.yml", "codeql.yml", "docs.yml")
APPROVED = "needs.approval.outputs.approved == 'true'"


def _load(name):
    return yaml.safe_load((WORKFLOW_DIR / name).read_text(encoding="utf-8"))


def _triggers_on_pull_request(doc):
    # PyYAML parses a bare `on:` key as the boolean True.
    on = doc.get("on", doc.get(True))
    if not on:
        return False
    # `on: pull_request` and `on: [push, pull_request]` are both valid Actions
    # syntax and neither is a mapping. Handling only the mapping form made such
    # a workflow invisible to the scan -- silently unclassified, which is the
    # rot this file exists to catch.
    if isinstance(on, str):
        on = [on]
    if isinstance(on, list):
        return "pull_request" in on
    return isinstance(on, dict) and "pull_request" in on


def _pr_workflows():
    found = {}
    for path in sorted(WORKFLOW_DIR.glob("*.yml")):
        doc = _load(path.name)
        if doc and _triggers_on_pull_request(doc):
            found[path.name] = doc
    return found


def _needs(job):
    needs = job.get("needs") or []
    return [needs] if isinstance(needs, str) else list(needs)


def _condition_chain(jobs, job_id, seen=None):
    """The job's `if:` plus the `if:` of every job it needs, transitively."""
    seen = set() if seen is None else seen
    if job_id in seen:
        return ""
    seen.add(job_id)
    job = jobs[job_id]
    text = " ".join(str(job.get("if", "")).split())
    for dep in _needs(job):
        text += " " + _condition_chain(jobs, dep, seen)
    return text


def _covered():
    return {(wf, job) for (wf, _), (_, jobs) in REQUIRED_CHECKS.items()
            for job in jobs}


@pytest.fixture(scope="module")
def pr_workflows():
    workflows = _pr_workflows()
    assert workflows, "no workflows trigger on pull_request; the scan is broken"
    return workflows


# ---- the registry covers reality --------------------------------------------

def test_every_pull_request_job_is_classified(pr_workflows):
    """A new workflow or job must be a deliberate decision, not an accident."""
    buckets = {
        "a required check": set(REQUIRED_CHECKS),
        "covered by a required check": _covered(),
        "NOT_REQUIRED": set(NOT_REQUIRED),
        "CANNOT_RUN_ON_PR": set(CANNOT_RUN_ON_PR),
    }
    unclassified, doubled = [], []
    for workflow, doc in pr_workflows.items():
        for job_id in doc["jobs"]:
            if job_id in SUPPORT_JOBS:
                continue
            hits = [b for b, keys in buckets.items() if (workflow, job_id) in keys]
            if not hits:
                unclassified.append((workflow, job_id))
            elif len(hits) > 1:
                doubled.append(((workflow, job_id), hits))
    assert not unclassified, (
        f"these jobs report on pull requests but are not classified: "
        f"{sorted(unclassified)}. Decide whether each gates a merge and record "
        f"it here."
    )
    assert not doubled, f"these jobs are classified more than once: {doubled}"


def test_the_registry_has_no_stale_entries(pr_workflows):
    keys = (set(REQUIRED_CHECKS) | _covered() | set(NOT_REQUIRED)
            | set(CANNOT_RUN_ON_PR))
    stale = sorted((wf, job) for wf, job in keys
                   if wf not in pr_workflows or job not in pr_workflows[wf]["jobs"])
    assert not stale, (
        f"these are registered but are not jobs of a workflow that triggers on "
        f"pull_request: {stale}"
    )


def test_jobs_recorded_as_not_requirable_really_are_not(pr_workflows):
    """A NOT_REQUIRED reason must be true of the job, not just plausible.

    `test_exclusions_are_justified` does this for CANNOT_RUN_ON_PR; without a
    counterpart here the reasons are free text that drifts with the suite green
    -- and one of them already had: book-build.yml was recorded as skipping
    because its build-pdf job is conditional, when its `validate` job carries no
    `if:` at all and the real reason is the paths filter on its trigger.

    The pinned condition must be part of what decides whether the job runs:
    its own `if:` or that of a job it needs. Either way the status never
    arrives on a pull request that does not match, so branch protection would
    wait for it forever instead of going red.
    """
    for (workflow, job_id), (reason, condition) in NOT_REQUIRED.items():
        chain = _condition_chain(pr_workflows[workflow]["jobs"], job_id)
        assert " ".join(condition.split()) in chain, (
            f"{workflow}: {job_id!r} is recorded as not requirable ({reason!r}) "
            f"because of {condition!r}, but no condition deciding whether it "
            f"runs contains that: {chain!r}. Either the reason is wrong or the "
            f"job should be required."
        )


def test_required_names_are_unique():
    """Branch protection matches on the name, so two checks cannot share one."""
    names = [name for name, _ in REQUIRED_CHECKS.values()]
    duplicates = sorted({n for n in names if names.count(n) > 1})
    assert not duplicates, (
        f"these required-check names are claimed by more than one job: "
        f"{duplicates}. A name behind several check runs cannot be required."
    )


# ---- each required check is real and covers its workflow ---------------------

def test_each_required_job_exists_with_the_pinned_name(pr_workflows):
    for (workflow, job_id), (display, _) in REQUIRED_CHECKS.items():
        jobs = pr_workflows[workflow]["jobs"]
        assert job_id in jobs, f"{workflow}: no job {job_id!r}"
        actual = jobs[job_id].get("name", job_id)
        assert actual == display, (
            f"{workflow}: job {job_id!r} is displayed as {actual!r}, but "
            f"branch protection is told to require {display!r}. Renaming it "
            f"silently un-requires the check."
        )


def test_each_gate_covers_every_job_recorded_for_it(pr_workflows):
    for (workflow, job_id), (_, expected) in REQUIRED_CHECKS.items():
        if not expected:
            # Single job: the job is its own gate, nothing to cover.
            continue
        declared = set(_needs(pr_workflows[workflow]["jobs"][job_id]))
        missing = expected - declared
        assert not missing, (
            f"{workflow}: {sorted(missing)} run on pull requests but "
            f"{job_id!r} does not wait for them, so the required check does "
            f"not cover them."
        )


def test_gates_run_even_when_an_earlier_job_fails(pr_workflows):
    """A gate must survive an upstream failure. Two conditions do that.

    `always()` is the blunt one and was the only one accepted here. It runs
    the gate even when the *run* was cancelled, and the gate script treats a
    cancelled dependency as a failure -- so a run superseded by a concurrency
    group publishes a red check that can land after its replacement's green
    one and become the latest result (#449).

    `!cancelled()` is the precise one: still runs on failure, which is the
    case the gate exists for, and steps aside when the run was cancelled and
    there is therefore nothing to report. What neither may be is absent or
    success-conditional, because a gate skipped on upstream failure never
    reports at all and branch protection waits forever instead of going red.

    A gate in an approval-gated file also carries the approval and trigger
    terms (`needs.approval.outputs.approved == 'true' && always() && ...`):
    without approval it is skipped on purpose, like the jobs it covers.
    """
    for (workflow, job_id), (_, covered) in REQUIRED_CHECKS.items():
        if not covered:
            continue  # its own gate; nothing upstream to survive
        job = pr_workflows[workflow]["jobs"][job_id]
        condition = " ".join(str(job.get("if", "")).split())
        survives_failure = (
            "always()" in condition or "!cancelled()" in condition
        )
        assert survives_failure, (
            f"{workflow}: {job_id!r} has `if: {condition}`, which does not "
            f"survive an upstream failure. Use `always()` or a condition "
            f"built on `!cancelled()`. Without one the gate is skipped when "
            f"an earlier job fails, and a skipped required check never "
            f"reports -- the pull request waits for a status that never "
            f"arrives instead of showing a failure."
        )


def test_exclusions_are_justified(pr_workflows):
    """A job left out of a gate must really be unable to run on a PR."""
    for (workflow, job_id), expected_condition in CANNOT_RUN_ON_PR.items():
        job = pr_workflows[workflow]["jobs"][job_id]
        condition = " ".join(str(job.get("if", "")).split())
        assert expected_condition in condition, (
            f"{workflow}: {job_id!r} is excluded from its gate on the grounds "
            f"that it cannot run on a pull request, but its condition is "
            f"{condition!r}, which does not contain {expected_condition!r}."
        )


def test_ci_cd_waits_for_an_approving_review():
    """On a pull request, CI/CD runs only after an approving review.

    Every job in the approval-gated files, except the gate itself and the
    workflow guard, must need `approval` and test its output; the gate must
    not run for a review that is not an approval. pr-policy.yml is the
    review stage and must not wait for approval.
    """
    for workflow in APPROVAL_GATED:
        jobs = _load(workflow)["jobs"]
        assert "approval" in jobs, f"{workflow}: no approval job"
        assert "reusable-approval-gate.yml" in str(jobs["approval"].get("uses")), (
            f"{workflow}: the approval job does not call reusable-approval-gate.yml")
        assert "github.event.review.state == 'approved'" in str(
            jobs["approval"].get("if")), (
            f"{workflow}: the approval job also runs for non-approving reviews")
        for job_id, job in jobs.items():
            if job_id in {"approval", "workflow-guard"}:
                continue
            assert "approval" in _needs(job), (
                f"{workflow}: {job_id!r} does not need `approval`, so it runs "
                f"on a pull request before an approving review")
            assert APPROVED in " ".join(str(job.get("if", "")).split()), (
                f"{workflow}: {job_id!r} does not check {APPROVED!r}")
    guard = _load("ci.yml")["jobs"]["workflow-guard"]
    assert "approval" not in _needs(guard), "the workflow guard must not wait for approval"
    for job_id, job in _load("pr-policy.yml")["jobs"].items():
        assert "approval" not in _needs(job), (
            f"pr-policy.yml: {job_id!r} is a review-stage check and must not "
            f"wait for approval")


# ---- the rule itself, executed rather than pattern-matched -------------------

def _run_gate(payload, argv=None):
    return subprocess.run(
        argv or ["bash", str(GATE_SCRIPT)], input=payload,
        capture_output=True, text=True,
    ).returncode


def test_gate_script_exists_and_is_executable():
    assert GATE_SCRIPT.is_file(), f"{GATE_SCRIPT} is missing"
    # The gates pipe into the path itself, so the mode matters. It is committed
    # 100755, but `git update-index --chmod=-x`, a core.fileMode=false checkout
    # or a zip export would strip it and break all three gates at once.
    assert os.access(GATE_SCRIPT, os.X_OK), (
        f"{GATE_SCRIPT} is not executable, but the gate jobs invoke it as a "
        f"command rather than passing it to bash."
    )


def test_gate_names_itself_in_its_own_failure_message():
    """Three checks share one script, so the message must name the right one."""
    out = subprocess.run(
        [str(GATE_SCRIPT)], input=json.dumps({"a": {"result": "failure"}}),
        capture_output=True, text=True, env={**os.environ, "GATE_NAME": "Build Gate"},
    )
    assert "Build Gate failed" in out.stdout + out.stderr, (
        f"the gate reported under a name that is not its own: {out.stdout!r} "
        f"{out.stderr!r}"
    )


def test_gate_script_runs_the_way_the_workflows_invoke_it():
    """The parametrized cases say `bash <script>`; the workflows do not."""
    direct = [str(GATE_SCRIPT)]
    assert _run_gate(json.dumps({"a": {"result": "success"}}), direct) == 0
    assert _run_gate(json.dumps({"a": {"result": "skipped"}}), direct) == 1


@pytest.mark.parametrize("results,expected", [
    ({"a": {"result": "success"}}, 0),
    ({"a": {"result": "success"}, "b": {"result": "success"}}, 0),
    ({"a": {"result": "failure"}}, 1),
    ({"a": {"result": "skipped"}}, 1),
    ({"a": {"result": "cancelled"}}, 1),
    ({"a": {"result": "success"}, "b": {"result": "skipped"}}, 1),
])
def test_gate_script_accepts_only_all_success(results, expected):
    """The rule is run against real inputs, not grepped for in the YAML.

    The previous version searched the workflow's `run:` text for `!= "success"`
    and `exit 1`, which would pass for those tokens sitting in a comment and
    fail for a correct rewrite that said the same thing differently.
    """
    assert _run_gate(json.dumps(results)) == expected


@pytest.mark.parametrize("payload", ["", "null", "{}", "[]"])
def test_gate_script_refuses_an_empty_context(payload):
    """No results is not the same as no failures.

    `{}` and `[]` are valid JSON with no job in them: the script found no
    job that failed, printed "All jobs succeeded." and passed, having
    checked nothing.
    """
    assert _run_gate(payload) == 1


def test_every_gate_invokes_the_shared_script(pr_workflows):
    """One rule in one place, so the tests above cover every gate."""
    for (workflow, job_id), (_, covered) in REQUIRED_CHECKS.items():
        job = pr_workflows[workflow]["jobs"][job_id]
        if not covered:
            continue
        script = "\n".join(str(s.get("run", "")) for s in job.get("steps", []))
        assert "ci-gate-check.sh" in script, (
            f"{workflow}: {job_id!r} does not call "
            f".github/scripts/ci-gate-check.sh, so its behaviour is not "
            f"covered by the tests above."
        )


def test_every_gate_checks_out_the_repository_before_running_the_script(
    pr_workflows,
):
    """Grepping the `run:` text is not evidence that the script can run.

    `Full-stack integration summary` invoked the script with no checkout step,
    so it exited 127 on a missing file -- red for a reason unrelated to its
    dependencies and never green, which would make a required check on that
    name block every merge. The test above passed on that commit.
    """
    for (workflow, job_id) in REQUIRED_CHECKS:
        job = pr_workflows[workflow]["jobs"][job_id]
        steps = job.get("steps", [])
        runs = "\n".join(str(s.get("run", "")) for s in steps)
        if ".github/scripts/" not in runs:
            continue
        assert any(
            str(s.get("uses", "")).startswith("actions/checkout")
            for s in steps
        ), (
            f"{workflow}: {job_id!r} runs a script from the repository but "
            f"never checks the repository out, so the step exits 127 and the "
            f"check can never report success."
        )


def test_every_gate_passes_its_own_display_name_to_the_script(pr_workflows):
    """A log that names a different check than the one that failed misleads."""
    for (workflow, job_id), (display, _) in REQUIRED_CHECKS.items():
        job = pr_workflows[workflow]["jobs"][job_id]
        steps = job.get("steps", [])
        for step in steps:
            if "ci-gate-check.sh" not in str(step.get("run", "")):
                continue
            declared = (step.get("env") or {}).get("GATE_NAME")
            assert declared == display, (
                f"{workflow}: {job_id!r} reports as {display!r} but tells the "
                f"gate script it is {declared!r}, so a failure is logged under "
                f"the wrong check name."
            )

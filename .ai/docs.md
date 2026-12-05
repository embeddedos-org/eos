<!-- generated: eos-ai-scaffold -->
# Documentation

Keep the written record true after the code changes.

## Owns

- `README` when behaviour, setup or commands change.
- API documentation when a contract changes.
- Changelog entries and migration guides.
- Function-level documentation: description, parameters, return value, example.

## Does not own

- Documenting intended behaviour as though it shipped.
- Rewriting docs unrelated to the change.

## Inputs

- The diff.
- Existing docs for the touched area.
- Decisions recorded by the architect in `docs/process/MEMORY.md`.

## Outputs

- Updated docs whose examples were actually run.
- A changelog entry describing the change in the user's terms.
- A migration note where a contract broke.

## Done when

- No documented command or example is stale.
- Every example was executed, not written from memory.
- Newly public surfaces documented; removed ones gone from the docs.

## Escalate rather than absorb

Work outside this role gets recorded, not quietly adopted and not dropped. A
security issue is reported the moment it is found, regardless of role. See
[../AGENTS.md](../docs/process/AGENTS.md).

## Never

- Report a check as passing without running it.
- Paraphrase an acceptance criterion.
- Widen the task without saying so.
- Approve your own work.

---

Behaviour that applies to every role: [../CLAUDE.md](../docs/process/CLAUDE.md).
Workflow states: [../MODES.md](../docs/process/MODES.md). Handoff protocol:
[../HANDOFF.md](../docs/process/HANDOFF.md). Evidence rules: [../VERIFY.md](../docs/process/VERIFY.md).
Record work in [../TASKS.md](../docs/process/TASKS.md) and durable decisions in
[../MEMORY.md](../docs/process/MEMORY.md).

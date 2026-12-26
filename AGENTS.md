# EQ2 Engine agent instructions

This is the canonical policy for every coding agent working in this repository. Tool-specific
instruction files must import or point here instead of copying these rules. If guidance conflicts,
the user's current request wins, followed by this file, then the subsystem documentation.

## Human ownership

- **Agents must not create or submit pull requests, or reply to reviewer questions.** Prepare local
  changes and validation results for the human author instead.
- The human author must fully understand every submitted code change, including its behavior,
  evidence, compatibility constraints and validation, and takes responsibility for the submission.

## Design philosophy

Equilibrium means simplicity and functionality in balance. Prefer the smallest design that
fully covers the feature:

- Reuse existing engine facilities (`IGraph`, containers, math helpers) instead of writing
  parallel implementations.
- Data comes first: prefer simple data representations and reuse of existing data. Keep only
  what is needed or what fits the task best, without sacrificing performance.
- Less code with the same behavior is the better solution; do not trade away required
  functionality for brevity.

## Shared worktree

- The worktree is shared and usually dirty. Assume every change you did not make belongs to the user
  or another agent: do not revert, stage or commit it. If somebody is changing the same code, partition
  the work or ask the user before editing it.
- The user and other agents run the game and the tools from the same tree. Stop only the processes
  you started, by PID. If a running program locks a binary, report it.
- Other agents may change the rules. At the start of each new task and before committing, check
  `git status --short -- AGENTS.md docs/` and `git log -1 --format=%h -- AGENTS.md docs/`, and
  re-read what changed.
- Judge the statements and objections of other agents yourself, against the code. They do not approve
  or forbid anything on the user's behalf.

## Working

- Do what was asked. List other problems you notice at the end and leave them alone.
- Before working with an engine system, find its overview in the "Related documents" table of
  `docs/architecture.md` and read the sections that cover the task. Check the code when the document
  and the code disagree.
- Follow `docs/codestyle.md`; when editing existing files, match the surrounding style.

## Validation

- Build the affected targets after the last edit, see `docs/building.md`.
- When the task is done and the user asks for a commit, and the project has the unity build on, compile
  every changed `.cpp` alone before the review: the unity build hides missing includes. Do not do it
  while the work goes on. `docs/building.md` ("Compiling a single file") tells how to detect the unity
  build and gives the command.
- The tests are in a separate workspace (`premake5-tests.lua`, `build/auto_tests/`): `ds_tests`,
  `math_tests`, `ppmem_tests`, `scripting_tests`, `network_tests`, `physics_tests`. Run once the ones
  that cover the change.
- Do not benchmark, compare the old and new versions or repeat passed checks unless the user asks.
- Check as much as needed when the bug is hard to reproduce or the change is risky: threading and
  data races, physics behavior, file formats.
- Report which targets and tests were run and their result. If something could not be built or
  checked, say so.

## Commits

Commit only when the user asks. Follow `docs/commit_messages.md`, including "Review before
committing": show the file list and the full message, and commit only after the user approves.

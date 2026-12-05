# Contributing to split-flap-emulator

The emulator runs the real split-flap controller and module firmware against a
model of the display hardware, so firmware changes can be tested before they
reach real boards. Contributions take the project's licence:

GPL-2.0-only (see [LICENSE](LICENSE)).

## Setting up

Everything in this repository builds and tests through the development
container, so Linux-only steps behave the same on Windows, Linux and macOS:

1. Install Docker ([docs/development.md](docs/development.md) lists which
   edition per host).
2. From a clean clone, run the one-command smoke test. It builds a hello-world
   C target and runs the Python test suite inside the container:

   ```
   tools/dev.sh bash tools/dev-smoke.sh        # Git Bash, Linux, macOS
   tools/dev.ps1 bash tools/dev-smoke.sh       # PowerShell (Windows)
   ```

Host-native Python work needs Python >= 3.11 with
`pip install -e '.[dev]'` (installs pytest and ruff).

## Branches and pull requests

- One pull request per issue, and per implementation-plan step
  ([docs/implementation-plan.md](docs/implementation-plan.md)). Comment a
  report with the step number (for example **P0.3**) on the issue when the PR
  is ready.
- Branch names start with the Conventional Commit type of the PR title, then a
  slug: `build/name-of-change`, `docs/name-of-change`, `ci/name-of-change`.
- The pull request title follows [Conventional Commits](https://www.conventionalcommits.org/):
  `feat(core): ...`, `build: ...`, `ci: ...`, `docs: ...` and so on. The title
  is what the repository's labeler reads.

## Commits

- Conventional Commit subject, then a body that says what the change does and
  why it is designed that way.
- Commits end with a `Co-Authored-By:` trailer naming the author of the change
  (for agent-assisted work, the trailer names the agent).
- Never force-added commits into ignored paths: the repository ignores build
  output, virtual environments and run artifacts, and those files stay out of
  commits. `git add -f` is not used in this repository.

## Pull request bodies

Use the pull request template: a summary of what and why, the review focus,
and the verification actually performed. PRs from an AI agent end with the
agent's standard attribution line.

Work stops at **ready to merge**. Merging, tagging and releasing are done by
the maintainer, in line with the plan's release flow, and no automated account
does any of these.

## Review helpers

The repository labels that trigger its review agents (`hermes:go`,
`hermes:review`, `pr-agent:go`) are applied by the maintainer, not by
contributors or by the agents themselves.

## Writing style

Describe what the code is and why it is designed that way. Do not describe the
design by comparison with other projects, and do not name individuals taken
from chats or forums in commits, pull requests, issues or documentation.

## Issue templates

New work starts from the **task** template (goal, scope, acceptance criteria,
dependencies); defects use the **bug** template. Keep an issue's report
current while its closing PR is open: later plan steps link to the issue
instead of restating what was decided.

## Licence agreement

Contributions are covered by the repository licence above (GPL-2.0-only, by
contribution under the hosting platform's terms).

**Contributor licence agreement (CLA): deliberately undecided.** This
placeholder stands until the maintainer decides whether a CLA applies; no
agreement exists yet, and none should be assumed.

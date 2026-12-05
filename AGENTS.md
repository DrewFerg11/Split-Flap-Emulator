# Working rules for agents

These are the repository's public working rules for AI agents (and the
baseline expectations for human contributors). They agree with
[CONTRIBUTING.md](CONTRIBUTING.md) and with the plan
([docs/implementation-plan.md](docs/implementation-plan.md), "Conventions for
every issue").

## Design and description

- Describe what the code is and why it is designed that way — original
  reasoning, stated plainly. Do not describe a design by comparison with other
  projects, and do not name individuals from chats or forums in commits, pull
  requests, issues or documentation.

## One pull request per issue

- Each implementation-plan issue is one pull request. Comment a report with
  the step number (for example **P0.4**) on the issue when the PR opens, keep
  the issue updated while the PR is open, and let the merge close it.
- Never merge, tag or release. Work stops at **ready to merge**; the
  maintainer merges, creates tags, and runs the release flow.

## Commit and pull request conventions

- Pull request titles use [Conventional Commits](https://www.conventionalcommits.org/):
  `feat(core): ...`, `build: ...`, `ci: ...`, `docs: ...`. Branch names start
  with that same type as a prefix (`build/name`, `docs/name`, `ci/name`), so
  the repository's title labeler can categorize the work.
- PR bodies from an agent end with the agent's standard attribution line.
  Commits end with the agent's `Co-Authored-By:` trailer, and carry a body
  that says what the change does and why.
- Never commit ignored paths, and never use `git add -f`.

## Labels

- Labels that trigger the repository's review agents (`hermes:go`,
  `hermes:review`, `pr-agent:go`) are applied by the maintainer unless an
  issue or reviewer explicitly asks for one. Do not apply `hermes:go`.

## Verification before ready

- Verify what can be verified before calling a PR ready: the lint and test
  suites pass (`ruff check .`, `pytest`, and the container one-command smoke
  test), and the acceptance criteria of the issue are demonstrably met on a
  clean checkout. State the verification in the PR body rather than claiming it.

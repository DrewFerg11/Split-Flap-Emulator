# Development

The emulator's Linux-only build steps (the C core, and later the QEMU and
firmware builds) run the same everywhere by running in the same container.
The container ships the toolchain: gcc, g++, clang-format, CMake, Ninja,
Python, Git and PlatformIO.

## Prerequisites

- **Windows:** Docker Desktop with the WSL2 backend. Commands run from
  PowerShell (`tools/dev.ps1`) or Git Bash (`tools/dev.sh`).
- **Linux:** Docker Engine. Commands run from `tools/dev.sh`.
- **macOS:** Docker Desktop. Commands run from `tools/dev.sh`.

## First run

From a clean clone, one command builds the toolchain's smoke target — a
hello-world C program built with CMake and Ninja — and runs the Python test
suite, all inside the container:

| Host | Command |
|---|---|
| Windows (PowerShell) | `tools/dev.ps1 bash tools/dev-smoke.sh` |
| Windows (Git Bash) | `tools/dev.sh bash tools/dev-smoke.sh` |
| Linux, macOS | `tools/dev.sh bash tools/dev-smoke.sh` |

The first run downloads the base image and installs the toolchain; later runs
reuse the image and finish in seconds. The output ends with the smoke target's
hello line and a passing pytest run. Everything the container creates is
git-ignored (`build/`, `.venv/`).

## Running commands in the container

`tools/dev.sh` / `tools/dev.ps1` run any command with the repository mounted at
`/workspace`:

```
tools/dev.sh bash            # interactive shell inside the container
tools/dev.sh ruff check .    # lint; ruff is installed in the image
tools/dev.ps1 bash
```

Inside the container's shell, tests and the `sfemu` tool run from a virtual
environment under `build/venv`, so host and container environments never have
to share one directory:

```
python3 -m venv build/venv
build/venv/bin/pip install -e '.[dev]'
build/venv/bin/pytest
build/venv/bin/sfemu --version
```

On Linux and macOS the wrapper runs the container as your own uid, so the
files it creates in the checkout stay owned by you. Set `DEV_DOCKER_USER` to
override that.

## Lint, tests, scenarios

- **Lint:** `tools/dev.sh ruff check .` (or `tools/dev.ps1 ruff check .`), or
  ruff from a host virtual environment after `pip install -e '.[dev]'`.
- **Tests:** `tools/dev.sh bash tools/dev-smoke.sh`, or
  `build/venv/bin/pytest` inside the container.
- **Scenarios:** the `scenarios/` directory and the `sfemu run` command arrive
  with the implementation plan's phase P6. The CLI currently supports
  `--version` only.

## PlatformIO

The container includes the `pio` tool for the firmware fetch and build steps
that arrive with the plan's phases P1.3 and P5. Nothing uses it yet.

## What stays out of git

`build/` (CMake output and the container's virtual environment), `.venv/`
(a host virtual environment), `__pycache__/`, `.pytest_cache/`, and the
setuptools egg metadata are all listed in `.gitignore`.

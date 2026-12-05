#!/usr/bin/env bash
# Toolchain smoke test for the development container: configure and build a
# small C target with CMake and Ninja, run it, then install the package and
# run its tests.
#
# From the host:  tools/dev.sh bash tools/dev-smoke.sh
# (Windows PowerShell: tools/dev.ps1 bash tools/dev-smoke.sh)
#
# Everything it creates lands under build/, which git ignores. The virtual
# environment lives there too (build/venv) so host and container environments
# never have to share one directory.

set -euo pipefail

echo "== building the toolchain smoke target (CMake + Ninja + gcc)"
cmake -S tools/toolchain-smoke -B build/toolchain-smoke -G Ninja
cmake --build build/toolchain-smoke
./build/toolchain-smoke/hello

echo "== installing the package into build/venv"
# The smoke test is a cold-path check: rebuild the environment every run
# instead of upserting into a stale one (a reused venv can hide an interpreter
# that no longer exists or an editable install pointing at an old checkout).
rm -rf build/venv
python3 -m venv build/venv
build/venv/bin/pip install --quiet -e '.[dev]'

echo "== running pytest"
build/venv/bin/pytest

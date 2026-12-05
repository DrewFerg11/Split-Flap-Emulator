#!/usr/bin/env bash
# Run any command inside the emulator's development container with this
# repository mounted at /workspace. The image is built or refreshed first.
#
# Examples:
#   tools/dev.sh bash tools/dev-smoke.sh   # toolchain smoke test plus pytest
#   tools/dev.sh ruff check .              # lint outside a shell
#   tools/dev.sh bash                      # interactive shell
#
# On Linux and macOS the container runs as your own uid so files created in
# the checkout stay owned by you; set DEV_DOCKER_USER to override that.

set -euo pipefail

IMAGE="split-flap-emulator-dev"
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Path handling: Git Bash on Windows needs Windows-style paths passed to
# docker unconverted; Linux and macOS keep the POSIX path as-is.
PLATFORM=posix
case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*)
        PLATFORM=windows
        REPO_ROOT="$(cygpath -m "$REPO_ROOT")"
        export MSYS_NO_PATHCONV=1
        ;;
esac

docker build -f "$REPO_ROOT/Dockerfile.dev" -t "$IMAGE" "$REPO_ROOT"

if [ "$#" -eq 0 ]; then
    set -- bash
fi

TTY_ARGS=(--tty)
if [ ! -t 1 ]; then
    TTY_ARGS=()
fi

USER_ARGS=()
case "$PLATFORM" in
    posix) USER_ARGS=(--user "$(id -u):$(id -g)") ;;
esac
if [ -n "${DEV_DOCKER_USER:-}" ]; then
    USER_ARGS=(--user "$DEV_DOCKER_USER")
fi

# bash 3.2 (the macOS default) treats empty arrays as unbound under set -u,
# hence the guard on every array that may be empty.
docker run --rm --interactive \
    ${TTY_ARGS[@]+"${TTY_ARGS[@]}"} \
    ${USER_ARGS[@]+"${USER_ARGS[@]}"} \
    --volume "$REPO_ROOT:/workspace" \
    --workdir /workspace \
    --env GIT_CONFIG_COUNT=1 \
    --env GIT_CONFIG_KEY_0=safe.directory \
    --env GIT_CONFIG_VALUE_0=/workspace \
    "$IMAGE" "$@"

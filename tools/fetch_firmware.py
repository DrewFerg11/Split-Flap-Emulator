#!/usr/bin/env python3
"""Fetch the pinned firmware source into a local cache, or name a local checkout.

The emulator never patches and never commits the firmware source: it fetches
exactly the commit named in ``firmware.json`` into a cache directory and builds
from there. Refusing to modify any tree is structural: the script writes
nothing outside the cache directory it owns (``--local`` paths are used
read-only), and it exposes no option that names an existing tree to change.

Cache behaviour: when the cache already holds the pinned commit, no network
contact is made and the cached tree is verified and reported, so builds rebuild
offline from a populated cache. A dirty cache worktree is refused, since a
dirty cache is an unknown source with a pin's identity.

Output: a single JSON object on stdout describing the resolved source, with a
stable schema consumed by later phases (build identity, provenance):

    {
      "source": "fresh" | "cache" | "local",
      "repository": "<origin URL>",
      "ref": "<branch name or detached-HEAD note>",
      "commit": "<40-hex full sha>",
      "dirty": <bool>,
      "path": "<absolute path of the firmware tree>"
    }

Exit codes: 0 on success, 2 on a pin/verification error, 3 on a git or
environment error.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

DEFAULT_CACHE_DIR = Path("cache") / "firmware"
DEFAULT_PIN_FILE = Path("firmware.json")
HEX_DIGITS = set("0123456789abcdef")


class FetchError(Exception):
    """A pin or verification problem the caller must fix."""

    exit_code = 2


class GitError(Exception):
    """A git command failed in a way that is not the caller's fault."""

    exit_code = 3


def load_pin(pin_file: Path) -> dict:
    """Read and validate firmware.json."""
    try:
        data = json.loads(pin_file.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise FetchError(f"pin file not found: {pin_file}") from exc
    except json.JSONDecodeError as exc:
        raise FetchError(f"pin file is not valid JSON: {pin_file}: {exc}") from exc

    for key in ("repository", "ref", "commit"):
        value = data.get(key)
        if not isinstance(value, str) or not value:
            raise FetchError(f"pin file misses a usable '{key}': {pin_file}")

    # Git interpolates both values into argv (refs and repository URLs are
    # command-line words), so anything git could read as an option or as a
    # helper-scoped URL is command execution, not fetch configuration. The
    # pin must name a real ref on a real remote: option-shaped and
    # helper-shaped values are refused before any argv is built.
    ref = data["ref"]
    if ref.startswith("-") or "::" in ref or not re.fullmatch(r"[A-Za-z0-9._/-]+", ref):
        raise FetchError(
            f"'ref' {ref!r} is not a plain git ref name (option-like and "
            "helper-shaped refs are refused): " + str(pin_file)
        )
    repository = data["repository"]
    if repository.startswith("-") or "::" in repository:
        raise FetchError(
            f"'repository' {repository!r} uses an option-like or helper-shaped "
            "URL form, which is refused: " + str(pin_file)
        )
    scheme_match = re.match(r"^([A-Za-z0-9+.-]+)://", repository)
    if scheme_match is not None:
        allowed = scheme_match.group(1) in {
            "https",
            "http",
            "ssh",
            "git+ssh",
            "git",
            "file",
        }
        if not allowed:
            raise FetchError(
                f"'repository' {repository!r} names a URL scheme outside the "
                "allowed set (https, http, ssh, git+ssh, git, file): " + str(pin_file)
            )
    if any(character in repository for character in (chr(0), chr(13), chr(10), chr(9))):
        raise FetchError(f"'repository' contains control characters: {pin_file}")
    commit = data["commit"].lower()
    if len(commit) != 40 or not set(commit) <= HEX_DIGITS:
        raise FetchError(f"'commit' is not a full 40-digit hex sha: {pin_file}")
    return {"repository": data["repository"], "ref": data["ref"], "commit": commit}


def cache_holds_commit(cache_git_dir: Path, commit: str) -> bool:
    """True when the object database already contains the commit."""
    proc = subprocess.run(
        ["git", "cat-file", "-e", f"{commit}^{{commit}}"],
        cwd=cache_git_dir,
        capture_output=True,
        text=True,
    )
    return proc.returncode == 0


def ensure_cache_repo(cache: Path, repository: str) -> None:
    """Create the cache as a git repository with the pin's remote set.

    The remove-and-re-add keeps the remote equal to the pin on every fresh
    fetch path (the scheme check in load_pin runs before this argv is
    built). The offline path never touches the remote: a cache built before
    a pin's repository changed keeps serving its commit offline by design,
    because the pin, not the remote config, is the source of truth there.
    """
    cache.mkdir(parents=True, exist_ok=True)
    if not (cache / ".git").exists():
        run_git(["init", "--quiet"], cwd=cache)
        # The cache is tool-owned, so its line-ending handling is pinned here:
        # checkouts reproduce the committed bytes exactly, which is what makes
        # repeated fetches of one commit byte-identical on any host git
        # configuration.
        run_git(["config", "core.autocrlf", "false"], cwd=cache)
        run_git(["config", "core.eol", "lf"], cwd=cache)
    run_git(["remote", "remove", "origin"], cwd=cache, ok=False)
    run_git(["remote", "add", "origin", repository], cwd=cache)


def run_git(args: list[str], cwd: Path | None = None, ok: bool = True) -> str:
    """Run one git command.

    With ``ok=False`` a nonzero return is tolerated (returns instead of
    raising), used for idempotent setup steps.
    """
    proc = subprocess.run(["git", *args], cwd=cwd, text=True, capture_output=True)
    if proc.returncode != 0:
        if ok:
            raise GitError(f"git {' '.join(args)} failed: {proc.stderr.strip()}")
        return ""
    return proc.stdout.strip()


def checkout_and_verify(cache: Path, commit: str) -> None:
    """Point the cache worktree at the commit and verify the result."""
    run_git(["checkout", "--force", "--detach", commit], cwd=cache)
    run_git(["reset", "--quiet", "--hard", commit], cwd=cache)
    head = run_git(["rev-parse", "HEAD"], cwd=cache)
    if head != commit:
        raise FetchError(f"cache HEAD is {head}, not the pinned {commit}")


def assert_clean_worktree(cache: Path, commit: str) -> None:
    status = run_git(["status", "--porcelain"], cwd=cache)
    if status:
        raise FetchError(
            f"cache worktree under {cache} is dirty; clear it or use --cache-dir "
            f"(refusing to report a pin build from {commit} with modified files)"
        )


def resolve_pinned(pin: dict, cache: Path) -> dict:
    """Resolve the pin through the cache, from network only when necessary."""
    commit = pin["commit"]
    # Offline gate: a cached pin verifies without any remote contact. The
    # pin's ref and repository are enforced only on the fresh-fetch path
    # below; the cache path's guarantee is the commit object itself.
    if (cache / ".git").exists() and cache_holds_commit(cache / ".git", commit):
        # Offline path: the cached commit verifies without any remote contact.
        checkout_and_verify(cache, commit)
        assert_clean_worktree(cache, commit)
        return {
            "source": "cache",
            "repository": pin["repository"],
            "ref": pin["ref"],
            "commit": commit,
            "dirty": False,
            "path": str(cache.resolve()),
        }

    ensure_cache_repo(cache, pin["repository"])
    try:
        # Fetching the exact sha keeps the shallow clone at one commit.
        run_git(["fetch", "--depth", "1", "origin", commit], cwd=cache)
    except GitError:
        # Fall back to the ref, shallow first, then full for an older pin,
        # since a shallow ref fetch only carries the branch tip.
        run_git(["fetch", "--depth", "1", "origin", pin["ref"]], cwd=cache)
        if not cache_holds_commit(cache / ".git", commit):
            run_git(["fetch", "origin", pin["ref"]], cwd=cache)
    if not cache_holds_commit(cache / ".git", commit):
        raise FetchError(
            f"pinned commit {commit} is not reachable at ref '{pin['ref']}' "
            f"of {pin['repository']}; the pin is older than the fetched tip "
            "or wrong"
        )
    checkout_and_verify(cache, commit)
    assert_clean_worktree(cache, commit)
    return {
        "source": "fresh",
        "repository": pin["repository"],
        "ref": pin["ref"],
        "commit": commit,
        "dirty": False,
        "path": str(cache.resolve()),
    }


def resolve_local(path: Path, pin: dict) -> dict:
    """Describe an existing checkout used directly; never modified."""
    if not path.exists():
        raise FetchError(f"--local path does not exist: {path}")
    if not (path / ".git").exists():
        raise FetchError(
            f"--local path is not a git checkout, so its identity cannot be recorded: {path}"
        )
    commit = run_git(["rev-parse", "HEAD"], cwd=path)
    status = run_git(["status", "--porcelain"], cwd=path)
    repository = run_git(["config", "--get", "remote.origin.url"], cwd=path, ok=False)
    branch = run_git(["symbolic-ref", "--short", "--quiet", "HEAD"], cwd=path, ok=False)
    if not repository:
        repository = pin["repository"]
    return {
        "source": "local",
        "repository": repository,
        "ref": branch if branch else "HEAD (detached)",
        "commit": commit,
        "dirty": bool(status),
        "path": str(path.resolve()),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="fetch_firmware",
        description="Fetch the pinned firmware commit, or record a local checkout.",
    )
    parser.add_argument(
        "--pin",
        type=Path,
        default=DEFAULT_PIN_FILE,
        help="pin file to read (default: firmware.json)",
    )
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=DEFAULT_CACHE_DIR,
        help="cache directory the fetch owns (default: cache/firmware)",
    )
    parser.add_argument(
        "--local",
        type=Path,
        metavar="PATH",
        help="use this existing checkout instead of fetching (read-only)",
    )
    args = parser.parse_args(argv)

    try:
        pin = load_pin(args.pin)
        if args.local:
            result = resolve_local(args.local, pin)
        else:
            result = resolve_pinned(pin, args.cache_dir)
    except (UnicodeDecodeError, UnicodeEncodeError) as exc:
        # Local git metadata that is not valid UTF-8 (an odd branch name or
        # remote path) cannot be reported; the fetch itself is complete.
        print(
            "fetch_firmware: cannot report identity, git metadata is not "
            f"decodable as UTF-8: {exc}",
            file=sys.stderr,
        )
        return 2
    except FetchError as exc:
        print(f"fetch_firmware: {exc}", file=sys.stderr)
        return FetchError.exit_code
    except GitError as exc:
        print(f"fetch_firmware: {exc}", file=sys.stderr)
        return GitError.exit_code

    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())

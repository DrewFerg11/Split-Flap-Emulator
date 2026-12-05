"""Split-flap emulator command-line interface.

Currently exposes the build-identity commands (P1.4). Later phases add the
``run`` subcommand, speed control and provenance output, as set out in
``docs/implementation-plan.md`` (P6.4).
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

from split_flap_emulator import buildinfo

PACKAGE = "split_flap_emulator"
FALLBACK_VERSION = buildinfo.FALLBACK_VERSION


def version() -> str:
    """Return the installed package version derived from git tags."""
    return buildinfo.version()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="sfemu",
        description="Run the split-flap emulator.",
    )
    parser.add_argument(
        "--version",
        action="version",
        version=f"sfemu {version()}",
        help="show the version and exit",
    )
    subcommands = parser.add_subparsers(dest="command", metavar="COMMAND")

    build_info = subcommands.add_parser(
        "build-info",
        help="print or validate a build identity file",
    )
    build_info_sub = build_info.add_subparsers(dest="build_info_command", required=True)

    show = build_info_sub.add_parser("show", help="print the identity JSON")
    show.add_argument(
        "path",
        nargs="?",
        type=Path,
        default=buildinfo.DEFAULT_BUILD_INFO_PATH,
        metavar="PATH",
        help=f"identity file (default: {buildinfo.DEFAULT_BUILD_INFO_PATH})",
    )

    validate = build_info_sub.add_parser(
        "validate",
        help="compare an identity file with a freshly derived one",
    )
    validate.add_argument(
        "path",
        nargs="?",
        type=Path,
        default=buildinfo.DEFAULT_BUILD_INFO_PATH,
        metavar="PATH",
        help=f"identity file (default: {buildinfo.DEFAULT_BUILD_INFO_PATH})",
    )
    validate.add_argument(
        "--repo-root",
        type=Path,
        default=None,
        metavar="PATH",
        help="repository root holding tools/ and the digest source trees",
    )
    validate.add_argument(
        "--pin",
        type=Path,
        default=None,
        metavar="PATH",
        help="pin file for the derivation (default: <repo-root>/firmware.json)",
    )
    validate.add_argument(
        "--cache-dir",
        type=Path,
        default=None,
        metavar="PATH",
        help="derive identity from this fetch cache (offline when warm)",
    )
    validate.add_argument(
        "--local",
        type=Path,
        metavar="PATH",
        help="derive identity from this local firmware checkout",
    )
    return parser


def _derive_identity(args: argparse.Namespace) -> dict:
    """Derive an identity from the repository trees and a fresh fetch result."""
    repo_root = (args.repo_root or Path.cwd()).resolve()
    fetch_script = repo_root / "tools" / "fetch_firmware.py"
    if not fetch_script.exists():
        raise buildinfo.DerivationError(
            f"no fetch script under {repo_root / 'tools'}; pass --repo-root at "
            "the repository root so the identity can be re-derived"
        )

    pin = args.pin or repo_root / "firmware.json"
    if args.local is not None:
        fetch_args = ["--local", str(args.local), "--pin", str(pin)]
    else:
        cache_dir = args.cache_dir or repo_root / "cache" / "firmware"
        fetch_args = ["--pin", str(pin), "--cache-dir", str(cache_dir)]

    proc = subprocess.run(
        [sys.executable, str(fetch_script), *fetch_args],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise buildinfo.DerivationError(f"deriving identity failed:\n{proc.stderr.strip()}")

    return {
        "schema": buildinfo.SCHEMA_VERSION,
        "emulator": {"name": PACKAGE, "version": version()},
        "firmware": json.loads(proc.stdout),
        "build": {},
        "digests": {
            "shims": buildinfo.digest_tree(repo_root / "shims"),
            "core": buildinfo.digest_tree(repo_root / "core"),
        },
    }


def _build_info_show(path: Path) -> int:
    """Print the identity file, after a structural check."""
    info = buildinfo.load(path)
    print(json.dumps(info, indent=2))
    return 0


def _build_info_validate(args: argparse.Namespace) -> int:
    """Validate structure, then compare against a freshly derived identity.

    Derivation failures propagate as ``DerivationError`` for the caller to
    report with its own exit status.
    """
    recorded = buildinfo.load(args.path)
    actual = _derive_identity(args)

    differences = buildinfo.diff(actual, recorded)
    if differences:
        print("sfemu build-info: identity mismatch:", file=sys.stderr)
        for difference in differences:
            print(f"  {difference}", file=sys.stderr)
        return 1

    print("sfemu build-info: identity matches the derived build")
    return 0


def main(argv: list[str] | None = None) -> int:
    """Entry point for the ``sfemu`` console script.

    ``--version`` exits through ``argparse`` with status 0 after printing the
    version; the ``build-info`` subcommands return their own statuses (0 on
    success, 2 on an unusable identity file, 1 on a mismatch, 3 when the
    identity cannot be re-derived).
    """
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.command == "build-info":
        try:
            if args.build_info_command == "show":
                return _build_info_show(args.path)
            return _build_info_validate(args)
        except buildinfo.DerivationError as exc:
            print(f"sfemu build-info: cannot derive identity: {exc}", file=sys.stderr)
            return 3
        except buildinfo.BuildInfoError as exc:
            print(f"sfemu build-info: {exc}", file=sys.stderr)
            return 2
        except OSError as exc:
            print(f"sfemu build-info: {exc}", file=sys.stderr)
            return 2

    return 0


if __name__ == "__main__":  # pragma: no cover - direct execution
    sys.exit(main())

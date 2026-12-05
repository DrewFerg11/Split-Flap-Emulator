"""Split-flap emulator command-line interface.

This is a stub so the package is installable and testable before any
functionality lands. Later phases add the ``run`` subcommand, speed control
and provenance output, as set out in ``docs/implementation-plan.md`` (P6.4).
"""

from __future__ import annotations

import argparse
import sys
from importlib import metadata

PACKAGE = "split_flap_emulator"
FALLBACK_VERSION = "0.0.0"


def version() -> str:
    """Return the installed package version derived from git tags."""
    try:
        return metadata.version(PACKAGE)
    except metadata.PackageNotFoundError:  # pragma: no cover - running uninstalled
        return FALLBACK_VERSION


def main(argv: list[str] | None = None) -> int:
    """Entry point for the ``sfemu`` console script.

    Returns 0 on success. ``--version`` exits through ``argparse`` with
    status 0 after printing the version.
    """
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
    parser.parse_args(argv)
    return 0


if __name__ == "__main__":  # pragma: no cover - direct execution
    sys.exit(main())

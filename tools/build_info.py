#!/usr/bin/env python3
"""Generate build identity artifacts from an already-derived firmware fetch.

Writes ``build-info.json`` (default: ``build/build-info.json``) and, when
asked, the C header native binaries embed. The identity is content-based:
without timestamps, identical inputs produce byte-identical artifacts.

The firmware record comes from the fetch script's JSON output (P1.3)::

    python tools/fetch_firmware.py > build/fetch.json
    python tools/build_info.py --fetch build/fetch.json

Digests cover the source trees native builds compile against (the shims and
the C core); --shims-dir and --core-dir point at them, defaulting to the
checked-out repository's directories, so an out-of-tree generation can hash
anything by passing explicit paths.

Requires the split_flap_emulator package (installed by ``pip install -e
.[dev]``), which owns the identity schema and digest scheme
(split_flap_emulator.buildinfo).
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from split_flap_emulator import buildinfo


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="build_info",
        description="Generate build-info.json and the embeddable C header.",
    )
    parser.add_argument(
        "--fetch",
        type=Path,
        required=True,
        metavar="JSON",
        help="fetch result JSON, as tools/fetch_firmware.py prints",
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=None,
        help="repository root the digest defaults resolve against (default: CWD)",
    )
    parser.add_argument(
        "--shims-dir",
        type=Path,
        default=None,
        help="source tree digest for the shims (default: <repo-root>/shims)",
    )
    parser.add_argument(
        "--core-dir",
        type=Path,
        default=None,
        help="source tree digest for the C core (default: <repo-root>/core)",
    )
    parser.add_argument(
        "--define",
        action="append",
        default=[],
        metavar="NAME=VALUE",
        help="build define; repeatable",
    )
    parser.add_argument(
        "--compiler",
        default="",
        help="compiler identity string recorded verbatim (for example 'gcc 13.3.0')",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="identity JSON path (default: build/build-info.json)",
    )
    parser.add_argument(
        "--header",
        type=Path,
        default=None,
        help="also write the generated C header here",
    )
    args = parser.parse_args(argv)

    try:
        fetch = json.loads(args.fetch.read_text(encoding="utf-8"))
    except FileNotFoundError:
        print(f"build_info: fetch file not found: {args.fetch}", file=sys.stderr)
        return 2
    except json.JSONDecodeError as exc:
        print(f"build_info: fetch file is not valid JSON: {exc}", file=sys.stderr)
        return 2

    repo_root = (args.repo_root or Path.cwd()).resolve()
    shims_root = args.shims_dir or repo_root / "shims"
    core_root = args.core_dir or repo_root / "core"
    out_path = args.out or repo_root / buildinfo.DEFAULT_BUILD_INFO_PATH

    try:
        defines = buildinfo.canonical_defines(args.define)
    except buildinfo.BuildInfoError as exc:
        print(f"build_info: {exc}", file=sys.stderr)
        return 2

    compiler = args.compiler.strip()
    if not compiler:
        print(
            "build_info: --compiler is required (identity records what built it)",
            file=sys.stderr,
        )
        return 2

    info = buildinfo.build_identity(
        fetch=fetch,
        defines=defines,
        compiler=compiler,
        shims_root=shims_root,
        core_root=core_root,
    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(
        json.dumps(info, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"wrote {out_path}")

    if args.header is not None:
        args.header.parent.mkdir(parents=True, exist_ok=True)
        args.header.write_text(
            buildinfo.to_c_header(info),
            encoding="utf-8",
            newline="\n",
        )
        print(f"wrote {args.header}")

    return 0


if __name__ == "__main__":
    sys.exit(main())

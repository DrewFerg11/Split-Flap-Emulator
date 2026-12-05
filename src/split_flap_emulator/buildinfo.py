"""Build identity: the schema, digests and validation shared by every build.

A build's identity answers "exactly what is this?" without trust in the
surrounding process: the emulator build, the firmware source it was built
against (see the P1.3 fetch script), the build inputs, and content digests of
the source trees involved. The JSON file and the generated C header carry the
same data, so a native binary (which embeds the header) and a run report can
be compared for identity.

The identity is content-based on purpose: no timestamps, so identical inputs
produce byte-identical artifacts and tests can assert equality.
"""

from __future__ import annotations

import hashlib
import json
from importlib import metadata
from pathlib import Path

PACKAGE = "split_flap_emulator"
FALLBACK_VERSION = "0.0.0"

SCHEMA_VERSION = 1

#: Path of the build identity file, as later phases write and read it.
DEFAULT_BUILD_INFO_PATH = Path("build") / "build-info.json"

_EMULATOR_NAME = PACKAGE
_HEX_DIGITS = set("0123456789abcdef")


class BuildInfoError(Exception):
    """The identity file is unusable or its data fails validation."""


class DerivationError(BuildInfoError):
    """A fresh identity could not be derived from the environment.

    Distinct from ``BuildInfoError`` so tools can tell an unusable artifact
    (exit 2) from an environment that cannot reproduce identity (exit 3).
    """


def version() -> str:
    """Return the installed emulator version, with a fallback for archives."""
    try:
        return metadata.version(PACKAGE)
    except metadata.PackageNotFoundError:  # pragma: no cover - uninstalled use
        return FALLBACK_VERSION


def digest_tree(root: Path) -> str:
    """Content digest over every regular file below ``root``.

    Deterministic and independent of operating system specifics: records are
    visited in sorted order of their posix-style relative path, and each
    record feeds the relative path, a NUL separator, and the file bytes. An
    empty or missing directory digests like the empty input, so an empty
    source tree has a stable digest too.
    """
    digest = hashlib.sha256()
    records: list[tuple[str, bytes]] = []
    if root.exists():
        for entry in sorted(root.rglob("*")):
            if entry.is_file():
                relative = entry.relative_to(root).as_posix()
                records.append((relative, entry.read_bytes()))
    for relative, content in records:
        digest.update(relative.encode("utf-8"))
        digest.update(b"\0")
        digest.update(content)
    return digest.hexdigest()


def _is_full_sha256(value: object) -> bool:
    return isinstance(value, str) and len(value) == 64 and set(value) <= _HEX_DIGITS


def _is_full_git_sha(value: object) -> bool:
    return isinstance(value, str) and len(value) == 40 and set(value) <= _HEX_DIGITS


def load(path: Path) -> dict:
    """Read and structurally validate a build identity file."""
    try:
        info = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise BuildInfoError(f"build identity file not found: {path}") from exc
    except json.JSONDecodeError as exc:
        raise BuildInfoError(f"build identity file is not valid JSON: {exc}") from exc
    validate_structure(info)
    return info


def validate_structure(info: dict) -> None:
    """Check that required fields exist and hold plausible values.

    Structural only: no environment is contacted, so validation works on a
    build artifact alone. ``validate_against`` adds the comparison to a
    freshly derived identity.
    """
    if not isinstance(info, dict):
        raise BuildInfoError("build identity is not a JSON object")
    if info.get("schema") != SCHEMA_VERSION:
        raise BuildInfoError(
            f"unsupported build identity schema {info.get('schema')!r}; this "
            f"build tooling implements schema {SCHEMA_VERSION}"
        )

    emulator = info.get("emulator")
    if not isinstance(emulator, dict) or not isinstance(emulator.get("version"), str):
        raise BuildInfoError("identity has no usable 'emulator.version'")

    firmware = info.get("firmware")
    if not isinstance(firmware, dict):
        raise BuildInfoError("identity has no 'firmware' object")
    for key in ("repository", "ref"):
        if not isinstance(firmware.get(key), str) or not firmware[key]:
            raise BuildInfoError(f"identity has no usable 'firmware.{key}'")
    if not _is_full_git_sha(firmware.get("commit")):
        raise BuildInfoError("identity has no usable 'firmware.commit' (40-hex)")
    if not isinstance(firmware.get("dirty"), bool):
        raise BuildInfoError("identity has no usable 'firmware.dirty'")

    build = info.get("build")
    if not isinstance(build, dict):
        raise BuildInfoError("identity has no 'build' object")
    if not isinstance(build.get("defines"), dict):
        raise BuildInfoError("identity has no usable 'build.defines'")
    if not isinstance(build.get("compiler"), str) or not build["compiler"]:
        raise BuildInfoError("identity has no usable 'build.compiler'")

    digests = info.get("digests")
    if not isinstance(digests, dict):
        raise BuildInfoError("identity has no 'digests' object")
    for key in ("shims", "core"):
        if not _is_full_sha256(digests.get(key)):
            raise BuildInfoError(f"identity has no usable 'digests.{key}' (64-hex)")


def diff(actual: dict, recorded: dict) -> list[str]:
    """Compare two structurally valid identities; return human-readable deltas.

    The emulator version is compared exactly (a mismatch usually means the
    identity was made by a different build of the package); firmware fields
    and digests carry every difference.
    """
    differences: list[str] = []

    actual_version = actual.get("emulator", {}).get("version")
    recorded_version = recorded.get("emulator", {}).get("version")
    if actual_version != recorded_version:
        differences.append(
            f"emulator.version: recorded {recorded_version!r} != derived {actual_version!r}"
        )

    recorded_firmware = recorded.get("firmware", {})
    actual_firmware = actual.get("firmware", {})
    for key in ("repository", "ref", "commit", "dirty"):
        recorded_value = recorded_firmware.get(key)
        actual_value = actual_firmware.get(key)
        if recorded_value != actual_value:
            differences.append(
                f"firmware.{key}: recorded {recorded_value!r} != derived {actual_value!r}"
            )

    recorded_digests = recorded.get("digests", {})
    actual_digests = actual.get("digests", {})
    for key in ("shims", "core"):
        recorded_value = recorded_digests.get(key)
        actual_value = actual_digests.get(key)
        if recorded_value != actual_value:
            differences.append(
                f"digests.{key}: recorded {recorded_value!r} != derived {actual_value!r}"
            )

    return differences


def build_identity(
    *,
    fetch: dict,
    defines: dict[str, str],
    compiler: str,
    shims_root: Path,
    core_root: Path,
) -> dict:
    """Assemble the identity structure from its already-derived inputs.

    ``fetch`` is one JSON record as the P1.3 fetch script prints it. The
    defines dictionary is stored sorted by name so the output only depends on
    the set of definitions, not the command-line order.
    """
    return {
        "schema": SCHEMA_VERSION,
        "emulator": {"name": _EMULATOR_NAME, "version": version()},
        "firmware": {
            "source": fetch.get("source"),
            "repository": fetch.get("repository"),
            "ref": fetch.get("ref"),
            "commit": fetch.get("commit"),
            "dirty": fetch.get("dirty"),
        },
        "build": {
            "defines": dict(sorted(defines.items())),
            "compiler": compiler,
        },
        "digests": {
            "algorithm": "sha256",
            "shims": digest_tree(shims_root),
            "core": digest_tree(core_root),
        },
    }


def to_c_header(info: dict) -> str:
    """Render the identity as a C header for native builds to embed."""
    firmware = info["firmware"]
    build = info["build"]
    defines = build["defines"]
    digest_name = info.get("digests", {}).get("algorithm", "sha256")

    lines = [
        "/* Generated by the split-flap-emulator build identity tooling.",
        " * Embeds this build's identity into a native binary. Do not edit.",
        " */",
        "#pragma once",
        f"#define SFEMU_BUILD_SCHEMA_VERSION {info['schema']}",
        f"#define SFEMU_EMULATOR_NAME {json.dumps(info['emulator']['name'])}",
        f"#define SFEMU_EMULATOR_VERSION {json.dumps(info['emulator']['version'])}",
        f"#define SFEMU_FIRMWARE_SOURCE {json.dumps(str(firmware.get('source')))}",
        f"#define SFEMU_FIRMWARE_REPOSITORY {json.dumps(str(firmware.get('repository')))}",
        f"#define SFEMU_FIRMWARE_REF {json.dumps(str(firmware.get('ref')))}",
        f"#define SFEMU_FIRMWARE_COMMIT {json.dumps(str(firmware.get('commit')))}",
        f"#define SFEMU_FIRMWARE_DIRTY {'1' if firmware.get('dirty') else '0'}",
        "#define SFEMU_BUILD_DEFINES "
        + json.dumps(",".join(f"{key}={value}" for key, value in defines.items())),
        f"#define SFEMU_BUILD_COMPILER {json.dumps(build['compiler'])}",
        f"#define SFEMU_DIGEST_ALGORITHM {json.dumps(digest_name)}",
        f"#define SFEMU_DIGEST_SHIMS {json.dumps(str(info['digests']['shims']))}",
        f"#define SFEMU_DIGEST_CORE {json.dumps(str(info['digests']['core']))}",
    ]
    return "\n".join(lines) + "\n"


def canonical_defines(pairs: list[str]) -> dict[str, str]:
    """Parse ``NAME=VALUE`` strings into the sorted definitions mapping."""
    defines: dict[str, str] = {}
    for pair in pairs:
        name, separator, value = pair.partition("=")
        if not separator or not name:
            raise BuildInfoError(f"build define must be NAME=VALUE, got {pair!r}")
        defines[name] = value
    return dict(sorted(defines.items()))

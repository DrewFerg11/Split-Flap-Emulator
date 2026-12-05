"""Tests for the build identity: digests, generation, and CLI validation."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

from split_flap_emulator import buildinfo, cli
from test_fetch_firmware import make_fixture_repository

REPO_ROOT = Path(__file__).resolve().parents[1]
GENERATOR = REPO_ROOT / "tools" / "build_info.py"
FETCH_SCRIPT = REPO_ROOT / "tools" / "fetch_firmware.py"

COMMIT_40 = "a" * 40
EMPTY_DIGEST = hashlib.sha256(b"").hexdigest()


def run_fetch(**kwargs: object) -> dict:
    """Run the fetch script with keyword arguments as its options."""
    argv = [sys.executable, str(FETCH_SCRIPT)]
    for key, value in kwargs.items():
        argv += [f"--{key.replace('_', '-')}", str(value)]
    proc = subprocess.run(argv, capture_output=True, text=True)
    assert proc.returncode == 0, proc.stderr
    return json.loads(proc.stdout)


def run_generator(*args: str) -> subprocess.CompletedProcess[str]:
    proc = subprocess.run(
        [sys.executable, str(GENERATOR), *args],
        capture_output=True,
        text=True,
    )
    assert proc.returncode == 0, proc.stderr
    return proc


def make_repo_root(root: Path) -> Path:
    """A minimal repository root: fetch script, empty digest trees, pin file."""
    (root / "tools").mkdir(parents=True)
    shutil.copy(FETCH_SCRIPT, root / "tools" / "fetch_firmware.py")
    (root / "shims").mkdir()
    (root / "core").mkdir()
    return root


def write_fetch_json(path: Path, **overrides: object) -> Path:
    record = {
        "source": "fresh",
        "repository": "https://firmware.invalid/repo.git",
        "ref": "main",
        "commit": COMMIT_40,
        "dirty": False,
        "path": "/cache/firmware",
    }
    record.update(overrides)
    path.write_text(json.dumps(record), encoding="utf-8")
    return path


def generate_into(root: Path, fetch: Path, out: Path, *extra: str) -> dict:
    run_generator(
        "--fetch",
        str(fetch),
        "--repo-root",
        str(root),
        "--compiler",
        "gcc test 9.9",
        "--out",
        str(out),
        "--define",
        "X=1",
        "--define",
        "A=2",
        *extra,
    )
    return json.loads(out.read_text(encoding="utf-8"))


def validate_args(info_path: Path, root: Path, fixture: Path) -> list[str]:
    return [
        "build-info",
        "validate",
        str(info_path),
        "--repo-root",
        str(root),
        "--local",
        str(fixture),
    ]


def test_empty_tree_has_the_empty_digest(tmp_path: Path) -> None:
    assert buildinfo.digest_tree(tmp_path / "missing") == EMPTY_DIGEST
    assert buildinfo.digest_tree(tmp_path) == EMPTY_DIGEST


def test_digest_changes_with_content_not_path_order(tmp_path: Path) -> None:
    (tmp_path / "sub").mkdir(parents=True)
    (tmp_path / "z.txt").write_text("z", encoding="utf-8")
    (tmp_path / "sub" / "a.txt").write_text("a", encoding="utf-8")
    created_late = buildinfo.digest_tree(tmp_path)

    # Creating the same content in a different order yields the same digest.
    other = tmp_path / "other-tree"
    other.mkdir()
    (other / "z.txt").write_text("z", encoding="utf-8")
    (other / "sub").mkdir()
    (other / "sub" / "a.txt").write_text("a", encoding="utf-8")
    assert buildinfo.digest_tree(other) == created_late

    # Adding one file changes the digest.
    (tmp_path / "new.txt").write_text("x", encoding="utf-8")
    assert buildinfo.digest_tree(tmp_path) != created_late


def test_generator_output_is_byte_deterministic(tmp_path: Path) -> None:
    root = make_repo_root(tmp_path / "root")
    fetch = write_fetch_json(tmp_path / "fetch.json")
    header_one = tmp_path / "h1.gen.h"
    header_two = tmp_path / "h2.gen.h"

    one = generate_into(root, fetch, tmp_path / "out" / "b1.json", "--header", str(header_one))
    two = generate_into(root, fetch, tmp_path / "out" / "b2.json", "--header", str(header_two))

    assert one == two
    one_json = tmp_path / "out" / "b1.json"
    two_json = tmp_path / "out" / "b2.json"
    assert one_json.read_bytes() == two_json.read_bytes()
    assert header_one.read_bytes() == header_two.read_bytes()

    # Defines are recorded sorted by name, whatever their command-line order.
    assert one["build"]["defines"] == {"A": "2", "X": "1"}


def test_records_dirty_and_clean_builds(tmp_path: Path) -> None:
    root = make_repo_root(tmp_path / "root")
    clean_fetch = write_fetch_json(tmp_path / "clean.json")
    dirty_fetch = write_fetch_json(tmp_path / "dirty.json", dirty=True, source="local")

    clean = generate_into(root, clean_fetch, tmp_path / "clean.json")
    dirty = generate_into(root, dirty_fetch, tmp_path / "dirty.json")

    assert clean["firmware"]["dirty"] is False
    assert clean["firmware"]["source"] == "fresh"
    assert dirty["firmware"]["dirty"] is True
    assert dirty["firmware"]["source"] == "local"


def test_c_header_carries_the_identity(tmp_path: Path) -> None:
    root = make_repo_root(tmp_path / "root")
    fetch = write_fetch_json(tmp_path / "fetch.json", dirty=True)
    header_path = tmp_path / "build-info.gen.h"
    info = generate_into(root, fetch, tmp_path / "info.json", "--header", str(header_path))

    header = header_path.read_text(encoding="utf-8")
    defines = {
        line.split(" ", 1)[1].split(" ", 1)[0]: line.split(" ", 1)[1].split(" ", 1)[1]
        for line in header.splitlines()
        if line.startswith("#define ")
    }
    assert defines["SFEMU_FIRMWARE_COMMIT"] == json.dumps(COMMIT_40)
    assert defines["SFEMU_FIRMWARE_DIRTY"] == "1"
    assert defines["SFEMU_EMULATOR_VERSION"] == json.dumps(info["emulator"]["version"])
    assert defines["SFEMU_DIGEST_CORE"] == json.dumps(info["digests"]["core"])


def test_cli_show_prints_the_identity(tmp_path: Path, capsys) -> None:
    root = make_repo_root(tmp_path / "root")
    fetch = write_fetch_json(tmp_path / "fetch.json")
    info_path = tmp_path / "info.json"
    info = generate_into(root, fetch, info_path)

    assert cli.main(["build-info", "show", str(info_path)]) == 0
    assert json.loads(capsys.readouterr().out) == info


def test_cli_validate_matches_derived_identity(tmp_path: Path) -> None:
    fixture = tmp_path / "fixture"
    head = make_fixture_repository(fixture)
    root = make_repo_root(tmp_path / "root")
    (root / "firmware.json").write_text(
        json.dumps({"repository": str(fixture), "ref": "main", "commit": head}),
        encoding="utf-8",
    )

    fetch = run_fetch(local=fixture, pin=root / "firmware.json")
    fetch_json = tmp_path / "fetch.json"
    fetch_json.write_text(json.dumps(fetch), encoding="utf-8")
    info_path = tmp_path / "info.json"
    generate_into(root, fetch_json, info_path)

    assert cli.main(validate_args(info_path, root, fixture)) == 0


def test_cli_validate_detects_tampering(tmp_path: Path, capsys) -> None:
    fixture = tmp_path / "fixture"
    head = make_fixture_repository(fixture)
    root = make_repo_root(tmp_path / "root")
    (root / "firmware.json").write_text(
        json.dumps({"repository": str(fixture), "ref": "main", "commit": head}),
        encoding="utf-8",
    )
    fetch = run_fetch(local=fixture, pin=root / "firmware.json")
    fetch_json = tmp_path / "fetch.json"
    fetch_json.write_text(json.dumps(fetch), encoding="utf-8")
    info_path = tmp_path / "info.json"
    info = generate_into(root, fetch_json, info_path)
    info["firmware"]["commit"] = "b" * 40
    info_path.write_text(json.dumps(info), encoding="utf-8")

    assert cli.main(validate_args(info_path, root, fixture)) == 1
    assert "firmware.commit" in capsys.readouterr().err


def test_cli_validate_reports_undeducible_identity(tmp_path: Path, capsys) -> None:
    bare = tmp_path / "bare"
    bare.mkdir()
    structurally_valid = {
        "schema": 1,
        "emulator": {"name": "split_flap_emulator", "version": "0.0.0"},
        "firmware": {
            "source": "local",
            "repository": "r",
            "ref": "main",
            "commit": COMMIT_40,
            "dirty": False,
        },
        "build": {"defines": {}, "compiler": "gcc"},
        "digests": {"algorithm": "sha256", "shims": EMPTY_DIGEST, "core": EMPTY_DIGEST},
    }
    info_path = tmp_path / "info.json"
    info_path.write_text(json.dumps(structurally_valid), encoding="utf-8")

    argv = ["build-info", "validate", str(info_path), "--repo-root", str(bare)]
    assert cli.main(argv) == 3
    assert "cannot derive" in capsys.readouterr().err

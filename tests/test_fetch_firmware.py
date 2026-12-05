"""Tests for the firmware fetch script, driven against a local fixture repository."""

from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
SCRIPT = REPO_ROOT / "tools" / "fetch_firmware.py"

FIRST_TEXT = "first\n"
SECOND_TEXT = "second\n"


def run_git(*args: str, cwd: Path) -> None:
    """Run a git command in the fixture, raising on failure."""
    subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True)


def commit_env() -> list[str]:
    """Commit identity passed inline so tests never touch global git config."""
    return ["-c", "user.name=Fetch Fixture", "-c", "user.email=fixture@example.invalid"]


def make_fixture_repository(path: Path) -> str:
    """Create a two-commit git repository on ``main``; return its HEAD sha."""
    path.mkdir(parents=True)
    run_git("init", "--quiet", "--initial-branch=main", cwd=path)
    # A line-ending-neutral fixture keeps the dirty-state tests about content,
    # not about the host's autocrlf behaviour.
    run_git("config", "core.autocrlf", "false", cwd=path)
    readme = path / "README.md"
    readme.write_text(FIRST_TEXT, encoding="utf-8")
    run_git("add", "README.md", cwd=path)
    run_git(*commit_env(), "commit", "--quiet", "-m", "first", cwd=path)
    readme.write_text(SECOND_TEXT, encoding="utf-8")
    run_git("add", "README.md", cwd=path)
    run_git(*commit_env(), "commit", "--quiet", "-m", "second", cwd=path)
    head = subprocess.run(
        ["git", "rev-parse", "HEAD"],
        cwd=path,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    assert len(head) == 40
    return head


def write_pin(path: Path, repository: str, ref: str, commit: str) -> Path:
    """Write a firmware.json-shaped pin file; return the path."""
    pin = {"repository": repository, "ref": ref, "commit": commit}
    path.write_text(json.dumps(pin), encoding="utf-8")
    return path


def run_tool(*args: str, expect_exit: int = 0) -> subprocess.CompletedProcess[str]:
    """Run fetch_firmware.py with the given arguments."""
    proc = subprocess.run(
        [sys.executable, str(SCRIPT), *args],
        capture_output=True,
        text=True,
    )
    assert proc.returncode == expect_exit, (
        f"exit {proc.returncode} (wanted {expect_exit})\n"
        f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
    )
    return proc


def run_tool_result(*args: str, expect_exit: int = 0) -> dict:
    """Run the tool and parse its trailing stdout as JSON."""
    proc = run_tool(*args, expect_exit=expect_exit)
    return json.loads(proc.stdout)


def worktree_files(path: Path) -> dict[str, str]:
    """Every file's relative path (posix) and sha256, .git excluded."""
    files: dict[str, str] = {}
    for entry in sorted(path.rglob("*")):
        if ".git" in entry.parts or entry.is_dir():
            continue
        relative = entry.relative_to(path).as_posix()
        files[relative] = hashlib.sha256(entry.read_bytes()).hexdigest()
    return files


def test_pinned_fetch_yields_identical_tree_twice(tmp_path: Path) -> None:
    """Two fresh fetches, and a cache reuse, all produce the same firmware tree."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", str(repo), "main", head)

    cache_one = tmp_path / "cache-one"
    first = run_tool_result("--pin", str(pin), "--cache-dir", str(cache_one))
    assert first["source"] == "fresh"
    assert first["commit"] == head
    assert first["dirty"] is False
    tree_one = worktree_files(cache_one)
    assert "README.md" in tree_one

    cache_two = tmp_path / "cache-two"
    second = run_tool_result("--pin", str(pin), "--cache-dir", str(cache_two))
    assert second["source"] == "fresh"
    assert worktree_files(cache_two) == tree_one

    again = run_tool_result("--pin", str(pin), "--cache-dir", str(cache_one))
    assert again["source"] == "cache"
    assert worktree_files(cache_one) == tree_one


def test_cache_hit_avoids_the_remote(tmp_path: Path) -> None:
    """Once cached, the commit verifies offline, even against a bogus remote."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", str(repo), "main", head)
    cache = tmp_path / "cache"
    run_tool("--pin", str(pin), "--cache-dir", str(cache))

    offline_pin = write_pin(
        tmp_path / "firmware.json", "https://unreachable.invalid/repo.git", "main", head
    )
    result = run_tool_result("--pin", str(offline_pin), "--cache-dir", str(cache))
    assert result["source"] == "cache"
    assert result["commit"] == head


def test_local_checkout_reports_dirty_state(tmp_path: Path) -> None:
    """--local describes the checkout as it is: branch, commit, and dirt."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    write_pin(tmp_path / "firmware.json", str(repo), "main", head)

    clean = run_tool_result("--local", str(repo))
    assert clean["source"] == "local"
    assert clean["ref"] == "main"
    assert clean["commit"] == head
    assert clean["dirty"] is False

    readme = repo / "README.md"
    readme.write_text(FIRST_TEXT + "uncommitted\n", encoding="utf-8")
    dirty = run_tool_result("--local", str(repo))
    assert dirty["dirty"] is True
    assert dirty["commit"] == head

    readme.write_text(SECOND_TEXT, encoding="utf-8")
    restored = run_tool_result("--local", str(repo))
    assert restored["dirty"] is False


def test_wrong_commit_fails_with_pin_error(tmp_path: Path) -> None:
    """A commit the ref cannot supply is a pin error, reported non-zero."""
    repo = tmp_path / "fixture"
    make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", str(repo), "main", "0" * 40)
    cache = tmp_path / "cache"

    proc = run_tool("--pin", str(pin), "--cache-dir", str(cache), expect_exit=2)
    assert "pinned commit" in proc.stderr


def test_pin_validation_rejects_option_shaped_refs(tmp_path: Path) -> None:
    """A ref that git would read as a fetch option is a pin error, refused
    before any git call runs."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", str(repo), "--upload-pack=touch pwned", head)
    proc = run_tool("--pin", str(pin), expect_exit=2)
    assert "plain git ref name" in proc.stderr


def test_pin_validation_rejects_helper_urls(tmp_path: Path) -> None:
    """ext:: and friends never reach git's remote handling."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", "ext::sh -c 'touch pwned'", "main", head)
    proc = run_tool("--pin", str(pin), expect_exit=2)
    assert "helper-shaped" in proc.stderr


def test_pin_validation_rejects_unknown_schemes(tmp_path: Path) -> None:
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", "weird://host/repo", "main", head)
    proc = run_tool("--pin", str(pin), expect_exit=2)
    assert "URL scheme" in proc.stderr


def test_local_requires_a_git_checkout(tmp_path: Path) -> None:
    """A bare directory has no recordable identity, so --local refuses it."""
    empty = tmp_path / "not-a-repo"
    empty.mkdir()
    proc = run_tool("--local", str(empty), expect_exit=2)
    assert "git checkout" in proc.stderr


def test_validates_pin_format(tmp_path: Path) -> None:
    """A truncated commit hash is rejected before any fetch is attempted."""
    repo = tmp_path / "fixture"
    head = make_fixture_repository(repo)
    pin = write_pin(tmp_path / "firmware.json", str(repo), "main", head[:8])
    proc = run_tool("--pin", str(pin), expect_exit=2)
    assert "hex" in proc.stderr

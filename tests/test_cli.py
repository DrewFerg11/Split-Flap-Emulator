"""Smoke test for the package and its command-line entry point."""

from __future__ import annotations

import pytest

from split_flap_emulator import cli


def test_version_flag_prints_a_version(capsys: pytest.CaptureFixture[str]) -> None:
    """``sfemu --version`` prints ``sfemu <version>`` and exits cleanly."""
    with pytest.raises(SystemExit) as raised:
        cli.main(["--version"])

    assert raised.value.code == 0
    printed = capsys.readouterr().out.strip()
    assert printed.startswith("sfemu ")

    # setuptools-scm produces versions like "0.1.dev1+g1234abc"; a checkout
    # without git metadata falls back to 0.0.0. Either way the first
    # component is numeric.
    version = printed.removeprefix("sfemu ").strip()
    assert version.split(".")[0].isdigit()

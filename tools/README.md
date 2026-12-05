# tools

Build helper and verifier scripts:

- `dev.sh` / `dev.ps1` — run any command in the development container with the
  repository mounted at `/workspace` (`docs/development.md` documents setup
  and the one-command smoke test).
- `dev-smoke.sh` — builds the smoke C target and runs the Python test suite,
  all inside the container.
- `toolchain-smoke/` — the hello-world C target the smoke script builds; it
  stands in until the real C core arrives (implementation plan P2).
- `fetch_firmware.py` — fetches exactly the commit pinned in `firmware.json`
  into the cache, or records a `--local` checkout with its dirty state, and
  prints the resolved source as JSON for build identity (plan P1.3).
- `build_info.py` — generates `build-info.json` and the embeddable C header
  from a fetch record, build defines, the compiler string, and digests of the
  shims and C core trees, so a native binary and a run report can state and
  cross-check what built them (plan P1.4).


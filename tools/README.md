# tools

Build helper and verifier scripts:

- `dev.sh` / `dev.ps1` — run any command in the development container with the
  repository mounted at `/workspace` (`docs/development.md` documents setup
  and the one-command smoke test).
- `dev-smoke.sh` — builds the smoke C target and runs the Python test suite,
  all inside the container.
- `toolchain-smoke/` — the hello-world C target the smoke script builds; it
  stands in until the real C core arrives (implementation plan P2).

The firmware fetch script arrives with the implementation plan
(`docs/implementation-plan.md`), phase P1.3.

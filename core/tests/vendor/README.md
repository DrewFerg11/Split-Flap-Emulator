# Vendored third-party files

This directory holds third-party code the C test harness uses, kept in tree so
builds are self-contained and reproducible. Nothing else is vendored by the
main build.

| File | Upstream | Pinned at | sha256 |
|---|---|---|---|
| `acutest.h` | https://github.com/mity/acutest (`include/acutest.h`) | commit `31751b4089c93b46a9fd8a8183a695f772de66de` (master) | `dd7be5716a7811ae2d967c0e6e660393291583ba3e1712d4083570337ab3f619` |
| `LICENSE.md` | https://github.com/mity/acutest (`LICENSE.md`) | same commit | `827839b47b4fe6b9675f15939c85cd56be5ec1c37910bd1bd0ed4d7cbce42002` |

Licence: MIT (see `LICENSE.md`). The project header inside `acutest.h`
identifies itself as "Acutest -- Another C/C++ Unit Test facility".

To refresh a vendored file: download from the pinned upstream commit, update
this table (commit and sha256), and keep the diff reviewable.

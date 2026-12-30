# Vendored: `R3DIANCE/blood-physics` (`v0.4.1`)

- **Upstream repository:** <https://github.com/R3DIANCE/blood-physics>
- **Upstream tag / commit:** `v0.4.1` (`bfb2cde15dea46cf0aa0ef0c06cd62fe408e6d5b`)
- **License:** MIT (`LICENSE` + `THIRD_PARTY.md` — Erin Catto's Box3D / Box2D MIT + Cephes notice)
- **Subset vendored:** `core/` (`physics`) and `physics3/` (`physics3`) only (`592 KB`). Excluded `physics2`, `threads2`, `threads3`, `bench`, `examples`.
- **Why vendored:** Upstream `v0.4.1` pins `toolchain: "0.0.23"` in its `workspace.blood`, which Blood `0.0.27` rejects as a remote dependency pin (`< 0.0.26`). Tested cleanly on `Blood 0.0.27` with zero source edits (`121/121` debug, `67/67` `physics3` `--release`).
- **Local manifest tweaks (if any):** Path/batch adjustments only so it resolves cleanly inside Rome's `Blood 0.0.27` workspace.

---
name: rome-engine
description: >-
  Guides architecture, implementation, code review, and performance verification
  for the Rome game engine in Blood 0.0.26. Use whenever designing, writing,
  benchmarking, reviewing, or planning any package inside the Rome workspace
  (pkg/*, tools/*, or apps/*).
---

# Rome Engine Skill (Hardware Purity #1 → Transparent Surface #2 → Zero Editor #3)

Use this runbook for every design, code change, review, and benchmark in the `Rome` workspace.
Before starting **any** next step, always run [`rome-step-gate`](../rome-step-gate/SKILL.md) first.

## Priority Order (Non-Negotiable)

1. **Hardware-Absolute Purity (`pkg/*`):** Account for every byte, cache line, register width, branch, allocation, and copy. Never split trivial work ("6 potatoes") across threads. Never put editor features, agent bridges, screenshots, or third-party tooling inside `pkg/*`.
2. **Transparent Hardware Surface (Mount Any Tool in `tools/*`, Drop 100% on Ship):** Every `pkg/*` package exposes clean, zero-idle-cost read-only & raw-state observation surfaces (`slots_view`, `chunks_view`, `DirtyBits`, `InputLog`, `WorldHasher`, `PerfProbe`, `pick_at`, `FrameStats`, `PickRequest`) so **any** dev or third-party tool (`tools/agent`, external capture, profilers, telemetry exporters) can mount cleanly on top in dev builds (`apps/demo_dev`) and be 100% removed in shipping builds (`apps/demo`) without touching a byte of `pkg/*`.
3. **Zero Editor (No Visual Editor AND No Hidden RPC Editor):** There is **no editor**, no inspector panels, no gizmos, no live scene-mutation RPCs (`patch`/`undo`), and no PNG/screenshot capture inside the engine. Single source of truth stays in source code/data.

## The Seven Iron Laws

1. **Every byte has an address, owner, lifetime, and budget.** No `str`, `Vec<str>`, `JSON`, or `f64` inside hot tables. Pack cold strings in `tools/*` only with explicit reclamation (`clear` / `prune_dead`). Pre-allocate capacity; zero allocations inside `tick`. Store render-interpolation history (`prev_x`, `prev_y`) **inside the hot SoA table** (initialized `prev = curr` on `spawn` and shifted by `±sector_size` on `sector.Pos2D` crossing so `swap_remove` never teleports); reserve `DoubleBuffer<T>` only for fixed-index non-swap-removed ping-pong buffers.
2. **Zero work without a live consumer.** Never build speculative AAA systems (`pkg/assets` disk streaming for fake assets, `GPU compute culling`, `GPU ID-buffer`, audio threads, or unbenchmarked 3D renderers) before a real game/consumer demands them. Diffs, `world_hash`, and picking run strictly on demand (`0 ns` when idle).
3. **Strict 3-Layer Split (`pkg/` vs `tools/` vs `apps/`) & Frozen Core.**
   - *Engine (`pkg/*` — ships with the game):* `pkg/core` (`rome.core`, `caps: []`), `pkg/sim` (`rome.sim`, `caps: []`, zero `Tasks`), `pkg/host` (`rome.host`, sole `allow_ffi: true`). **NEVER depends on `tools/*`!**
   - *Optional Dev & Third-Party Tools (`tools/*` — dropped 100% on ship):* `tools/agent` (`rome.agent`, `caps: []`, read-only telemetry, cold plane, `@deriver ComponentSchema`, binary `SnapshotBuf`, `O(changed)` SIMD `diff`, pure geometric `PickFeedbackEvent`, two-level `verify`, thin `stdio` JSON-RPC) plus any future third-party tools.
   - *Apps (`apps/*`):* `apps/demo_game` (pure logic, `pkg/core` + `pkg/sim` only), `apps/demo` (shipping binary: `demo_game` + `pkg/host`, **ZERO `tools/*`**), `apps/demo_dev` (dev binary: `demo_game` + `pkg/host` + `tools/agent`).
4. **Shortest data path (no detours).** Hash and pack raw IEEE-754/integer bits directly (`std.f32.to_bits` / `std.bytes.Reader`). Inline coordinates (`Entry2D`/`Entry3D`) inside CSR spatial indices. `JSON` exists **only** at the outer `stdio` edge in `tools/agent`.
5. **Compiler-enforced boundaries.** Pure packages (`core`, `sim`, `agent`, `demo_game`) declare `caps: []` explicitly (`pkg/core/parallel.blood` uses per-function `needs { std.tasks.Tasks }`). Confine `allow_ffi: true` solely to `pkg/host`. `pkg/*` and `apps/demo` must **never** depend on `tools/*` (verified via `blood map --deps`). Validate hot paths with `@budget(max_heap_allocs: 0, max_buffer_copies: 0)` and `std.perf.*`.
6. **Measured truth only.** Never claim performance or parity without running `blood bench`, `blood profile <fn> --prove`, and `blood profile <entry> --static`, and checking real numbers. State unbuilt/unbenchmarked targets honestly (e.g. 3D spatial modules are unit-tested only until benchmarked).
7. **Blood-native layout and primitives (`Blood 0.0.26`).** Dot-namespaced packages (`rome.core`, `rome.sim`, `rome.host`, `rome.agent`), `pkg/` + `tools/` + `apps/` layout. Leverage Blood `0.0.26` strengths: compile-time `[access]` disjointness, `@derive(std.SoA)`, custom `@deriver` via `std.meta` (including cross-package 1-field proxy reflection), `std.simd.f32x8` + `u64x4`/`u32x16`, `std.json.Cursor`, `std.sys.Stdio.Capture`, `math.DVec2/3`, `gpu.LruIndex`, `Ffi.linux.c_sources`, and `@ptr` zero-copy slices.

## Verified Architecture Rules (`Blood 0.0.26`)

- **Static Plugins (No `dyn`, No `TypeId`, No Bevy Runtime Scheduler):** Compose features as `State struct` + pure functions checked by Blood `[access]` at compile time (`0 ns`). Cross-package tools reflect game structs read-only via 1-field `@derive(rome.agent.ComponentSchema)` proxies without adding any `game -> tool` dependency.
- **Open-World Two-Tier Spatial (`pkg/sim`, `caps: []`, zero `Tasks`):** `sector` (`i32` + local `f32` + `Floating Origin` + `Lod`) + unbounded `HashGrid` (inline `Entry`, stack `[u64; 16]` bucket dedup) + 2-level `Flat-Array BVH` (`TLAS/BLAS`, Morton Radix Sort `0 allocs`, `79.4 ns` 2 km ray pick, `18.2 µs` frustum cull).
- **Conditional Parallelism (`pkg/core/parallel.blood`, `~60` lines, `caps: []`):** `DEFAULT_MIN_WORK = 65536` ("no 6 potatoes" — `3.55×` faster than naive parallelization on `25k` AVX2 cold frames), dynamic work-stealing `batch = 1` (`2.49×` faster than coarse on imbalanced cities, `8.99×` on `16T`), direct closure forwarding to `std.tasks.par_for_chunks_mut`, per-chunk `TableChunk.scratch_u64`/`scratch_f32` folded in `0..num_chunks` order (`100%` bit-identical `Fixed`-timestep & `InputLog` replay, `worker_leaks = 0`).
- **SIMD & Loop-Proof Rules:** Upfront column guards + `while i + 8u64 <= n` + `f32x8.fma` + scalar `std.f32.fma` tail (no dummy padding rows); exclusive ranges `a..b.wrapping_add(1u64)` instead of `a..=b`; separate multi-grid query passes; never pass two `mut` fields of one `SoAView` in one call.
- **Display Host (`pkg/host`, Phase 4):** Thin C ABI `rome_gfx` shim over `Vulkan + GLFW` (`Ffi.linux.c_sources`, `render_finished[image_index]`, selectable `PresentMode`, optional `ROME_VK_VALIDATION=1`). For open-world rendering (`apps/demo`), run simulation on `Fixed` timestep, store `prev_x, prev_y` **inside the `SoA` table** (initialized `prev = curr` on `spawn` and shifted by `±sector_size` on `sector.Pos2D` crossing so `swap_remove` never teleports!), and pack visible instances (`Frustum Cull` + `Floating Origin` + `lerp`) into one contiguous `visible_instances` staging buffer uploaded via `@ptr` to `VkBuffer`. In `apps/demo_dev`, run `stdio` on a non-blocking background `std.sync.Channel` worker so the main window thread never blocks.

## Blood 0.0.26 Reference

Read [blood_0_0_26_cheatsheet.md](./references/blood_0_0_26_cheatsheet.md) before writing or modifying `.blood` files, SIMD loops, `package.blood` manifests, or benchmarks.

## Mandatory Workflow per Change

0. **Step gate:** Run [`rome-step-gate`](../rome-step-gate/SKILL.md) and obtain explicit user confirmation before executing the step.
1. **Scope & Layer check:** Confirm the change belongs in the right layer (`pkg/` shipping engine vs `tools/` removable dev/3rd-party tools vs `apps/`), never leaks `tools/*` into `pkg/*` or `apps/demo`, and keeps `pkg/*` transparent to external tools.
2. **Pre-write audit:** Reject editor UI, live RPC `patch`/`undo`, engine-side screenshots/PNGs, Bevy runtime schedulers, `dyn`/`TypeId`, speculative systems with no live consumer, `str`/`JSON`/`f64` in hot tables, inclusive `a..=b` traps in hot loops, or parallelizing trivial `< 50 µs` tasks.
3. **Verify before claiming done:**
   ```sh
   blood check --all-errors
   blood lint
   blood map --deps
   blood test --show-output
   blood test --release --show-output
   ```
   For hot-path changes, also run (`--prove` and `--static` separately):
   ```sh
   blood bench -k <pattern> --save <tag>
   blood profile <leaf_fn> --prove
   blood profile <entry> --static --fn <leaf_fn>
   ```
4. **Honest reporting:** Report exact measured `ns/entity`, `instr/iter`, `heap_allocs`, `buffer_copies`, BIR proof rate, remaining traps/spills, hardware/scenario, and unverified assumptions. End every phase with an honest phase report covering constraints, design capability, feasibility, and alternatives.

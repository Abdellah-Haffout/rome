---
name: rome-engine
description: >-
  Guides architecture, implementation, code review, and performance verification
  for the Rome game engine in Blood 0.0.27. Use whenever designing, writing,
  benchmarking, reviewing, or planning any package inside the Rome workspace
  (pkg/*, tools/*, or apps/*).
---

# Rome Engine Skill (Hardware Purity #1 → Removable Dev Plugins #2 → Agent-First Autonomous Dev #3)

Use this runbook for every design, code change, review, and benchmark in the `Rome` workspace.
Before starting **any** next step, always run [`rome-step-gate`](../rome-step-gate/SKILL.md) first.

## Priority Order (Non-Negotiable)

1. **Hardware-Absolute Purity (`pkg/*`):** Account for every byte, cache line, register width, branch, allocation, and copy. Never split trivial work ("6 potatoes") across threads. Never put editor features, agent bridges, PNG encoders, or dev tooling inside `pkg/*`. (`pkg/host` may expose pure hardware `Windowed` AND `Offscreen` Vulkan targets with raw on-demand `RGBA8` readback at `0 ns` idle cost, with zero `tools/*` deps and zero PNG/JSON code.)
2. **Real Removable Dev Plugins (`tools/*` — Drop 100% on Ship):** Every `pkg/*` package exposes clean, zero-idle-cost raw observation & hardware surfaces (`slots_view`, `chunks_view`, `DirtyBits`, `InputLog`, `WorldHasher`, `PerfProbe`, `pick_at`, `PollState`, `Offscreen` RGBA8 readback) so real dev plugins (`tools/agent` and future `tools/*` plugins like `tools/mcp`: visual testing `frame_pixel_stats` + pure-Blood `PNG` + `DebugOverlay`, `VirtualInput` mouse/key simulation via `InputLog`, in-session benchmarks, semantic inspection/verify) mount cleanly inside dev apps (`apps/*/dev`) and disappear **100%** the instant the plugin dependency is removed in shipping apps (`apps/demo/ship`, `apps/mini/ship`) without touching a byte of `pkg/*`.
3. **Agent-First Autonomous Dev (Zero Human Editor, Zero Live Field `patch`, Zero Window Restrictions):** There is **no human visual editor** and **no live field-patching RPC (`patch`/`undo`)** — single source of truth remains in source code/data (`~1.5s` Blood rebuild). During development, the agent has full authority to drive and test the live game autonomously **without OS window restrictions** (`Headless Offscreen Vulkan` + `stdio` JSON-RPC: simulated mouse/keys via `InputLog`, camera/time control, direct dev/bench commands, `DebugOverlay`, `frame_pixel_stats`, and on-demand `PNG` visual verification), while shipping binaries keep the real `GLFW + Vulkan` window for players (guarded by live window smoke tests).

## The Seven Iron Laws

1. **Every byte has an address, owner, lifetime, and budget.** No `str`, `Vec<str>`, `JSON`, or `f64` inside hot tables. Pack cold strings in `tools/*` only with explicit reclamation (`clear` / `prune_dead`). Pre-allocate capacity; zero allocations inside `tick`. Store render-interpolation history (`prev_x`, `prev_y`) **inside the hot SoA table** (initialized `prev = curr` on `spawn` and shifted by `±sector_size` on `sector.Pos2D` crossing so `swap_remove` never teleports); reserve `DoubleBuffer<T>` only for fixed-index non-swap-removed ping-pong buffers.
2. **Purposeful bytes & shortest memory path ("live consumer" metaphor).** This rule does **not** forbid building foundational engine subsystems before a game exists; it means **every byte stored or computed must have a clear purpose, travel the shortest layout/path in memory, and be consumed with minimum effort** (zero dead fields, zero redundant intermediate copies, zero speculative indirection, zero work when idle). Diffs, `world_hash`, and picking run strictly on demand (`0 ns` when idle).
3. **Strict 3-Layer Split (`pkg/` vs `tools/` vs `apps/`) & Stable Core.**
   - *Stable Core* means do not churn `pkg/core`/`pkg/sim` without an architectural, correctness, or measured reason — not a ban on clean expansion.
   - *Engine (`pkg/*` — ships with the game):* `pkg/core` (`rome.core`, `caps: []`), `pkg/sim` (`rome.sim`, `caps: []`, zero `Tasks`), `pkg/host` (`rome.host`, sole `allow_ffi: true`, pure hardware bridge — no game logic/shaders, open to clean generic GPU primitives like textures/samplers/render targets), `pkg/render2d` (`rome.render2d`, `caps: []`). **NEVER depends on `tools/*`!**
   - *Optional Dev & Third-Party Plugins (`tools/*` — dropped 100% when unplugged on ship):* `tools/agent` (`rome.agent`, `caps: []` — cold plane, `@deriver ComponentSchema`, binary `SnapshotBuf`, `O(changed)` SIMD `diff`, geometric `PickFeedbackEvent`, two-level `verify`, `frame_pixel_stats` + pure-Blood `PNG` encoder, `VirtualInput` mouse/key simulation, `DebugOverlay` helpers, thin `stdio` JSON-RPC) plus any future dev/bench/visual plugins.
   - *Apps (`apps/*`):* per-game `{core, ship, dev}` layout (`apps/demo/{core,ship,dev}`, `apps/mini/{core,ship,dev}`) — `core` is pure `caps: []` game logic, `ship` links `pkg/*` only (**ZERO `tools/*`**), and `dev` mounts `tools/agent` Static Plugins.
4. **Shortest data path (no detours).** Hash and pack raw IEEE-754/integer bits directly (`std.f32.to_bits` / `std.bytes.Reader`). Inline coordinates (`Entry2D`/`Entry3D`) inside CSR spatial indices. `JSON` exists **only** at the outer `stdio` edge in `tools/agent`.
5. **Compiler-enforced boundaries.** Pure packages (`core`, `sim`, `agent`, `demo/core`, `mini/core`) declare `caps: []` explicitly (`pkg/core/execution/parallel.blood` uses per-function `needs { std.tasks.Tasks }`). Confine `allow_ffi: true` solely to `pkg/host`. `pkg/*` and `apps/*/ship` must **never** depend on `tools/*`, and `2d/` vs `3d/` folders stay cleanly separated with zero folder cycles (verified via `blood map --deps`). Validate hot paths with `@budget(max_heap_allocs: 0, max_buffer_copies: 0)` and `std.perf.*`.
6. **Measured truth only.** Never claim performance or parity without running `blood bench`, `blood profile <fn> --prove`, and `blood profile <entry> --static`, and checking real numbers. State unbuilt/unbenchmarked targets honestly (e.g. 3D spatial modules are unit-tested only until benchmarked).
7. **Blood-native layout and primitives (`Blood 0.0.27`).** Dot-namespaced packages (`rome.core`, `rome.sim`, `rome.host`, `rome.render2d`, `rome.agent`), `pkg/` + `tools/` + `apps/` layout. Leverage Blood `0.0.27` strengths: compile-time `[access]` disjointness, `@derive(std.SoA)`, custom `@deriver` via `std.meta` (including cross-package 1-field proxy reflection), `std.simd.f32x8` + `u64x4`/`u32x16`, `std.Box<T: ?Discard>` + `into_inner`, service-op default parameters, `std.json.Cursor`, `std.sys.Stdio.Capture`, `math.DVec2/3`, `gpu.LruIndex`, `Ffi.linux.c_sources`, and `@ptr` zero-copy slices.

## Verified Architecture Rules (`Blood 0.0.27`)

- **Static Plugins (No `dyn`, No `TypeId`, No Bevy Runtime Scheduler):** Compose features as `State struct` + pure functions checked by Blood `[access]` at compile time (`0 ns`). Cross-package tools reflect game structs read-only via 1-field `@derive(rome.agent.ComponentSchema)` proxies without adding any `game -> tool` dependency.
- **Open-World Two-Tier Spatial (`pkg/sim`, `caps: []`, zero `Tasks`):** `sector` (`i32` + local `f32` + `Floating Origin` + `Lod`) + unbounded `HashGrid` (inline `Entry`, stack `[u64; 16]` bucket dedup) + 2-level `Flat-Array BVH` (`TLAS/BLAS`, Morton Radix Sort `0 allocs`, `79.4 ns` 2 km ray pick, `18.2 µs` frustum cull).
- **Conditional Parallelism (`pkg/core/execution/parallel.blood`, `~60` lines, `caps: []`):** `DEFAULT_MIN_WORK = 65536` ("no 6 potatoes" — `3.55×` faster than naive parallelization on `25k` AVX2 cold frames), dynamic work-stealing `batch = 1` (`2.49×` faster than coarse on imbalanced cities, `8.99×` on `16T`), direct closure forwarding to `std.tasks.par_for_chunks_mut`, per-chunk `TableChunk.scratch_u64`/`scratch_f32` folded in `0..num_chunks` order (`100%` bit-identical `Fixed`-timestep & `InputLog` replay, `worker_leaks = 0`).
- **SIMD & Loop-Proof Rules:** Upfront column guards + `while i + 8u64 <= n` + `f32x8.fma` + scalar `std.f32.fma` tail (no dummy padding rows); exclusive ranges `a..b.wrapping_add(1u64)` instead of `a..=b`; separate multi-grid query passes; never pass two `mut` fields of one `SoAView` in one call.
- **Display Host (`pkg/host`, Phase 4):** Thin C ABI `rome_gfx` shim over `Vulkan` (`Ffi.linux.c_sources`, `render_finished[image_index]`, selectable `PresentMode`, optional `ROME_VK_VALIDATION=1`, raw `KEY_ESC` with no forced quit policy, refcounted `GLFW`) supporting both **Windowed** (`GLFW + VkSwapchainKHR`, for shipping games & window smoke tests) and **Headless Offscreen** (pure `Vulkan` with zero `GLFW`/display dependency, sharing the exact same `VkPipeline` + `SRGB` format + `@ptr` instance buffers, returning raw `RGBA8` bytes only on demand). In dev wrappers (`apps/*_dev`), the agent drives games headlessly over synchronous `stdio` JSON-RPC with `VirtualInput`, `frame_pixel_stats`, on-demand pure-Blood `PNG` (in `tools/agent`), `DebugOverlay`, and in-session benching. For open-world rendering, run simulation on `Fixed` timestep, store `prev_x, prev_y` **inside the `SoA` table** (initialized `prev = curr` on `spawn` and shifted by `±sector_size` on `sector.Pos2D` crossing so `swap_remove` never teleports!), and pack visible instances (`Frustum Cull` + `Floating Origin` + `lerp`) into one contiguous `visible_instances` staging buffer uploaded via `@ptr` to `VkBuffer`.

## Blood 0.0.27 Reference

Read [blood_0_0_27_cheatsheet.md](./references/blood_0_0_27_cheatsheet.md) before writing or modifying `.blood` files, SIMD loops, `package.blood` manifests, or benchmarks.

## Mandatory Workflow per Change

0. **Step gate:** Run [`rome-step-gate`](../rome-step-gate/SKILL.md) and obtain explicit user confirmation before executing the step.
1. **Scope & Layer check:** Confirm the change belongs in the right layer (`pkg/` shipping engine vs `tools/` removable dev/3rd-party tools vs `apps/`), never leaks `tools/*` into `pkg/*` or `apps/demo`, and keeps `pkg/*` transparent to external tools.
2. **Pre-write audit:** Reject human editor UI, live field-patching RPC `patch`/`undo`, PNG/agent/dev tooling inside `pkg/*`, Bevy runtime schedulers, `dyn`/`TypeId`, dead fields or redundant indirection/copies with no purpose or shortest path, `str`/`JSON`/`f64` in hot tables, inclusive `a..=b` traps in hot loops, or paying thread-sync overhead for tiny `< 50 µs` workloads ("6 potatoes"). Keep visual testing (`frame_pixel_stats`, pure-Blood `PNG`, `DebugOverlay`), `VirtualInput`, and dev bench commands strictly inside removable `tools/*` plugins + `apps/*_dev`.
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

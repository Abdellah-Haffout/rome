---
name: rome-step-gate
description: >-
  Mandatory gate before ANY next step in the Rome engine workspace. Use before
  proposing, starting, or executing a design change, ROADMAP or skill edit, new
  file, code change, refactor, dependency, benchmark change, or phase transition.
  Verifies that the step is sound, will not break later phases, and stays within
  the engine's pure-hardware, transparent-surface, zero-editor philosophy, then
  asks the user for explicit confirmation before acting.
---

# Rome Step Gate (Verify & Re-Ask Before Every Next Step)

Never rush into the next step in `Rome`. Before starting or executing any
meaningful step, run this gate, surface honest risks, and **ask the user for
explicit confirmation before acting**.

## When to Trigger

Trigger this gate **before** any of the following:
- Proposing or starting a new phase or sub-phase (`A`–`E` / `v0.2`–`v0.5`).
- Editing `ROADMAP.md`, skills, or architectural contracts.
- Creating packages, modules, traits, core data structures, or public APIs.
- Writing or refactoring code, adding dependencies, or changing benchmarks/scenarios.
- Switching strategies after a compiler, benchmark, or design surprise.

*Skip only for purely read-only inspection or answering a direct question with no edits or step execution.*

## The Four Mandatory Checks

Evaluate every proposed step against all four checks honestly (read `ROADMAP.md`
and `../rome-engine/SKILL.md` whenever in doubt):

1. **Is this step actually sound and timely? (صلاحية الخطوة وتوقيتها)**
   - Does it belong to the active phase in `ROADMAP.md`?
   - Does every byte stored or computed have a **clear purpose, the shortest memory layout/path, and minimum consumption cost** (Iron Law #2 — "live consumer" is a metaphor for zero dead bytes and zero wasted hops, NOT a requirement to wait for a game to exist before building foundational engine layers)?
   - Is it placed in the right layer (`pkg/` shipping engine vs `tools/` removable dev/3rd-party plugin vs `apps/` game)?

2. **Will it break or constrain later phases? (أثرها على المراحل اللاحقة)**
   - **3-Layer Boundary & Transparency:** `pkg/*` (`core`, `sim`, `host`) and shipping `apps/demo` MUST NEVER depend on `tools/*` (`tools/agent` or any 3rd-party plugin). At the same time, `pkg/*` MUST remain **flexible and transparent** (clean zero-idle-cost read-only views, raw input/frame/pick hooks, compile-time reflectable `pub struct`s) so ANY third-party tool can mount on top and be unplugged cleanly.
   - **Blood `0.0.27` verified realities:** no `dyn`, no `TypeId/Any`, no associated types, no generic trait methods, no capturing stored closures, no detached `@derive impl` syntax (use 1-field `@deriver` proxy structs in `tools/*` / `apps/*`), `@overflow(trap)` default, inclusive `a..=b` loop traps (use `a..b.wrapping_add(1u64)`), `f32x8` max float SIMD (`u64x4`/`u32x16` integer SIMD available), `std.Box<T: ?Discard>` + `into_inner`, service-op default params, `Ffi.linux.c_sources` & `@ptr` slices, `pkg/gpu` has `Gpu.Sim` only (no Linux Vulkan backend yet).
   - **Capability & FFI Isolation:** `caps: []` in `core`, `sim`, `agent`, `demo/core`, `mini/core`; sole `allow_ffi: true` in `pkg/host` (both `Windowed` GLFW+Swapchain and `Offscreen` pure Vulkan with zero GLFW/display dependency); `tools/*` stays pure Blood (`caps: []`, zero external PNG/C libs) and is dropped 100% on ship.
   - **Determinism & Parallelism Contract:** dynamic `rome.core.SimClock` + `InputLog`, `f32x8.fma` + `std.f32.fma` tail, conditional `rome.core.parallel` (`DEFAULT_MIN_WORK = 65536`, `batch = 1` work-stealing, `TableChunk.scratch_*` ordered fold), `Entities.restore_raw`, raw on-demand `world_hash`, two-level `verify`.

3. **Does it stay strictly within Rome's line and philosophy? (خط المحرك وفلسفته)**
   - **#1 Pure Hardware (`pkg/*`):** zero heap allocs/copies in `tick`, no `str`/`Vec<str>`/`JSON`/`f64` in hot tables, no paying thread-sync overhead for tiny `< 50 µs` workloads ("6 potatoes"), claims backed by `blood bench` + `--prove` + `--static` + `@budget`.
   - **#2 Removable Real Dev Plugins (`tools/*`):** real dev tools (visual testing `frame_pixel_stats` + pure-Blood `PNG` + `DebugOverlay`, `VirtualInput` mouse/key simulation via `InputLog`, direct dev/bench commands, semantic `inspect`/`diff`/`pick`/`verify`, planned `tools/mcp`) mount cleanly as plugins in `apps/*/dev` and are 100% removed on ship.
   - **#3 Agent-First Autonomous Dev (Zero Human Editor & Zero Engine Tool Creep):** zero human visual editor, zero live field-patching RPC (`patch`/`undo`), zero PNG/agent/dev code inside `pkg/*`, zero hardcoded game schema/tick rate in `pkg/*` (generic GPU primitives like textures/samplers/render targets remain allowed in `pkg/host`). Agent develops and verifies autonomously without window restrictions via `Headless Offscreen Vulkan` + `stdio` while live window smoke tests guard `GLFW + Swapchain`.

4. **What could go wrong, and what is still unverified? (المخاطر والافتراضات)**
   - Call out any assumption not yet proven by the compiler, test, or benchmark.
   - Note reversibility: is this cheap to undo, or does it lock in layout/APIs?
   - If any check raises a concern, **propose a concrete fix or safer alternative** instead of hiding it.

## Required Output & Confirmation Protocol

Before executing the step, present a concise gate check (in the user's language):

```text
### بوابة التحقق قبل الخطوة: <اسم الخطوة>
1. صلاحية الخطوة الآن: <تقييم مباشر>
2. عدم كسر المراحل اللاحقة: <تقييم الأثر على المراحل القادمة وشفافية التركيب>
3. الالتزام بخط المحرك وفلسفته: <النقاء العتادي / شفافية الأدوات / Zero Editor / العمومية>
4. المخاطر أو البديل الأفضل: <الافتراضات غير المقيسة أو أي تحفظ>

هل نعتمد هذه الخطوة وننفذها، أم نعدّلها أولاً؟
```

### Hard Stop Rule
- **Wait for explicit user confirmation** before writing files, creating packages, changing dependencies, or advancing to the next phase.
- Once the user confirms a specific step, execute that approved step cleanly without re-asking on every individual sub-edit inside it.
- **Re-trigger the gate immediately** if scope expands, a compiler/benchmark surprise forces a design pivot, or the approved step finishes and a new step is next.

## Forbidden Shortcuts
- Never rubber-stamp all four checks and start editing in the same turn.
- Never run this check *after* making the change.
- Never wave away downstream breakage with "we will refactor it later."
- Never silently introduce human editor concepts (`patch`/`undo`, gizmos, inspectors), engine-side dev/agent/PNG code inside `pkg/*`, Bevy-style runtime schedulers, dead bytes or redundant indirection with no clear purpose/shortest path, or unmeasured performance claims.

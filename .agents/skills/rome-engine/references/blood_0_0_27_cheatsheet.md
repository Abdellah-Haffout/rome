# Blood `0.0.27` Quick Reference for `Rome`

Verified notes from `blood guide`, official `v0.0.27` `UPGRADE.md` / `api-diff.txt`, stdlib source inspection (`std/soa.blood`, `std/slot_map.blood`, `std/bit/bitset.blood`, `std/tasks.blood`, `std/math.blood`, `std/meta.blood`), and Phase 0a–4.4 + Step 1 compiler/profiler/benchmark/FFI runs in this environment (`blood 0.0.27`, `#b574eb11`).

## Workspace & Packages

- Use `pkg/` (engine), `tools/` (optional removable dev/3rd-party tools), `apps/` (games) and dot-namespaced names (`rome.core`, `rome.sim`, `rome.host`, `rome.render2d`, `rome.agent`).
- `Workspace { toolchain: "0.0.27", members: ["pkg/*", "tools/*", "apps/**"] }`. Internal subfolders (`pkg/core/{storage,determinism,execution,tests}`, `pkg/sim/{shared,2d,3d,tests}`, `tools/agent/{semantic,interactive,tests}`) keep parent namespaces without extra manifests and keep `blood map --deps` acyclic (`0` cycles).
- `blood daemon` was removed in `0.0.26`; `blood check`, `blood test`, `blood bench`, and `blood lint` auto-sync disk directly.
- Manifest (`package.blood`): always set explicit `caps: []` on pure packages; omitting `caps` allows all host capabilities. Any root `Grant` entry in `package.blood`/`workspace.blood` now requires `source: .Blood` or `source: .Git { url, path? }` (`0.0.27`).
- Host capability set: `.Fs .Net .Process .Env .Stdio .Tty .Clock .Random .Db .Scheduler`.
- **Verified capability rule (`blood guide packages`):** `caps` limits what a package may `provide`, what its `main`s may need, and what it grants to deps — it does **not** restrict caller-passed effects (`needs { std.tasks.Tasks }`). Therefore `pkg/core/execution/parallel.blood` stays inside `rome.core` (`caps: []`) with per-function `needs { std.tasks.Tasks }`, while `main`/tests provide `std.tasks.PoolTasks` (or `Deterministic`).
- `std.perf.now_ns()` requires **no** `.Clock` capability.
- `blood build` supports 2- and 4-shard `Release` tiers (`0.0.27`), `--wasm-stack-size`, `--export-rt`, `--dev --emit dylib --state-type`, and `--emit staticlib --emit-header` (do NOT build dylib hot-reload infrastructure prematurely before real workflow need). Note: `0.0.27` bumped `CACHE_FORMAT` (`43 -> 47`), `SIG_HASH_DOMAIN` (`b2.sig.v16 -> b2.sig.v17`), BIR `WIRE_VERSION` (`32 -> 33`), and `std.hot.HOT_LEASE_UNWIND_ABI` (`1 -> 2`).

## Native Hardware Primitives & Verified Limitations (`0.0.27`)

| Primitive | Verified behavior in Blood `0.0.27` |
| :--- | :--- |
| `@derive(std.SoA)` | Generates `{T}.SoA`, `.View`, `.Ref`, `.Iter`, `with_capacity`, `len`, `push`, `pop` (returns `Option<T>`), `swap_remove` (returns `T`, raises `std.NotFound`), `clear`, `truncate`, `get_view`, `set`, `view_of`, `view_of_mut`. **Verified limits:** internal `Vec` columns are `private: true`; `view_of_mut()` slices to `min(col.len())`; **borrowing two `mut` fields of the same `view_of_mut()` struct in one call is rejected (`aliased_call_arguments`)** — keep SIMD loops operating directly on `v`. |
| Custom `@deriver` (`std.meta`) | Works outside `std` (`std.meta.Schema`, `std.meta.Builder`, `std.meta.def_info`). Detached `@derive impl` syntax is rejected by parser; reflect foreign structs with zero reverse dependency using a 1-field proxy struct (`pub row: ForeignStruct`) unwrapped via `std.meta.def_info`. In `0.0.27`, `@deriver` outputs intersect the capability ceiling of their transitive external helper cone, and `priv fn` ops require staying in the trait's home package or vouched `std`. |
| `std.Box<T: ?Discard>` (`0.0.27`) | `new`, `is_empty`, `view`, and `view_of` now accept linear types (`<T: ?Discard>`) and `std.Box.into_inner<T: ?Discard>(move b) -> T` moves the value out and frees the backing cell. |
| `std.Vec<T>` & binary packing | Has `with_capacity`, `reserve`, `truncate`, `clear`, `swap_remove` (raises `std.NotFound`), `view_of`, `slice_mut`, plus `push_u32_le`/`push_u64_le`/`extend_slice` on `Vec<u8>`. Repeat-fill constructors (`std.Vec.filled`, `std.NonEmptyVec.filled`, `std.arena.Arena.filled`, `std.buf.filled`, `std.slice.new`) now require `T: std.Clone` (`0.0.27`). `std.bytes.Writer` was dropped in `0.0.26` (use `Vec<u8>` + `std.bytes.Reader`). `std.Vec` has **no `.capacity()`** method — enforce capacity explicitly. |
| `std.SlotMap<T>` | Retires `gen` via `wrapping_add(1)` (`if gen != 0`), **but** keeps `priv values/keys/slots` closed (`2.04×` slower than direct `Entities`). ⇒ `rome.core.Entities` uses a direct `Vec<SlotEntry>`. |
| `std.BitSet` | Keeps `priv words: Vec<u64>` closed with **no `words_mut()` or chunk slicing** ⇒ `rome.core.DirtyBits` wraps `Vec<u64>` directly. |
| `std.simd.*` & `std.f32/f64` | **`f32x8` is still the widest float SIMD type** (integer `u64x2/x4/x8` and `u32x16` available, used for `70 ns` SIMD dirty bitmask diff). Plain `a + b * dt` uses two roundings (`-ffp-contract=off`), while `std.simd.f32x8.fma` and scalar `std.f32.fma` both use single-rounding hardware FMA (`vfmadd213ps`/`vfmadd213ss`). In `0.0.27`, `std.f64.{expm1, sinh, cosh, tanh}` use FMA-free table paths (`1.74×–13.27×` faster). |
| `std.tasks.par_for_chunks_mut` | Signature: `par_for_chunks_mut<T: std.Portable>(mut items: [T], chunk_len: u64, f: |u64, mut [T]| -> () from {}) needs { Tasks }`. `std.tasks.Tasks.width()` returns thread count. Qualify `rome.core.SimClock` (because `std.tasks.SimClock` also exists). In `0.0.27`, source `fork { ... }` lowers to typed `BirOp.Fork`, rejects inner stateful or cleanup-bearing `provide` layers, and detached workers reject cleanup-bearing stateless layers. |
| `std.sys.Stdio.Capture` | Built-in test layer (`feed_text`, `stdout_text`) for deterministic end-to-end `stdio` RPC testing. |
| First-party catalog (`0.0.27`, 128 pkgs) | Includes `pkg/mcp` + 8 new `pkg/mcp/*` (`client`, `testing`, `http`, `oauth`, `process`, `skills`, `events`, `tasks`), pure-Blood `pkg/text/font` (TrueType/OpenType parser), `pkg/parquet`, `pkg/image` (`crop`, `resample_region`), `pkg/color` (`ColorMatrix.to_linear_srgb`), and `pkg/audio`. `pkg/crypto`/`pkg/tls` are explicit capabilities and remain **unaudited pre-alpha**. |
| `pkg/gpu` (stdlib) | Ships `gpu.LruIndex`, `FrameRing`, `LeaseTracker`, and `layer gpu.Gpu.Sim()` **ONLY** (no native Linux Vulkan backend yet). Native rendering lives in `pkg/host` via `Ffi.linux.c_sources`. |
| `std.f32.to_bits(x)` | `@intrinsic("bitcast")` — zero-cost IEEE-754 bit extraction for binary hashing. |
| `std.perf.*` | `now_ns()`, `heap_allocs()`, `heap_bytes()`, `buffer_copies()` (`@intrinsic`), allowed with `caps: []`. |
| `@budget(...)` | `@budget(max_steps: .., max_heap_allocs: .., max_buffer_copies: ..)`. Stops inlining: put on a private test wrapper, **not** on a hot leaf. Cannot wrap functions with `needs { Tasks }` (`[contract] unsupported construct: variant_type`). |
| `@overflow(wrap)` | Wraps `+ - *` and unary `-`, masks shift counts (`MIN / -1` and `MIN % -1` still trap). Default is `@overflow(trap)`. |
| `std.sys.Fs` / I/O | `mmap_ro_os`, `mmap_ro_fd`, `Poll`, `Uring` (fall back to `Poll` when `Uring.open` returns `.None`). |

## Verified BIR Prover, Cache & SIMD Codegen Rules

- **Always guard all column lengths once before the loop** (`if v.y.len() < n || v.vx.len() < n || v.vy.len() < n { return }`) AND write the loop condition directly as **`while i + 8u64 <= n`** (NOT `i < (n & (~7u64))`).
- Use **`std.f32.fma`** inside `while i < n` scalar tail so all rows (including the `0..7` tail) are bit-identical to `f32x8.fma`.
- **Inclusive range `a..=b` trap:** `for y in y0..=y1` emits a checked `int_add` `LoopTrap` inside the loop header. Replace with **`let y_end = y1.wrapping_add(1u64); for y in y0..y_end`** + pre-loop slice narrowing `buf.slice_mut(base, end)` ⇒ **`100.0% loop-proved` and `traps=0`**.
- **CSR inline proxy rule:** Storing inline `Entry2D { x, y, loc }` (`16 B`, 4/cache line) inside CSR `entries` instead of 8 B `Location` + indirect lookup sped up `10k` queries by **`5.95×`**.
- **Dual-grid pass separation:** Querying two spatial grids in separate sequential passes instead of interleaving them cut split queries from `616 µs → 456 µs` and cut `1T` overhead in parallel loops.
- **Stack bucket dedup `[u64; 16]`:** In unbounded `HashGrid`, deduplicating cell buckets on a stack array eliminated `std.f32.floor` from the inner hit loop (`2.93×` faster on dense queries).
- **Mutable subslicing trap:** `arr[0..n]` returns an immutable slice view even on a `mut [T]` parameter; index the guarded `mut [T]` directly when writing.
- **Generic `--prove` limit:** `blood profile <generic_fn> --prove` skips open generic definitions; verify generic hot kernels via `--static` on a monomorphized benchmark entry.
- **CLI rule for `blood profile`:** `--prove` (BIR) and `--static` / `--asm` (machine code) **cannot be combined** in one command; run them separately:
  ```sh
  blood profile rome.core.my_hot_fn --prove
  blood profile rome.core.bench_entry --static --fn my_hot_fn
  blood profile rome.core.bench_entry --asm --fn my_hot_fn
  ```

## Verified FFI Rules (`pkg/host` Only, `Blood 0.0.27`)

- **`Ffi.linux.c_sources`:** `package.blood` compiles local C11 `.c` files directly inside `blood test` / `blood build` via `clang` and links system `libs: ["vulkan", "glfw"]` — zero `CMake`, zero `Cargo`, zero prebuilt `.so` in `vendor/lib`, zero `rpath` issues! (`0.0.27` also adds `Ffi.archives` for pinning per-target prebuilt native archives when ever needed.)
- **C ABI hardening (`0.0.27`):** `extern`, `@c_symbol`, and `@export` default to the item name; incoming `bool` bytes `> 1` trap across all ABIs; `std.ffi` pointer matching checks origin instead of field name; unused `std.ffi.Ctx`, `StringPool`, and `TextSpan` were removed. Non-entry `provide` of raw `extern service` must be non-`@indirect` and declared in the enclosing body's `needs`.
- **C ABI slice & string rules:**
  - Bare `str` / `view str` **cannot** cross `extern service` (`extern_signature` error). Pass `[u8]` (maps to `(const uint8_t *ptr, size_t len)` in C) or `std.ffi.CStr`.
  - Scalar `mut x: u32 / f64` out-params map to `uint32_t *` / `double *`, and `mut buf: [u8]` maps to `(uint8_t *, size_t)`.
  - `@ptr xs: [f32]` passes a raw flat `const float *` straight to C with **`0 allocs / 0 copies`** and no `std.Unsafe` block required! Keep owning buffers alive (`defer keep(v)`) if C retains pointers across calls.
  - Keep C11 surface thin and strictly inside `pkg/host` (`allow_ffi: true` forbidden everywhere else).

## Language & Generics Limits That Shape Rome's Architecture

- **Generics:** `fn f<T>(..)`, `impl<T>`, `trait<T>`, bounds `<T: Trait>` (monomorphized at compile time).
- **Service-op default parameters (`0.0.27`):** service operations can declare default parameter values directly.
- **Not supported:** `dyn` (trait objects), `TypeId`/`Any`, associated types, generic trait methods. Use `Static Plugins`, `enum`, `<T: Trait>`, role-split traits with `match table_id`, or compile-time `@deriver` (`std.meta`).
- **Compile-time `[access]` checker:** enforces disjoint `mut` places at compile time (`0 ns`). Passing two fields of the same `mut` struct (`f(mut v.x, mut v.y)`) is rejected as `aliased_call_arguments`, and mutating a `view_of_mut()` captured inside a query closure (e.g. `hash.for_each_in_radius { ... }`) is rejected as `live_view` — keep spatial query closures read-only (capture hit index and apply mutation right after the query) and pass disjoint tables/columns to helper system functions.
- **Ownership tightening (`0.0.27`):** mutated literal/constant owning locals settle as owned; implicit acquires and copies of owned `@interior_mut` (`RuntimeCell`) values are rejected (move explicitly, borrow directly, or share via `std.sync.Shared`).
- **Cross-package trait `impl` mangling quirk (verified on `0.0.26`):** Trait `impl` symbols mangle using the unqualified short struct name (`<Trait>_for_<Struct>_SoA`), so two packages in the same workspace implementing `rome.core.Columns` for two different structs with identical short names trigger `duplicate_definition`; give SoA row structs distinct names across packages (`MonolithRow`/`BoltRow` vs `ObstacleRow`/`ProjectileRow`).
- **Closures:** stored closures (`fn(T) -> R`) cannot capture; inline second-class closures (`|mut C| -> ()`) inline cleanly.
- **Discard & structural traits:** plain `<T>` on `fn`/`impl`/`trait` implicitly requires `Discard` (`?Discard` accepts linear values). `.clone()` is built in — never derive `Clone` and never `impl` `std.Clone`, `std.Copy`, or `Discard`.
- **No `as`, no arithmetic overloads, no implicit sharing:** use explicit conversions (`x.to_u64()`, `x.to_u32()`, `x.to_f32()`, `x.to_i64()`).
- **No `Vec.iter()` / `Map.iter()`:** use `for x in v`, `for_each`, `map`/`filter`/`fold`.
- **No Cargo-style `features`:** exclude dev-only deps (`tools/agent`) from shipping builds via separate thin wrapper packages (`apps/demo/ship` vs `apps/demo/dev`, `apps/mini/ship` vs `apps/mini/dev`).
- **Maps:** `std.SecureMap.new()` requires `std.sys.Random`; use deterministic `Map.new<K, V>()` inside `caps: []` packages when keys are bounded/local.
- **JSON on fixed arrays (verified on `0.0.26`):** `[u64; 8]` has no `std.Json` impl — use `Vec<u64>` on cold JSON edges (`VirtualInput`) while keeping `[u64; 8]` on hot `PollState`.

## Verified Syntax, Ownership & Lint Rules

- Comments: `//` and `///` only (no `/* */`).
- No `imports`: use full dot paths (`std.simd.f32x8.load_slice`).
- `let` is mutable by default (no `let mut`). Repeat `mut` and `move` at call sites (dot receiver `mut` is automatic).
- Function signature order: `fn f(...) -> R needs { ... } fails { ... }`.
- No `if let`: use `if x is .Some(v)` (bound `v` is an immutable copy).
- Suffix integer/float literals (`0u64`, `0u32`, `1.0f32`, `-5i8`).
- Keywords to avoid as bare names: `region`, `recur`.
- **`blood lint` rules (`0.0.27`):**
  - `unwired_export` now checks `pkg/` by default (move test-only helpers into `*_tests.blood` or mark `priv`). Naming rules on `std/`/`pkg/` require `{"lexicon": true}` and Blood-repo-only rules require `{"blood_repo": true}` in `blood-lint.json`.
  - `silent_catch`: Never swallow unknown errors with `_ => false`; match explicit variants or re-propagate with `_ => ?`.
  - `large_copy_struct`: Do not put `@derive(Copy)` on structs `> 64 B`.
  - `lex_stutter_type` / `lex_stutter_error`: Do not repeat the namespace/package name in a type/error name (`rome.host.Error`, `rome.host.Gfx`).
  - `banned_knob_name`: Never name fields or parameters `cfg`; use `config`.
  - `while_push_grow`: Always call `v.reserve(...)` before `while v.len() < need { v.push(...) }`.
  - `manual_for_else`: Use `let found = for ... { if ... { break true } } else { false }`.
- **Visibility trap (`priv fn T.f` vs `priv fn f`):** A `priv fn T.f` method is file-private only; a free `priv fn f(...)` is visible to sibling files in the same package.
- **SIMD clamp trap:** prefer `std.simd.f32x8.min(std.simd.f32x8.max(v, vlo), vhi)` inside hot loops.
- **Pop/set/swap_remove trap:** `std.Vec.pop()`, `std.Vec.swap_remove()`, `{T}.SoA.swap_remove()`, and `{T}.SoA.set()` raise `std.NotFound` (`{T}.SoA.pop()` returns `Option<T>`).
- **Benchmarks:** `pub fn bench_*(mut b: std.perf.Bencher) -> u64` must declare no `needs`, `fails`, `requires`, or type params. Mark benchmarked kernels `@inline(never)` and return a batch-count-invariant checksum wrapped in `std.u64.black_box`.

# Rome

[العربية (Arabic)](./README.ar.md)

An open-world game engine written in **[Blood `0.0.27`](https://github.com/anomalyco/blood)** with a thin hardware bridge over **`Vulkan 1.3 Dynamic Rendering` + `GLFW`**.

![Rome Stress — 4,096 bouncing entities rendered via Offscreen Vulkan 1.3](./docs/stress.png)

`Rome` is built around three principles:
1. **Hardware purity first (`pkg/*`):** contiguous `SoA` layouts, zero allocations/copies on hot paths (`@budget(max_heap_allocs: 0, max_buffer_copies: 0)`), deterministic conditional parallelism, and a pure `Vulkan 1.3` bridge free of game logic or renderers.
2. **Removable real dev plugins (`tools/*`):** `Static Plugins` mounted in dev wrappers (`apps/*/dev`) that disappear **100%** from shipping binaries (`apps/*/ship`).
3. **Autonomous agent-first development without OS window limits:** semantic inspection (`ComponentSchema`, `diff`, `verify`), real GPU visual capture (`Offscreen Vulkan` + `PixelStats` + pure-Blood `PNG`), and simulated input (`VirtualInput` via `InputLog`) with zero `DISPLAY`/`WAYLAND_DISPLAY` — no human visual editor and no live field-patching RPC.

---

## Architecture and Layout

```mermaid
flowchart TB
    subgraph Apps["apps/* — Games & Dev Wrappers"]
        Demo["demo/{core,ship,dev} (164k Open World)"]
        Mini["mini/{core,ship,dev} (Playable Mini-Game)"]
        Stress["stress/{core,ship} (Wall-Bounce Stress)"]
    end

    subgraph Tools["tools/* — Optional Dev Plugins (Dropped 100% on Ship)"]
        Agent["tools/agent (rome.agent, caps: [] — image.png_encode + image.diff)"]
        Mcp["tools/mcp (rome.mcp, caps: [.Stdio] — official mcp + mcp.stdio)"]
    end

    subgraph Engine["pkg/* — Pure Engine"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — strict 2d/ vs 3d/ split"]
        Host["pkg/host (rome.host — sole ffi: Vulkan 1.3 + GLFW)"]
        R2D["pkg/render2d (rome.render2d, caps: [] — over generic RHI)"]
    end

    Demo --> Core
    Demo --> Sim
    Demo --> R2D
    Demo --> Agent
    Demo --> Mcp
    Mini --> Core
    Mini --> Sim
    Mini --> R2D
    Mini --> Agent
    Mini --> Mcp
    Mcp --> Agent
    Stress --> Core
    Stress --> R2D
    Agent --> Core
    R2D --> Host
    Sim --> Core
```

```text
rome/
├── workspace.blood              # members: ["pkg/*", "tools/*", "apps/**"]
├── ROADMAP.md                   # Detailed roadmap, invariants, and phase log
├── README.md                    # Official README (English)
├── README.ar.md                 # Arabic translation
├── pkg/
│   ├── core/                    # rome.core (caps: []) — storage/ · determinism/ · execution/ · tests/
│   ├── sim/                     # rome.sim  (caps: []) — shared/ · 2d/ · 3d/ · tests/
│   ├── host/                    # rome.host (sole ffi) — platform/ · rhi/ · c/ · tests/
│   └── render2d/                # rome.render2d (caps: []) — CircleRenderer2D · shaders2d.blood · shaders/2d/
├── tools/
│   ├── agent/                   # rome.agent (caps: []) — semantic/ · interactive/ · tests/ (uses official `image`)
│   └── mcp/                     # rome.mcp (caps: [.Stdio]) — official `mcp` + `mcp.stdio` server adapter
└── apps/
    ├── demo/                    # {core/, ship/, dev/} — 16 km × 16 km open world (164,000 entities)
    ├── mini/                    # {core/, ship/, dev/} — sector-streaming playable mini-game
    └── stress/                  # {core/, ship/} — dynamic-capacity wall-bounce stress app
```

> Arrows mean "depends on." `blood map --deps` enforces **0 dependency cycles**, zero dependencies from `pkg/*` or `apps/*/ship` to `tools/*`, and clean separation between `2d/` and `3d/` in `pkg/sim`.

---

## Core Invariants (`pkg/host` Pure Bridge Contract)

- **Coordinate system and single Y-flip:** `Right-Handed, +Y Up, -Z Forward` (matching `glTF`). `Y` is flipped once in the projection matrix (`P[1][1] = -P[1][1]`) with a positive viewport height and `CCW` front faces (`front_face` configurable in `PipelineConfig`).
- **Depth for `3D` (`Reverse-Z`):** `D32_SFLOAT`, clear depth `0.0`, `GreaterOrEqual` compare (`depth_compare` configurable in `PipelineConfig`).
- **Strict bridge boundary:** `pkg/host` contains no `2D/3D` renderers, no embedded shaders, no simulation `FrameStats`, and no hardcoded game key masks (`KEY_W..MINUS`). Input is exposed purely as `key_words: [u64; 8]` (`512` raw keys) + `mouse_dx/dy` + `set_cursor_locked(bool)`.
- **`Vulkan 1.3` safety:**
  - `depth_images[2]` and `off_images[2]` are double-buffered per `ROME_MAX_FRAMES_IN_FLIGHT = 2` (eliminating `WAW` hazards).
  - Automatic `vkCmdPipelineBarrier` on color/depth when multiple `begin_pass` calls run inside one frame.
  - Epoch-tracked `Deferred Free` queue for buffer/pipeline destruction instead of `vkDeviceWaitIdle` during gameplay.
  - `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT` enabled automatically under `ROME_VK_VALIDATION=1`.
- **Memory layout:** `Blood ↔ GLSL` structs are aligned to multiples of `16 B` and avoid `vec3` in `std430`.

---

## Measured Benchmarks (`--release`, `RX 9060 XT` + `16T`, `Blood 0.0.27`)

| Benchmark | Measured |
| :--- | :--- |
| **`SIMD` (`AVX2`) scan (`100k` SoA entities)** | `13.9 µs` (`0.139 ns/entity`, `172.2 GB/s`, `100% loop-proved`, `traps=0` — `0.0.26` baseline) |
| **Conditional parallelism (`100k` Heavy Gather)** | `10.05 ms` (`1T`) → `1.16 ms` (`16T`), `worker_leaks = 0` |
| **Open-world memory (`16 km × 16 km`, `164k` entities)** | `15.9 MiB` RSS |
| **`2 km` ray pick via `TLAS/BLAS BVH` (2D)** | `79.4 ns/ray` (`0.0.26` baseline) |
| **`apps/demo/ship` — close-up (`3,269` visible)** | `gather = 52 µs` · `present = 48 µs` |
| **`apps/demo/ship` — full map (`164,000` visible)** | `sim = 1,629 µs` · `gather = 1,011 µs` · `present = 145 µs` |
| **`apps/mini/ship` (playable mini-game)** | `sim = 3 µs` · `gather = 0 µs` · `present = 25 µs` |
| **`SIMD` (`u64x4`) dirty diff on `100k` entities** | `70.4–307 ns` (`0.0.26` baseline) |

### `release/` Binary Sizes
| Binary | Size | Role |
| :--- | :---: | :--- |
| `release/rome_mini_game` | `241K` | Shipping (`ZERO tools/*`) |
| `release/rome_demo` | `478K` | Shipping (`ZERO tools/*`) |
| `release/rome_mini_dev` | `466K` | Headless agent dev (`Offscreen Vulkan` + `tools/agent`) |
| `release/rome_demo_dev` | `776K` | Headless agent dev (`Offscreen Vulkan` + `tools/agent`) |
| `release/rome_stress` | `200K` | Shipping stress window (built on `0.0.26`) |

---

## Requirements

- Linux with **Blood `0.0.27`** (`blood`) and `Clang 16+`
- Development headers/libs: **`vulkan`** (`1.3+`) and **`glfw3`**
- Optional for validation: **`VK_LAYER_KHRONOS_validation`** (with `Synchronization Validation`)

---

## Build, Test, and Run

### 1. Verification and Tests
```sh
blood check --all-errors
blood lint
blood map --deps
blood test --show-output
blood test --release --show-output
```

Run with full Vulkan validation + **Synchronization Validation**:
```sh
ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1 BLOOD_NO_VERDICT_CACHE=1 blood test --show-output
```
*(Disable sync validation only with `ROME_VK_SYNC_VALIDATION=0`, or skip live window smoke tests with `ROME_SKIP_LIVE_GPU=1`.)*

### 2. Benchmarks
```sh
blood bench -k bench_ pkg/core/tests/bench_core.blood
```

### 3. Build `release/` Binaries
```sh
blood build demo.app.main --release -o release/rome_demo
blood build rome.mini.main --release -o release/rome_mini_game
blood build demo.dev.main --release -o release/rome_demo_dev
blood build rome.mini.dev.main --release -o release/rome_mini_dev
blood build rome.stress.main --release -o release/rome_stress
```

### 4. Interactive and Headless Execution
- **Windowed apps:**
  - `./release/rome_demo` — `WASD` pan, Mouse Wheel/`Q`/`E`/`+`/`-` zoom, `Space` pause, `ESC` quit.
  - `./release/rome_mini_game` — `WASD` move across sectors, mouse aim + `LMB`/`Space` shoot, Wheel/`Q`/`E` zoom, `ESC` quit.
- **Autonomous headless dev (`MCP` over `stdio`):**
  Both `release/rome_mini_dev` (`9` tools + `2` resources) and `release/rome_demo_dev` (`10` tools + `2` resources) speak standard **Model Context Protocol (`MCP`)** over `stdio`, returning compressed `image/png` frames (`image.png_encode`) alongside `structured` `PixelStats` JSON with zero `DISPLAY`/`WAYLAND_DISPLAY`.
```sh
printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"probe","version":"0.1"}}}\n{"jsonrpc":"2.0","method":"notifications/initialized"}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"capture_frame","arguments":{}}}\n' \
  | env -u DISPLAY -u WAYLAND_DISPLAY ./release/rome_mini_dev
```
*(In `tools/mcp`, `mcp.process.connect` tests run against `release/rome_*_dev` when built and skip cleanly on a fresh clone. `pkg/*` and `apps/*/ship` have zero external Blood package dependencies; `package.lock` holds official `mcp*`/`jsonrpc`/`image` for `tools/*` only.)*

---

## Current Status and Roadmap

- **Completed (`v0.1` `b7c6d91` + Phase `A` `v0.2`):** pure `Vulkan 1.3` `pkg/host` bridge + `pkg/render2d` + strict `2d/`/`3d/` split + `apps/stress` + `Blood 0.0.27` (`#b574eb11`) + `tools/mcp` (`mcp`/`mcp.stdio`/`image.png_encode`/`image.diff`) with **`71/71` passing tests** (verified after rebuild below).
- **Next phases (see [ROADMAP.md](./ROADMAP.md)):**
  - Phase `B` (`v0.3`): single `RGBA8` texture + `Sampler` + `Quad` + single `RenderTarget` in `pkg/host` + `pkg/render2d` (`image.decode`).
  - Phase `C` (`v0.4`): `pkg/render3d` over official `math` (`perspective_infinite_reverse_rh`, `look_to_rh`, `DMat4`/`DQuat`) + `Mega-Buffer` + measure `pkg/sim/3d`.
  - Phase `D` (`v0.5`): direct-in-memory `glTF` (`.glb`) loader (`image.decode`) + `Shadow Map` (defer `mmap`/`LRU`/`Slab` until assets warrant streaming).
  - Phase `E`: `pkg/physics3d` (evaluate `R3DIANCE/blood-physics` first), `pkg/audio` (`audio.sfx`), `Animation/Skinning`, `GPU Compute Culling`, `DrawIndirect`.

---

## License

Licensed under the [MIT License](./LICENSE).

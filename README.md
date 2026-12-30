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
        Scene3D["scene3d/{core,ship,dev} (10km 3D + glTF + Shadows + Box3D + Audio)"]
        Stress["stress/{core,ship} (2D Wall-Bounce Stress)"]
        Stress3D["stress3d/{core,ship} (4.2M 3D @ 29 FPS)"]
    end

    subgraph Examples["examples/* — Consumer Examples (Single File, Zero tools/*)"]
        ExPbr["pbr_showcase (PBR + Parent→Child)"]
        ExPhys["physics_audio_3d (Box3D + Audio + PBR)"]
        Ex2D["sandbox_2d (ECS + SIMD + Sprites)"]
        ExSiege["siege_3d (Complete 3D Game: PBR + Box3D + Audio + UI)"]
    end

    subgraph Tools["tools/* — Optional Dev Plugins (Dropped 100% on Ship)"]
        Agent["tools/agent (rome.agent, caps: [] — image.png_encode + image.diff)"]
        Mcp["tools/mcp (rome.mcp, caps: [.Stdio] — official mcp + mcp.stdio)"]
    end

    subgraph Engine["pkg/* — Pure Engine"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — strict 2d/ vs 3d/ split"]
        Host["pkg/host (rome.host — sole ffi: Vulkan 1.3 + GLFW + dlopen Audio)"]
        R2D["pkg/render2d (rome.render2d, caps: [] — Circles + Sprites)"]
        UI["pkg/ui (rome.ui, caps: [] — text.font Atlas + HudRenderer)"]
        R3D["pkg/render3d (rome.render3d, caps: [] — Forward PBR + ACES + Shadows)"]
        Assets["pkg/assets (rome.assets, caps: [] — glTF .glb + PBR + Hierarchy)"]
        Audio["pkg/audio (rome.audio, caps: [] — audio.sfx spatial mixer)"]
        Phys["third_party/blood-physics (core + physics3, Box3D MIT)"]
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
    Scene3D --> Core
    Scene3D --> Sim
    Scene3D --> R3D
    Scene3D --> Assets
    Scene3D --> Audio
    Scene3D --> Phys
    Scene3D --> Mcp
    Mcp --> Agent
    Stress --> Core
    Stress --> R2D
    Stress3D --> Core
    Stress3D --> R3D
    ExPbr --> R3D
    ExPbr --> Assets
    ExPhys --> R3D
    ExPhys --> Audio
    ExPhys --> Phys
    Ex2D --> Core
    Ex2D --> R2D
    ExSiege --> R3D
    ExSiege --> Audio
    ExSiege --> Phys
    ExSiege --> UI
    ExSiege --> Sim
    Agent --> Core
    UI --> R2D
    UI --> Host
    R2D --> Host
    R3D --> Host
    Audio --> Host
    Sim --> Core
```

```text
rome/
├── workspace.blood              # members: ["pkg/*", "tools/*", "apps/**", "examples/*", "third_party/blood-physics/*"]
├── ROADMAP.md                   # Detailed roadmap, invariants, and phase log
├── README.md                    # Official README (English)
├── README.ar.md                 # Arabic translation
├── pkg/
│   ├── core/                    # rome.core (caps: []) — storage/ · determinism/ · execution/ · tests/
│   ├── sim/                     # rome.sim  (caps: []) — shared/ · 2d/ · 3d/ (incl. Frustum3D) · tests/
│   ├── host/                    # rome.host (sole ffi) — platform/ · rhi/ (incl. BUF_STATIC) · audio/ · c/ · tests/
│   ├── render2d/                # rome.render2d (caps: []) — CircleRenderer2D · SpriteRenderer2D
│   ├── ui/                      # rome.ui (caps: []) — text.font AA FontAtlas + builtin_5x7 + HudRenderer
│   ├── render3d/                # rome.render3d (caps: []) — Camera3D · MegaBuffer3D · MeshRenderer3D (PBR + ACES + 3×3 PCF)
│   ├── assets/                  # rome.assets (caps: []) — glTF 2.0 (.glb) loader (PBR, Parent→Child, smooth normals)
│   └── audio/                   # rome.audio (caps: []) — 16-voice spatial stereo mixer (`audio.sfx` modal SFX)
├── third_party/
│   └── blood-physics/           # Vendored R3DIANCE/blood-physics v0.4.1 (Box3D, MIT) — core/ + physics3/
├── tools/
│   ├── agent/                   # rome.agent (caps: []) — semantic/ · interactive/ · tests/ (uses official `image`)
│   └── mcp/                     # rome.mcp (caps: [.Stdio]) — official `mcp` + `mcp.stdio` server adapter
├── examples/                    # Zero-tools/* single-file consumer examples
│   ├── pbr_showcase/            # Forward PBR gallery + glTF Parent→Child + GPU normal-map test
│   ├── physics_audio_3d/        # Box3D tower + launcher + spatial audio + PBR + Frustum3D
│   ├── sandbox_2d/              # Entities + ChunkedTable + SIMD + single-pass Circles & Sprites
│   └── siege_3d/                # Complete 3-stage 3D game (PBR, Parent→Child cannon, Box3D, Audio, pkg/ui HUD)
└── apps/
    ├── demo/                    # {core/, ship/, dev/} — 16 km × 16 km open world (164,000 entities)
    ├── mini/                    # {core/, ship/, dev/} — sector-streaming playable mini-game (`image.decode` sprite)
    ├── scene3d/                 # {core/, ship/, dev/} — 10 km Floating Origin 3D showcase (glTF, shadows, Box3D, audio)
    ├── stress/                  # {core/, ship/} — 2D dynamic-capacity wall-bounce stress app
    └── stress3d/                # {core/, ship/} — 3D AVX2 + 32 B BDA + 16T parallel gather stress app
```

> Arrows mean "depends on." `blood map --deps` enforces **0 dependency cycles**, zero dependencies from `pkg/*`, `examples/*`, or `apps/*/ship` to `tools/*`, and clean separation between `2d/` and `3d/` in `pkg/sim`.

---

## Core Invariants (`pkg/host` Pure Bridge Contract)

- **Coordinate system and single Y-flip:** `Right-Handed, +Y Up, -Z Forward` (matching `glTF`). `Y` is flipped once in the projection matrix (`P[1][1] = -P[1][1]`) with a positive viewport height and `CCW` front faces (`front_face` configurable in `PipelineConfig`).
- **Depth for `3D` (`Reverse-Z`):** `D32_SFLOAT`, clear depth `0.0`, `GreaterOrEqual` compare (`depth_compare` configurable in `PipelineConfig`).
- **Strict bridge boundary:** `pkg/host` contains no `2D/3D` renderers, no embedded shaders, no simulation `FrameStats`, and no hardcoded game key masks (`KEY_W..MINUS`). Input is exposed purely as `key_words: [u64; 8]` (`512` raw keys) + `mouse_dx/dy` + `set_cursor_locked(bool)`.
- **`Vulkan 1.3` permanent contract (`pkg/host`):**
  - `Global Bindless Set 0` (`texture2D[1024]`, `sampler[32]`, `UPDATE_AFTER_BIND | PARTIALLY_BOUND`, `bindless_sets[2]`) + shared `VkPipelineLayout` (`128 B` push constants).
  - `Buffer Device Address` (`BDA`, `shaderInt64 = VK_TRUE`, `shaderDemoteToHelperInvocation = VK_TRUE`).
  - Generic texture/sampler pool (`RGBA8_UNORM/SRGB`, `R8_UNORM`, `RG16_FLOAT`, `RGBA16_FLOAT`, `D32_SFLOAT`, `PER_FRAME`, `TEX_GEN_MIPS` linear mip chains + `<= 8×` anisotropy).
  - Unified `begin_pass_desc` (`0..4` MRT or depth-only) with auto `ATTACHMENT ↔ SHADER_READ_ONLY_OPTIMAL` transitions, `depth_images[2]`/`off_images[2]` double buffering, automatic multi-pass barriers, epoch-tracked `Deferred Free`, and `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT` under `ROME_VK_VALIDATION=1`.
- **Audio output bridge (`pkg/host/audio`, `rome_audio.c`):** lock-free SPSC stereo `f32` ring (`16,384` frames @ `48 kHz`) on a dedicated `pthread`, loading `libpulse-simple.so.0` lazily via `dlopen` (zero hard link dep in `ldd`, silent fallback in headless/CI).
- **Memory layout:** `Blood ↔ GLSL` structs are aligned to multiples of `16 B` and avoid `vec3` in `std430`.

---

## Measured Benchmarks (`--release`, `AMD Ryzen 7 7800X3D 8C/16T` + `RX 9060 XT`, `Blood 0.0.27`)

| Benchmark | Measured |
| :--- | :--- |
| **`SIMD` (`AVX2`) scan (`100k` SoA entities)** | `13.9 µs` (`0.139 ns/entity`, `172.2 GB/s`, `100% loop-proved`, `traps=0` — `0.0.26` baseline) |
| **Conditional parallelism (`100k` Heavy Gather)** | `10.05 ms` (`1T`) → `1.16 ms` (`16T`), `worker_leaks = 0` |
| **Open-world memory (`16 km × 16 km`, `164k` entities)** | `15.9 MiB` RSS |
| **`2 km` ray pick via `TLAS/BLAS BVH` (2D)** | `79.4 ns/ray` (`0.0.26` baseline) |
| **`open_world_3d` (`100k` entities)** | `hash3d` build `1,892 µs` / query `299 ns` · `bvh3d` build `4,774 µs` / `600 m` ray `2,770 ns` · `Frustum3D` cull `146 µs` |
| **`apps/stress3d` (`32 B` compact BDA, `16T` gather)** | **`4,194,304` bodies @ `29 FPS`** live (`sim = 12.65 ms`, `gather = 14.04 ms`, `present = 7.68 ms`) · `524k` gather `598 µs` (`16T`) |
| **`apps/scene3d` (`640×360` MCP, glTF + Shadows + Box3D + Audio)** | `glb_load = 77 µs` · `shadow = 8–35 µs` · `render = 208–600 µs` · `physics = 2–11 µs` · `audio_mix = 1–11 µs` |
| **`physics3` (`Box3D`, `7800X3D`, `60 Hz`, `4 substeps`)** | `4,096` pyramid `0.99 ms` (`8T`) · `10,781` pyramids `2.22 ms` (`8T`) · `5,000` on `80k`-tri terrain `1.90 ms` (`8T`) · `10k` sleep `0.22 µs p50` · `100%` identical hash (`1T=8T=16T`) |
| **`apps/demo/ship` — close-up (`3,269` visible)** | `gather = 52 µs` · `present = 48 µs` |
| **`apps/demo/ship` — full map (`164,000` visible)** | `sim = 1,629 µs` · `gather = 1,011 µs` · `present = 145 µs` |
| **`apps/mini/ship` (playable mini-game)** | `sim = 3 µs` · `gather = 0 µs` · `present = 25 µs` |
| **`SIMD` (`u64x4`) dirty diff on `100k` entities** | `70.4–307 ns` (`0.0.26` baseline) |

### `release/` Binary Sizes
| Binary | Size | Role |
| :--- | :---: | :--- |
| `release/rome_stress` | `192K` | Shipping 2D stress window (`ZERO tools/*`, no `image`/`audio`/`physics`) |
| `release/rome_stress3d` | `477K` | Shipping 3D stress window (`ZERO tools/*`, no `image`/`audio`/`physics`) |
| `release/rome_demo` | `491K` | Shipping 164k open world (`ZERO tools/*`, no `image`/`audio`/`physics`) |
| `release/rome_mini_game` | `1.1M` | Shipping mini-game (`ZERO tools/*`, links `image.decode`) |
| `release/rome_scene3d` | `1.5M` | Shipping 3D showcase (`glTF` + `image.decode` + `Box3D` + `audio.sfx`) |
| `release/rome_scene3d_dev` | `2.1M` | Headless 3D MCP dev (`Offscreen Vulkan` + `NullAudio`) |
| `release/rome_demo_dev` | `1.3M` | Headless agent dev (`Offscreen Vulkan` + `tools/agent` + `tools/mcp`) |
| `release/rome_mini_dev` | `1.8M` | Headless agent dev (`Offscreen Vulkan` + `tools/agent` + `tools/mcp`) |

---

## Requirements

- Linux with **Blood `0.0.27`** (`blood`) and `Clang 16+`
- Development headers/libs: **`vulkan`** (`1.3+`) and **`glfw3`**
- Optional at runtime: **`libpulse-simple.so.0`** (loaded lazily via `dlopen` for audio output; silent fallback if absent) and **`VK_LAYER_KHRONOS_validation`** (with `Synchronization Validation`)
- Shader compilation (only when modifying `.vert`/`.frag`): **`glslc`** (`shaderc`, `--target-env=vulkan1.3 -O`)

---

## Build, Test, and Run

### 1. Verification and Tests
```sh
blood check --all-errors
blood lint pkg tools apps examples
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
blood build --release -o release/rome_demo apps/demo/ship
blood build --release -o release/rome_mini_game apps/mini/ship
blood build --release -o release/rome_scene3d apps/scene3d/ship
blood build --release -o release/rome_stress apps/stress/ship
blood build --release -o release/rome_stress3d apps/stress3d/ship
blood build --release -o release/rome_demo_dev apps/demo/dev
blood build --release -o release/rome_mini_dev apps/mini/dev
blood build --release -o release/rome_scene3d_dev apps/scene3d/dev
```

### 4. Interactive and Headless Execution
- **Windowed apps:**
  - `./release/rome_demo` — `WASD` pan, Mouse Wheel/`Q`/`E`/`+`/`-` zoom, `Space` pause, `ESC` quit.
  - `./release/rome_mini_game` — `WASD` move across sectors, mouse aim + `LMB`/`Space` shoot, Wheel/`Q`/`E` zoom, `ESC` quit.
  - `./release/rome_scene3d` — `WASD`/`QE` free-cam move, mouse look (`Tab` toggles cursor lock), `Space` kick crates (with spatial stereo `audio.sfx`!), `R` reset drop, `ESC` quit.
  - `./release/rome_stress3d` — `Space` doubles live 3D bodies (`4k → ... → 4M+`), `ESC` quit.
- **Consumer examples (zero `tools/*`, run directly):**
  - `blood run --release examples/siege_3d` — Playable 3-stage 3D cannon siege game (`PBR` + `Parent → Child` cannon + `Box3D` + spatial `pkg/audio` + `pkg/ui` HUD, `PresentMode.Fifo`).
  - `blood run --release examples/pbr_showcase` — Forward PBR materials + `Parent → Child` hierarchy.
  - `blood run --release examples/physics_audio_3d` — Interactive `Box3D` tower + launcher + spatial `pkg/audio` (`PresentMode.Fifo`).
  - `blood run --release examples/sandbox_2d` — `Entities` + `ChunkedTable` + `parallel` `f32x8.fma` + single-pass `Circles` & `Sprites`.
- **Autonomous headless dev (`MCP` over `stdio`):**
  `release/rome_mini_dev` (`9` tools), `release/rome_demo_dev` (`10` tools), and `release/rome_scene3d_dev` (`4` tools) speak standard **Model Context Protocol (`MCP`)** over `stdio`, returning compressed `image/png` frames (`image.png_encode`) alongside `structured` `PixelStats` JSON with zero `DISPLAY`/`WAYLAND_DISPLAY`.
```sh
printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"probe","version":"0.1"}}}\n{"jsonrpc":"2.0","method":"notifications/initialized"}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"capture_frame","arguments":{}}}\n' \
  | env -u DISPLAY -u WAYLAND_DISPLAY ./release/rome_mini_dev
```
*(In `tools/mcp`, `mcp.process.connect` tests run against `release/rome_*_dev` when built and skip cleanly on a fresh clone. `pkg/core`, `pkg/sim`, and `pkg/host` have zero external Blood package dependencies; `package.lock` holds official packages for `pkg/render3d` (`math`), `pkg/assets` (`image`), `pkg/audio` (`math`/`audio`/`audio.sfx`), `pkg/ui` (`text.font`), `apps/mini/ship` (`image`), `examples/*` (`math`/`image`), and `tools/*` (`mcp*`/`jsonrpc`/`image`).)*

---

## Current Status and Roadmap

- **Completed (`v0.1` → `E.4`, `170/170` passing tests in debug+Vulkan Sync Validation and `--release`, `0` lint findings on `pkg tools apps examples`):**
  - `v0.1` (`pkg/core`, `pkg/sim` `2d/`/`3d/`, `pkg/host`, `pkg/render2d`, `apps/demo`, `apps/mini`, `apps/stress`).
  - Phase `A` (`v0.2`): `tools/mcp` (`mcp`/`mcp.stdio`/`image.png_encode`/`image.diff`).
  - Phase `B` (`v0.3`): permanent `pkg/host` contract (`Bindless Set 0`, `BDA`, `PassDesc MRT`), `SpriteRenderer2D`, `image.decode` sprite in `apps/mini`.
  - Phase `C` (`v0.4`): `pkg/render3d` over official `math` (`Reverse-Z`, `Floating Origin 10 km`, `Mega-Buffer`), `Frustum3D`, `open_world_3d` `100k` bench, `apps/scene3d`, and `apps/stress3d` (`4.2M @ 29 FPS`).
  - Phase `D` (`v0.5`): `pkg/assets` pure-Blood `glTF 2.0` (`.glb`) loader (`std.json.Cursor` + `image.decode`), `TEX_GEN_MIPS` + `8×` anisotropy, `16 B` BDA frame uniforms, `2048×2048` `3×3 PCF` directional shadow map.
  - Phase `E.1` (`87d01be`): vendored `R3DIANCE/blood-physics v0.4.1` (`core` + `physics3`, `Box3D` MIT) on `Blood 0.0.27`, live falling/stacking `.glb` crates in `apps/scene3d`, verified on `Ryzen 7 7800X3D`.
  - Phase `E.2`: `pkg/audio` (`audio`/`audio.sfx` modal synthesis, `16`-voice spatial stereo mixer) + lock-free `dlopen` `PulseAudio` bridge in `pkg/host/audio` wired to `physics3.events.hits`.
  - Phase `E.3a` (`52b8a4e`, `0ca45b4`): `BUF_STATIC` pure `DEVICE_LOCAL` VRAM for `MegaBuffer3D`, Forward `Cook-Torrance GGX PBR` (`metallicRoughnessTexture`, `normalTexture`, `ACES` tonemapping packed into existing `80 B` `Instance3D`), glTF `Parent → Child` world matrices, smooth area-weighted normals, and 3 single-file consumer examples in `examples/`.
  - Phase `E.3b`: `pkg/ui` (`rome.ui`, `caps: []`) over official `text.font` + `SpriteRenderer2D` — analytical anti-aliased TrueType atlas rasterizer, `builtin_5x7` fallback, and zero-alloc `HudRenderer` (single instanced draw call, zero new shaders, zero C edits).
  - Phase `E.4`: `examples/siege_3d` — playable 3-stage 3D cannon siege game uniting `PBR` + shadows, articulated `Parent → Child` cannon, `Box3D` spheres & fortresses, spatial `pkg/audio`, and zero-alloc `pkg/ui` HUD (`Title`/`Playing`/`StageClear`/`Victory`/`GameOver`) with live GPU + Sync Validation test.
- **Remaining in Phase `E` (see [ROADMAP.md](./ROADMAP.md)):**
  - `E.5`: `Animation / Skinning` + `pkg/host` memory sub-allocator.
  - Deferred until justified by measurements: `mmap`/`LRU`/`Slab`, `GPU Compute Culling`, `DrawIndirect`.

---

## License

Licensed under the [MIT License](./LICENSE).

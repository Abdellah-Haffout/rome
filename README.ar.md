# Rome

[English](./README.md)

محرك ألعاب عوالم مفتوحة مكتوب بلغة **[Blood `0.0.27`](https://github.com/anomalyco/blood)** مع غلاف عتادي رقيق فوق **`Vulkan 1.3 Dynamic Rendering` + `GLFW`**.

![Rome Stress — 4,096 كياناً مرتداً مصوَّرة عبر Offscreen Vulkan 1.3](./docs/stress.png)

يركّز `Rome` على ثلاثة مبادئ:
1. **النقاء العتادي أولاً (`pkg/*`):** تخطيط ذاكرة `SoA` متلاصق، صفر تخصيص/نسخ في الحلقة الساخنة (`@budget(max_heap_allocs: 0, max_buffer_copies: 0)`)، توازي شرطي حتمي، وجسر `Vulkan 1.3` صرف خالٍ من منطق الألعاب أو الرسّامين.
2. **أدوات تطوير حقيقية قابلة للإزالة `100%` (`tools/*`):** إضافات `Static Plugins` تُركَّب في بناءات التطوير (`apps/*/dev`) وتختفي كلياً من ثنائيات الشحن (`apps/*/ship`).
3. **تطوير ذاتي للوكيل بدون نافذة:** رؤية دلالية (`ComponentSchema`, `diff`, `verify`) ورؤية بصرية حقيقية من الـ GPU (`Offscreen Vulkan` + `PixelStats` + مُرمّز `PNG` خالص بـ `Blood`) ومحاكاة إدخال (`VirtualInput` عبر `InputLog`) بلا `DISPLAY`/`WAYLAND_DISPLAY` — وبلا محرر بشري أو `patch` للحقول الحية.

---

## المعمارية والهيكل

```mermaid
flowchart TB
    subgraph Apps["apps/* — الألعاب وبناءات التطوير"]
        Demo["demo/{core,ship,dev} (عالم مفتوح 164k)"]
        Mini["mini/{core,ship,dev} (لعبة مصغّرة قابلة للعب)"]
        Scene3D["scene3d/{core,ship,dev} (مشهد 3D + glTF + ظلال + Box3D + صوت)"]
        Stress["stress/{core,ship} (اختبار ضغط 2D)"]
        Stress3D["stress3d/{core,ship} (4.2M 3D @ 29 FPS)"]
    end

    subgraph Examples["examples/* — أمثلة المستهلكين (ملف واحد، صفر tools/*)"]
        ExPbr["pbr_showcase (PBR + Parent→Child)"]
        ExPhys["physics_audio_3d (Box3D + صوت + PBR)"]
        Ex2D["sandbox_2d (ECS + SIMD + سبرايتات)"]
        ExSiege["siege_3d (لعبة 3D مكتملة: PBR + Box3D + صوت + UI)"]
    end

    subgraph Tools["tools/* — إضافات تطوير اختيارية (تُنزع 100% عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [] — image.png_encode + image.diff)"]
        Mcp["tools/mcp (rome.mcp, caps: [.Stdio] — mcp + mcp.stdio الرسمية)"]
    end

    subgraph Engine["pkg/* — المحرك الخالص"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — فصل تام بين 2d/ و 3d/"]
        Host["pkg/host (rome.host — الوحيدة بـ ffi: Vulkan 1.3 + GLFW + dlopen صوت)"]
        R2D["pkg/render2d (rome.render2d, caps: [] — دوائر + سبرايتات)"]
        UI["pkg/ui (rome.ui, caps: [] — أطلس text.font + HudRenderer)"]
        R3D["pkg/render3d (rome.render3d, caps: [] — Forward PBR + ACES + ظلال)"]
        Assets["pkg/assets (rome.assets, caps: [] — glTF .glb + PBR + Hierarchy)"]
        Audio["pkg/audio (rome.audio, caps: [] — مازج مكاني فوق audio.sfx)"]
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
├── ROADMAP.md                   # الخارطة التفصيلية والثوابت وسجل المراحل
├── README.md                    # النسخة الإنجليزية الرسمية
├── README.ar.md                 # النسخة العربية
├── pkg/
│   ├── core/                    # rome.core (caps: []) — storage/ · determinism/ · execution/ · tests/
│   ├── sim/                     # rome.sim  (caps: []) — shared/ · 2d/ · 3d/ (شامل Frustum3D) · tests/
│   ├── host/                    # rome.host (الوحيدة بـ ffi) — platform/ · rhi/ (شامل BUF_STATIC) · audio/ · c/ · tests/
│   ├── render2d/                # rome.render2d (caps: []) — CircleRenderer2D · SpriteRenderer2D
│   ├── ui/                      # rome.ui (caps: []) — أطلس text.font مضاد للتعرّج + builtin_5x7 + HudRenderer
│   ├── render3d/                # rome.render3d (caps: []) — Camera3D · MegaBuffer3D · MeshRenderer3D (PBR + ACES + 3×3 PCF)
│   ├── assets/                  # rome.assets (caps: []) — محمّل glTF 2.0 (.glb) (PBR، Parent→Child، smooth normals)
│   └── audio/                   # rome.audio (caps: []) — مازج ستيريو مكاني 16 صوتاً (`audio.sfx`)
├── third_party/
│   └── blood-physics/           # R3DIANCE/blood-physics v0.4.1 (Box3D, MIT) — core/ + physics3/
├── tools/
│   ├── agent/                   # rome.agent (caps: []) — semantic/ · interactive/ · tests/ (تستخدم `image` الرسمية)
│   └── mcp/                     # rome.mcp (caps: [.Stdio]) — خادم `mcp` + `mcp.stdio` الرسمي
├── examples/                    # أمثلة المستهلكين بملف واحد وصفر tools/*
│   ├── pbr_showcase/            # معرض Forward PBR + علاقات Parent→Child + اختبار GPU للـ normal map
│   ├── physics_audio_3d/        # برج Box3D + قاذف + صوت مكاني + PBR + Frustum3D
│   ├── sandbox_2d/              # Entities + ChunkedTable + SIMD + دوائر وسبرايتات في ممر واحد
│   └── siege_3d/                # لعبة 3D مكتملة من 3 مراحل (PBR + مدفع Parent→Child + Box3D + صوت + HUD)
└── apps/
    ├── demo/                    # {core/, ship/, dev/} — عالم مفتوح 16 km × 16 km (164,000 كيان)
    ├── mini/                    # {core/, ship/, dev/} — لعبة مصغّرة ببث قطاعات (`image.decode`)
    ├── scene3d/                 # {core/, ship/, dev/} — مشهد 3D عند 10 km (glTF + ظلال + Box3D + صوت)
    ├── stress/                  # {core/, ship/} — اختبار ضغط 2D ديناميكي السعة
    └── stress3d/                # {core/, ship/} — اختبار ضغط 3D (`AVX2` + `32 B BDA` + `16T gather`)
```

> **ملاحظة:** الأسهم في المخطط تعني «يعتمد على». لا توجد أي دورة تبعية (`blood map --deps`: `0 cycles`)، ولا أي اعتماد من `pkg/*` أو `examples/*` أو `apps/*/ship` على `tools/*`، ولا خلط بين مسارات `2d/` و`3d/` داخل `pkg/sim`.

---

## الثوابت المعمارية (`pkg/host` كجسر صرف)

- **الإحداثيات وعكس `Y`:** `Right-Handed, +Y Up, -Z Forward` (مطابق لمعيار `glTF`). يُعكس `Y` مرة واحدة داخل مصفوفة الإسقاط (`P[1][1] = -P[1][1]`) مع `Viewport` موجب وترتيب وجوه أمامية `CCW` (`front_face` قابل للضبط في `PipelineConfig`).
- **العمق للـ `3D` (`Reverse-Z`):** `D32_SFLOAT`، قيمة مسح العمق `0.0`، واختبار `GreaterOrEqual` (`depth_compare` قابل للضبط).
- **فصل الجسر عن اللعبة:** `pkg/host` لا يحتوي رسّامي `2D/3D` أو شيدرز أو `FrameStats` أو مفاتيح لعبة (`KEY_W..MINUS`). يُمرَّر الإدخال عبر `key_words: [u64; 8]` (`512` مفتاحاً خاماً) + `mouse_dx/dy` + `set_cursor_locked(bool)`.
- **عقد `Vulkan 1.3` الدائم (`pkg/host`):**
  - `Global Bindless Set 0` (`texture2D[1024]`, `sampler[32]`, `UPDATE_AFTER_BIND | PARTIALLY_BOUND`, `bindless_sets[2]`) + `VkPipelineLayout` مشترك (`128 B` push constants).
  - `Buffer Device Address` (`BDA`، `shaderInt64 = VK_TRUE`, `shaderDemoteToHelperInvocation = VK_TRUE`).
  - حوض خامات و`samplers` عام (`RGBA8_UNORM/SRGB`, `R8_UNORM`, `RG16_FLOAT`, `RGBA16_FLOAT`, `D32_SFLOAT`, `PER_FRAME`, راية `TEX_GEN_MIPS` مع `anisotropy <= 8×`).
  - `begin_pass_desc` الموحّد (`0..4` MRT أو `depth-only`) بانتقال آلي `ATTACHMENT ↔ SHADER_READ_ONLY_OPTIMAL`، مضاعفة `depth_images[2]`/`off_images[2]`، حواجز `begin_pass` المتعددة، `Deferred Free`، وتفعيل `Synchronization Validation` تلقائياً مع `ROME_VK_VALIDATION=1`.
- **جسر الصوت (`pkg/host/audio`, `rome_audio.c`):** حلقة `lock-free SPSC` ستيريو `f32` (`16,384` إطاراً @ `48 kHz`) على خيط `pthread` مستقل، تحمّل `libpulse-simple.so.0` عبر `dlopen` (صفر ربط إلزامي في `ldd`، وتراجع صامت تلقائي عند غياب خادم الصوت).
- **محاذاة البيانات:** حدود `Blood ↔ GLSL` بمضاعفات `16 B` وتجنّب `vec3` في `std430`.

---

## أرقام مقيسة (`--release` على `AMD Ryzen 7 7800X3D 8C/16T` + `RX 9060 XT`، `Blood 0.0.27`)

| البند | القياس |
| :--- | :--- |
| **مسح SIMD (`AVX2`, `100k` كيان SoA)** | `13.9 µs` (`0.139 ns/كيان`، `172.2 GB/s`، `100% loop-proved`، `traps=0` — مرجع `0.0.26`) |
| **التوازي الشرطي (`100k` Heavy Gather)** | `10.05 ms` (`1T`) ← `1.16 ms` (`16T`)، و`worker_leaks = 0` |
| **ذاكرة العالم المفتوح (`16 km × 16 km`, `164k` كيان)** | `15.9 MiB` RSS |
| **شعاع `2 km` عبر `TLAS/BLAS BVH` (2D)** | `79.4 ns/شعاع` (مرجع `0.0.26`) |
| **`open_world_3d` (`100k` عنصر `3D`)** | بناء `hash3d`: `1,892 µs` / استعلام `299 ns` · بناء `bvh3d`: `4,774 µs` / شعاع `600 m`: `2,770 ns` · قص `Frustum3D`: `146 µs` |
| **`apps/stress3d` (`32 B` `BDA` + `16T gather`)** | **`4,194,304` جسم @ `29 FPS`** حياً (`sim=12.65 ms`, `gather=14.04 ms`, `present=7.68 ms`) · `524k gather=598 µs` (`16T`) |
| **`apps/scene3d` (`640×360` MCP: glTF + ظلال + Box3D + صوت)** | `glb_load=77 µs` · `shadow=8–35 µs` · `render=208–600 µs` · `physics=2–11 µs` · `audio_mix=1–11 µs` |
| **`physics3` (`Box3D`, `7800X3D`, `60 Hz`, `4 substeps`)** | هرم `4,096`: `0.99 ms` (`8T`) · أهرامات `10,781`: `2.22 ms` (`8T`) · `5,000` على تضاريس `80k` مثلث: `1.90 ms` (`8T`) · نوم `10k`: `0.22 µs p50` · `hash` متطابق `100%` (`1T=8T=16T`) |
| **`apps/demo/ship` — لقطة قريبة (`3,269` كيان)** | `gather = 52 µs` · `present = 48 µs` |
| **`apps/demo/ship` — الخريطة الكاملة (`164,000` كيان)** | `sim = 1,629 µs` · `gather = 1,011 µs` · `present = 145 µs` |
| **`apps/mini/ship` (لعبة مصغّرة قابلة للعب)** | `sim = 3 µs` · `gather = 0 µs` · `present = 25 µs` |
| **فرق `SIMD` (`u64x4`) على `100k` كيان** | `70.4–307 ns` (مرجع `0.0.26`) |

### أحجام ثنائيات `release/`
| الثنائي | الحجم | الوصف |
| :--- | :---: | :--- |
| `release/rome_stress` | `192K` | شحن اختبار ضغط 2D (`ZERO tools/*`، بلا `image`/`audio`/`physics`) |
| `release/rome_stress3d` | `477K` | شحن اختبار ضغط 3D (`ZERO tools/*`، بلا `image`/`audio`/`physics`) |
| `release/rome_demo` | `491K` | شحن عالم مفتوح 164k (`ZERO tools/*`، بلا `image`/`audio`/`physics`) |
| `release/rome_mini_game` | `1.1M` | شحن لعبة مصغّرة (`ZERO tools/*`، يربط `image.decode`) |
| `release/rome_scene3d` | `1.5M` | شحن مشهد 3D (`glTF` + `image.decode` + `Box3D` + `audio.sfx`) |
| `release/rome_scene3d_dev` | `2.1M` | تطوير 3D عبر `MCP` (`Offscreen Vulkan` + `NullAudio`) |
| `release/rome_demo_dev` | `1.3M` | تطوير للوكيل (`Offscreen Vulkan` + `tools/agent` + `tools/mcp`) |
| `release/rome_mini_dev` | `1.8M` | تطوير للوكيل (`Offscreen Vulkan` + `tools/agent` + `tools/mcp`) |

---

## المتطلبات

- Linux مع **Blood `0.0.27`** (`blood`) و`Clang 16+`
- حزم التطوير: **`vulkan`** (`1.3+`) و**`glfw3`**
- اختياري وقت التشغيل: **`libpulse-simple.so.0`** (تُحمَّل عبر `dlopen` للصوت مع تراجع صامت عند غيابها) و**`VK_LAYER_KHRONOS_validation`** (مع `Synchronization Validation`)
- لترجمة الشيدرات فقط عند تعديل `.vert`/`.frag`: **`glslc`** (`shaderc`, `--target-env=vulkan1.3 -O`)

---

## البناء والاختبار والتشغيل

### 1. التحقق الكامل والاختبارات
```sh
blood check --all-errors
blood lint pkg tools apps examples
blood map --deps
blood test --show-output
blood test --release --show-output
```

لتفعيل تحقق Vulkan الكامل + **`Synchronization Validation`**:
```sh
ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1 BLOOD_NO_VERDICT_CACHE=1 blood test --show-output
```
*(يمكن تعطيل فحص التزامن فقط عبر `ROME_VK_SYNC_VALIDATION=0`، أو تخطي اختبارات النافذة الحية عبر `ROME_SKIP_LIVE_GPU=1`.)*

### 2. البنشمارك
```sh
blood bench -k bench_ pkg/core/tests/bench_core.blood
```

### 3. بناء ثنائيات `release/`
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

### 4. تشغيل الألعاب والتفاعل الذاتي بدون شاشة
- **نافذة حية:**
  - `./release/rome_demo` — `WASD` تحريك، عجلة الماوس/`Q`/`E`/`+`/`-` تكبير/تصغير، `Space` إيقاف مؤقت، `ESC` خروج.
  - `./release/rome_mini_game` — `WASD` حركة عبر القطاعات، ماوس + `LMB`/`Space` إطلاق، عجلة/`Q`/`E` تقريب، `ESC` خروج.
  - `./release/rome_scene3d` — `WASD`/`QE` حركة الكاميرا الحرة، ماوس (`Tab` قفل المؤشر)، `Space` ركل الصناديق (مع صوت `audio.sfx` مكاني)، `R` إعادة الإسقاط، `ESC` خروج.
  - `./release/rome_stress3d` — `Space` لمضاعفة الأجسام (`4k → ... → 4M+`)، `ESC` خروج.
- **أمثلة المستهلكين (صفر `tools/*`، تشغيل مباشر):**
  - `blood run --release examples/siege_3d` — لعبة مدفع حصار 3D مكتملة من 3 مراحل (`PBR` + مدفع `Parent → Child` + `Box3D` + صوت مكاني `pkg/audio` + واجهة `pkg/ui` HUD، `PresentMode.Fifo`).
  - `blood run --release examples/pbr_showcase` — معرض مواد Forward PBR وعلاقات `Parent → Child`.
  - `blood run --release examples/physics_audio_3d` — برج `Box3D` تفاعلي + قاذف + صوت `pkg/audio` مكاني (`PresentMode.Fifo`).
  - `blood run --release examples/sandbox_2d` — `Entities` + `ChunkedTable` + `parallel` `f32x8.fma` + دوائر وسبرايتات في ممر واحد.
- **تطوير ذاتي للوكيل بدون شاشة (`MCP` عبر `stdio`):**
  يتحدث `release/rome_mini_dev` (`9` أدوات) و`release/rome_demo_dev` (`10` أدوات) و`release/rome_scene3d_dev` (`4` أدوات) بروتوكول **`MCP`** القياسي عبر `stdio` ويعيد صوراً مضغوطة (`image/png` عبر `image.png_encode`) مع `structured` `PixelStats` JSON بلا `DISPLAY`/`WAYLAND_DISPLAY`.
```sh
printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"probe","version":"0.1"}}}\n{"jsonrpc":"2.0","method":"notifications/initialized"}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"capture_frame","arguments":{}}}\n' \
  | env -u DISPLAY -u WAYLAND_DISPLAY ./release/rome_mini_dev
```
*(اختبار `mcp.process.connect` داخل `tools/mcp` يختبر `release/rome_*_dev` عند وجودها ويتخطّى بأمان بعد استنساخ جديد. حزم `pkg/core` و`pkg/sim` و`pkg/host` بلا أي تبعيات حزم Blood خارجية؛ بينما تخصّ `package.lock` الحزم الرسمية لكل من `pkg/render3d` (`math`) و`pkg/assets` (`image`) و`pkg/audio` (`math`/`audio`/`audio.sfx`) و`pkg/ui` (`text.font`) و`apps/mini/ship` (`image`) و`examples/*` (`math`/`image`) و`tools/*` (`mcp*`/`jsonrpc`/`image`).)*

---

## الحالة الحالية وما لم يُبنَ بعد

- **مكتمل (`v0.1` ← `E.4`، اجتياز `170/170` اختباراً في `debug` مع Vulkan Sync Validation وفي `--release`، و`0` ملاحظات `lint` على `pkg tools apps examples`):**
  - `v0.1`: `pkg/core`, `pkg/sim` (`2d/`/`3d/`), `pkg/host`, `pkg/render2d`, `apps/demo`, `apps/mini`, `apps/stress`.
  - المرحلة `A` (`v0.2`): `tools/mcp` (`mcp`/`mcp.stdio`/`image.png_encode`/`image.diff`).
  - المرحلة `B` (`v0.3`): عقد `pkg/host` الدائم (`Bindless Set 0` + `BDA` + `PassDesc MRT`) + `SpriteRenderer2D` + `image.decode` في `apps/mini`.
  - المرحلة `C` (`v0.4`): `pkg/render3d` فوق `math` الرسمية (`Reverse-Z`, `Floating Origin 10 km`, `Mega-Buffer`)، `Frustum3D`، بنشمارك `open_world_3d` (`100k`)، `apps/scene3d`، و`apps/stress3d` (`4.2M @ 29 FPS`).
  - المرحلة `D` (`v0.5`): `pkg/assets` محمّل `glTF 2.0 (.glb)` خالص (`std.json.Cursor` + `image.decode`)، `TEX_GEN_MIPS` + `8×` anisotropy، `FrameUniforms3D` عبر `16 B` `BDA`، وخريطة ظلال `2048×2048` (`3×3 PCF`).
  - المرحلة `E.1` (`87d01be`): `vendor` لـ `R3DIANCE/blood-physics v0.4.1` (`core` + `physics3`, `Box3D` MIT) على `Blood 0.0.27` ودمج الصناديق الساقطة/المتكدسة في `apps/scene3d` (مقيسة على `Ryzen 7 7800X3D`).
  - المرحلة `E.2`: `pkg/audio` (`audio`/`audio.sfx`, مازج ستيريو مكاني `16` صوتاً) + جسر `dlopen` `PulseAudio` غير حاجز في `pkg/host/audio` مرتبط بـ `physics3.events.hits`.
  - المرحلة `E.3a` (`52b8a4e`, `0ca45b4`): `BUF_STATIC` بذاكرة `DEVICE_LOCAL` صرفة لـ `MegaBuffer3D`، تظليل `Forward Cook-Torrance GGX PBR` (`metallicRoughnessTexture`, `normalTexture`, `ACES` داخل `Instance3D` ذي `80 B` دون زيادة حجمه)، مصفوفات `Parent → Child` في `pkg/assets`، و`3` أمثلة مستهلكين بملف واحد في `examples/`.
  - المرحلة `E.3b`: `pkg/ui` (`rome.ui`, `caps: []`) فوق `text.font` الرسمية و`SpriteRenderer2D` — مرسمة TrueType مضادة للتعرّج + خط `builtin_5x7` + `HudRenderer` بصفر تخصيص، نداء رسم واحد، صفر شيدر جديد، وصفر تعديل C.
  - المرحلة `E.4`: `examples/siege_3d` — لعبة مدفع حصار 3D مكتملة من 3 مراحل تجمع `PBR` والظلال، مدفع `Parent → Child`، فيزياء `Box3D`، الصوت المكاني `pkg/audio`، وواجهة `pkg/ui` HUD بحالاتها الكاملة مع اختبار GPU + Sync Validation دائم.
- **المتبقي من المرحلة `E` (راجع [ROADMAP.md](./ROADMAP.md)):**
  - `E.5`: `Animation / Skinning` + `sub-allocator` للذاكرة داخل `pkg/host`.
  - مؤجَّل لحين وجود مبرر قياسي: `mmap`/`LRU`/`Slab`، `GPU Compute Culling`، و`DrawIndirect`.

---

## الرخصة

هذا المشروع مفتوح المصدر تحت رخصة **[MIT](./LICENSE)**.

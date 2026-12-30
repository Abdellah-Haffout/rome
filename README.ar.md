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
        Stress["stress/{core,ship} (اختبار ضغط)"]
    end

    subgraph Tools["tools/* — إضافات تطوير اختيارية (تُنزع 100% عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [] — image.png_encode + image.diff)"]
        Mcp["tools/mcp (rome.mcp, caps: [.Stdio] — mcp + mcp.stdio الرسمية)"]
    end

    subgraph Engine["pkg/* — المحرك الخالص"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — فصل تام بين 2d/ و 3d/"]
        Host["pkg/host (rome.host — الوحيدة بـ ffi: Vulkan 1.3 + GLFW)"]
        R2D["pkg/render2d (rome.render2d, caps: [] — فوق RHI العام)"]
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
├── ROADMAP.md                   # الخارطة التفصيلية والثوابت وسجل المراحل
├── README.md
├── pkg/
│   ├── core/                    # rome.core (caps: []) — storage/ · determinism/ · execution/ · tests/
│   ├── sim/                     # rome.sim  (caps: []) — shared/ · 2d/ · 3d/ · tests/
│   ├── host/                    # rome.host (الوحيدة بـ ffi) — platform/ · rhi/ · c/ · tests/
│   └── render2d/                # rome.render2d (caps: []) — CircleRenderer2D · shaders2d.blood · shaders/2d/
├── tools/
│   ├── agent/                   # rome.agent (caps: []) — semantic/ · interactive/ · tests/ (تستخدم `image` الرسمية)
│   └── mcp/                     # rome.mcp (caps: [.Stdio]) — خادم `mcp` + `mcp.stdio` الرسمي
└── apps/
    ├── demo/                    # {core/, ship/, dev/} — عالم مفتوح 16 km × 16 km (164,000 كيان)
    ├── mini/                    # {core/, ship/, dev/} — لعبة مصغّرة ببث قطاعات وقتال
    └── stress/                  # {core/, ship/} — تطبيق اختبار ضغط ديناميكي السعة
```

> **ملاحظة:** الأسهم في المخطط تعني «يعتمد على». لا توجد أي دورة تبعية (`blood map --deps`: `0 cycles`)، ولا أي اعتماد من `pkg/*` أو `apps/*/ship` على `tools/*`، ولا خلط بين مسارات `2d/` و`3d/` داخل `pkg/sim`.

---

## الثوابت المعمارية (`pkg/host` كجسر صرف)

- **الإحداثيات وعكس `Y`:** `Right-Handed, +Y Up, -Z Forward` (مطابق لمعيار `glTF`). يُعكس `Y` مرة واحدة داخل مصفوفة الإسقاط (`P[1][1] = -P[1][1]`) مع `Viewport` موجب وترتيب وجوه أمامية `CCW` (`front_face` قابل للضبط في `PipelineConfig`).
- **العمق للـ `3D` (`Reverse-Z`):** `D32_SFLOAT`، قيمة مسح العمق `0.0`، واختبار `GreaterOrEqual` (`depth_compare` قابل للضبط).
- **فصل الجسر عن اللعبة:** `pkg/host` لا يحتوي رسّامي `2D/3D` أو شيدرز أو `FrameStats` أو مفاتيح لعبة (`KEY_W..MINUS`). يُمرَّر الإدخال عبر `key_words: [u64; 8]` (`512` مفتاحاً خاماً) + `mouse_dx/dy` + `set_cursor_locked(bool)`.
- **أمان `Vulkan 1.3`:**
  - صور `depth_images[2]` و`off_images[2]` مضاعفة بعدد `ROME_MAX_FRAMES_IN_FLIGHT = 2` لمنع سباقات `WAW`.
  - حواجز `vkCmdPipelineBarrier` تلقائية عند تكرار `begin_pass` داخل نفس الإطار.
  - صف تحرير مؤجَّل `Deferred Free` مضبوط بـ `frame_epoch` بدل `vkDeviceWaitIdle` أثناء اللعب.
  - تفعيل `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT` تلقائياً مع `ROME_VK_VALIDATION=1`.
- **محاذاة البيانات:** حدود `Blood ↔ GLSL` بمضاعفات `16 B` وتجنّب `vec3` في `std430`.

---

## أرقام مقيسة (`--release` على `RX 9060 XT` + `16T`، `Blood 0.0.27`)

| البند | القياس |
| :--- | :--- |
| **مسح SIMD (`AVX2`, `100k` كيان SoA)** | `13.9 µs` (`0.139 ns/كيان`، `172.2 GB/s`، `100% loop-proved`، `traps=0` — مرجع `0.0.26`) |
| **التوازي الشرطي (`100k` Heavy Gather)** | `10.05 ms` (`1T`) ← `1.16 ms` (`16T`)، و`worker_leaks = 0` |
| **ذاكرة العالم المفتوح (`16 km × 16 km`, `164k` كيان)** | `15.9 MiB` RSS |
| **شعاع `2 km` عبر `TLAS/BLAS BVH` (2D)** | `79.4 ns/شعاع` (مرجع `0.0.26`) |
| **`apps/demo/ship` — لقطة قريبة (`3,269` كيان)** | `gather = 52 µs` · `present = 48 µs` |
| **`apps/demo/ship` — الخريطة الكاملة (`164,000` كيان)** | `sim = 1,629 µs` · `gather = 1,011 µs` · `present = 145 µs` |
| **`apps/mini/ship` (لعبة مصغّرة قابلة للعب)** | `sim = 3 µs` · `gather = 0 µs` · `present = 25 µs` |
| **فرق `SIMD` (`u64x4`) على `100k` كيان** | `70.4–307 ns` (مرجع `0.0.26`) |

### أحجام ثنائيات `release/`
| الثنائي | الحجم | الوصف |
| :--- | :---: | :--- |
| `release/rome_mini_game` | `241K` | شحن (`ZERO tools/*`) |
| `release/rome_demo` | `478K` | شحن (`ZERO tools/*`) |
| `release/rome_mini_dev` | `466K` | تطوير للوكيل (`Offscreen Vulkan` + `tools/agent`) |
| `release/rome_demo_dev` | `776K` | تطوير للوكيل (`Offscreen Vulkan` + `tools/agent`) |
| `release/rome_stress` | `200K` | شحن اختبار ضغط (مبني على `0.0.26`) |

---

## المتطلبات

- Linux مع **Blood `0.0.27`** (`blood`) و`Clang 16+`
- حزم التطوير: **`vulkan`** (`1.3+`) و**`glfw3`**
- اختياري للتحقق: **`VK_LAYER_KHRONOS_validation`** (يدعم `Synchronization Validation`)

---

## البناء والاختبار والتشغيل

### 1. التحقق الكامل والاختبارات
```sh
blood check --all-errors
blood lint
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
blood build demo.app.main --release -o release/rome_demo
blood build rome.mini.main --release -o release/rome_mini_game
blood build demo.dev.main --release -o release/rome_demo_dev
blood build rome.mini.dev.main --release -o release/rome_mini_dev
blood build rome.stress.main --release -o release/rome_stress
```

### 4. تشغيل الألعاب والتفاعل الذاتي بدون شاشة
- **نافذة حية:**
  - `./release/rome_demo` — `WASD` تحريك، عجلة الماوس/`Q`/`E`/`+`/`-` تكبير/تصغير، `Space` إيقاف مؤقت، `ESC` خروج.
  - `./release/rome_mini_game` — `WASD` حركة عبر القطاعات، ماوس + `LMB`/`Space` إطلاق، عجلة/`Q`/`E` تقريب، `ESC` خروج.
- **تطوير ذاتي للوكيل بدون شاشة (`MCP` عبر `stdio`):**
  يتحدث كل من `release/rome_mini_dev` (`9` أدوات + موردَين) و`release/rome_demo_dev` (`10` أدوات + موردَين) بروتوكول **`MCP`** القياسي عبر `stdio` ويعيد صوراً مضغوطة (`image/png` عبر `image.png_encode`) مع `structured` `PixelStats` JSON بلا `DISPLAY`/`WAYLAND_DISPLAY`.
```sh
printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"probe","version":"0.1"}}}\n{"jsonrpc":"2.0","method":"notifications/initialized"}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"capture_frame","arguments":{}}}\n' \
  | env -u DISPLAY -u WAYLAND_DISPLAY ./release/rome_mini_dev
```
*(اختبار `mcp.process.connect` داخل `tools/mcp` يختبر `release/rome_*_dev` عند وجودها ويتخطّى بأمان بعد استنساخ جديد. حزم `pkg/*` و`apps/*/ship` بلا أي تبعيات حزم Blood خارجية؛ `package.lock` تخصّ `tools/*` فقط.)*

---

## الحالة الحالية وما لم يُبنَ بعد

- **مكتمل (`v0.1` `b7c6d91` + المرحلة `A` `v0.2`):** جسر `Vulkan 1.3` صرف في `pkg/host` + `pkg/render2d` + فصل `2d/3d` + `apps/stress` + `Blood 0.0.27` (`#b574eb11`) + `tools/mcp` (`mcp`/`mcp.stdio`/`image.png_encode`/`image.diff`) مع اجتياز **`71/71` اختباراً**.
- **المراحل القادمة (راجع [ROADMAP.md](./ROADMAP.md)):**
  - المرحلة `B` (`v0.3`): خامة `RGBA8` واحدة + `Sampler` + `Quad` + `RenderTarget` واحد في `pkg/host` + `pkg/render2d` (`image.decode`).
  - المرحلة `C` (`v0.4`): `pkg/render3d` فوق `math` الرسمية (`perspective_infinite_reverse_rh`, `look_to_rh`, `DMat4`/`DQuat`) + `Mega-Buffer` + قياس `pkg/sim/3d`.
  - المرحلة `D` (`v0.5`): محمّل `glTF` (`.glb`) مباشر في الذاكرة (`image.decode`) + `Shadow Map` (وتأجيل `mmap`/`LRU`/`Slab` حتى تكبر الأصول فعلياً).
  - المرحلة `E`: `pkg/physics3d` (تقييم `R3DIANCE/blood-physics` أولاً)، `pkg/audio` (`audio.sfx`)، `Animation/Skinning`، `GPU Compute Culling`، `DrawIndirect`.

---

## الرخصة

هذا المشروع مفتوح المصدر تحت رخصة **[MIT](./LICENSE)**.

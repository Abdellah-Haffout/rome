# `Rome` Roadmap — ما بعد `v0.1` (`Blood 0.0.27`)

خارطة طريق نظيفة تبدأ من نقطة الأساس المنشورة **`v0.1`** (`b7c6d91`، رخصة `MIT`، **`Blood 0.0.27`**).  
*(السجل التفصيلي للمراحل السابقة `0أ`–`4.4` محفوظ في تاريخ `git`.)*

> **قبل أي خطوة:** تُطبَّق مهارة [`rome-step-gate`](./.agents/skills/rome-step-gate/SKILL.md) — التحقق أن كل بايت يُخزَّن أو يُحسَب له هدف واضح وأقصر مسار وتخطيط في الذاكرة وأقل كلفة استهلاك، وأن الخطوة لا تكسر المراحل اللاحقة وتحافظ على نقاء المحرك، ثم طلب تأكيد صريح قبل التنفيذ.

---

## المبادئ الثلاثة العليا

1. **النقاء العتادي أولاً (`pkg/*`):** تخطيط `SoA` متلاصق، صفر تخصيص/نسخ في الحلقات الساخنة (`@budget(max_heap_allocs: 0, max_buffer_copies: 0)`)، توازي شرطي حتمي، وجسر `Vulkan 1.3` صرف خالٍ من منطق الألعاب أو الرسّامين.
2. **أدوات تطوير قابلة للإزالة `100%` (`tools/*`):** إضافات `Static Plugins` تُركَّب في بناءات التطوير (`apps/*/dev`) وتختفي كلياً من ثنائيات الشحن (`apps/*/ship`) دون تعديل `pkg/*`.
3. **تطوير ذاتي للوكيل بدون نافذة:** لا محرر بشري مرئي ولا `patch`/`undo` للحقول الحية عبر RPC — مصدر الحقيقة الوحيد هو الكود المصدري. يتحكم الوكيل باللعبة حيّاً (`VirtualInput` عبر `InputLog`) ويراها دلالياً وبصرياً عبر `Headless Offscreen Vulkan`.

---

## خط الأساس المُنجَز (`v0.1` — `b7c6d91`)

| الطبقة / المقياس | الحالة المُتحقَّق منها على `Blood 0.0.27` (`#b574eb11`) |
| :--- | :--- |
| **الفحص والتبعيات** | `blood check --all-errors`: `ok` · `blood lint`: `0` ملاحظات · `blood map --deps`: `0` دورات · **`70/70`** اختباراً (debug مع `ROME_VK_VALIDATION=1` + `SYNC_VALIDATION=1`، و`--release`). |
| **`pkg/core` (`caps: []`)** | `Entities` (12B + `restore_raw`), `Table`/`ChunkedTable`, `DirtyBits`, `DoubleBuffer`, `FrameArena`, `SimClock`, `InputLog`, `CounterRng`, `WorldHasher`, `CommandQueue`, `parallel.blood` (`DEFAULT_MIN_WORK = 65536`, `batch = 1`, `worker_leaks = 0`). |
| **`pkg/sim` (`caps: []`)** | فصل تام بين `2d/` و`3d/` + `shared/`؛ `grid`, `sector` (`Floating Origin` + `LOD`), `hash` (`seen[16]` في `2d` + `DDA`), `bvh` (`TLAS/BLAS` + `Morton Radix Sort`). *(مسار `3d/` مختبر وحدوياً ولم يُقَس ببنشمارك بعد.)* |
| **`pkg/host` (الوحيدة بـ `ffi`)** | جسر `Vulkan 1.3 Dynamic Rendering` + `GLFW` صرف: `Windowed` و`Offscreen`، `depth_images[2]` و`off_images[2]`، حواجز `begin_pass` المتعددة، `Deferred Free`، `512` مفتاحاً (`key_words: [u64; 8]`)، `mouse_dx/dy`، `set_cursor_locked`، وتحكم كامل في `depth_compare`/`front_face`/`polygon_mode`/`viewport`/`scissor`. |
| **`pkg/render2d` (`caps: []`)** | `CircleRenderer2D` + شيدرات `2d/` فوق `RHI` العام (صفر `allow_ffi`). |
| **`tools/agent` (`caps: []`)** | `ColdMetaTable`, `@deriver ComponentSchema`, `SnapshotBuf`, `SIMD u64x4 diff`, `PickFeedbackEvent`, `verify`, `PixelStats`, **`image.png_encode` و`image.diff` الرسميتان**, `VirtualInput`, `DebugOverlay`. |
| **التطبيقات والأرقام (`--release`)** | `demo` (`164k`، `15.9 MiB` RSS): قريب `52/48 µs` · كامل `1,629 / 1,011 / 145 µs` (`478K` شحن) · `mini`: `3 / 0 / 25 µs` (`241K` شحن) · `stress`: ارتداد غير مقيد السعة (`200K` شحن، مبني على `0.0.26`). *(مراجع `0.0.26`: مسح `AVX2` `13.9 µs`، شعاع `BVH 2D` `79.4 ns`، `SIMD diff` `70.4–307 ns`.)* |

---

## المعمارية المستهدفة وهيكل المجلدات

```mermaid
flowchart TB
    subgraph Apps["apps/* — الألعاب وبناءات التطوير"]
        Demo["demo/{core,ship,dev} (164k Open World)"]
        Mini["mini/{core,ship,dev} (Playable Mini-Game)"]
        Stress["stress/{core,ship} (Wall-Bounce Stress)"]
    end

    subgraph Tools["tools/* — إضافات تطوير اختيارية (تُزال 100% عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [])"]
        Mcp["tools/mcp (مخطط — المرحلة A)"]
    end

    subgraph Engine["pkg/* — المحرك الخالص"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — فصل 2d/ و 3d/"]
        Host["pkg/host (rome.host — الوحيدة بـ ffi)"]
        R2D["pkg/render2d (caps: [])"]
        R3D["pkg/render3d (مخطط — المرحلة C)"]
        Assets["pkg/assets (مخطط — المرحلة D)"]
    end

    Demo --> Core
    Demo --> Sim
    Demo --> R2D
    Demo --> Agent
    Mini --> Core
    Mini --> Sim
    Mini --> R2D
    Mini --> Agent
    Mini -.-> Mcp
    Stress --> Core
    Stress --> R2D
    Mcp -.-> Agent
    Agent --> Core
    R2D --> Host
    R3D -.-> Host
    R3D -.-> Sim
    Assets -.-> Core
    Sim --> Core
```

*(الخطوط المتقطعة = حزم مخطَّطة في المراحل القادمة. صفر سهم من `pkg/*` أو `apps/*/ship` نحو `tools/*`.)*

---

## الثوابت الهندسية الدائمة

- **نظام الإحداثيات وعكس `Y`:** `Right-Handed, +Y Up, -Z Forward` (مطابق لـ `glTF`). يُعكَس `Y` مرة واحدة داخل مصفوفة الإسقاط (`P[1][1] = -P[1][1]`) مع `Viewport` موجب الارتفاع وترتيب وجوه أمامية **`CCW`**.
- **العمق للـ `3D` (`Reverse-Z`):** `D32_SFLOAT`، قيمة مسح العمق **`0.0`**، واختبار **`GreaterOrEqual`**.
- **حدود `Blood ↔ GLSL`:** مضاعفات **`16 B`** وتجنّب `vec3` في `std430`.
- **عقد `pkg/host`:** لا رسّامي `2D/3D`، لا شيدرز، لا `FrameStats`، لا مفاتيح لعبة في C. تزامن `RenderTarget` بسيط وآلي داخل C (`ATTACHMENT ↔ SHADER_READ`) — بلا `Render Graph` عام مبكراً. يُؤجَّل `Command Stream` / `DrawIndirect` حتى وجود مئات الـ `draw calls` فعلياً.
- **الحتمية والتوازي:** `SimClock` (`u64` نانوثانية) + `InputLog` + `f32x8.fma`/`std.f32.fma` + `parallel.blood` بعتبة عمل `65536`.
- **استثمار حزم `Blood 0.0.27` النقية (`[pure]`):** نستخدم الحزم الرسمية الجاهزة (`mcp*`, `image`, `math`, `text.font`, `lz4`, `verify`, `noise`, `color`, `audio.sfx`) **فقط** في الطبقة المناسبة لها حيث تُستهلك فعلياً بأقل مجهود — بلا تلويث `pkg/core` أو `pkg/sim` أو `pkg/host`، وبلا `crypto`/`tls` غير المدقَّقة.

---

## توضيح السياسات المجازية (المعنى الهندسي الدقيق)

- **«المستهلك الحي»:** لا يعني اشتراط وجود لعبة مكتملة قبل بناء أي ميزة؛ بل يعني أن **كل بايت يُخزَّن أو يُحسَب يجب أن يكون له هدف واضح، وأقصر مسار وتخطيط في الذاكرة، ويُستهلك بأقل مجهود** (صفر حقول ميتة، صفر نسخ وسيطة، صفر تجريدات بلا استخدام، وصفر عمل أثناء الخمول).
- **«لا للبطاطة الست»:** مجاز لعدم دفع كلفة تزامن الخيوط على أحمال صغيرة يتفوّق فيها مسار `SIMD` واحد — وليس حظراً مطلقاً للتوازي.
- **«`Zero Editor`»:** منع محرر بشري مرئي وRPC لتعديل حقول المشهد حياً (`patch`/`undo`) — لا منع أدوات الرؤية والتشخيص (`MCP`, `Offscreen Vulkan`, `DebugOverlay`) داخل `tools/*`.
- **«جسر صرف (`pkg/host`)»:** منع منطق الألعاب والشيدرز داخل C — لا منع إضافة قدرات GPU عامة (`Textures`, `Samplers`, `RenderTargets`, `Mesh buffers`).
- **«نواة مستقرة (مجمّدة نسبياً)»:** عدم إعادة كتابة `pkg/core`/`pkg/sim` بلا سبب معماري أو قياسي — لا منع التوسيع النظيف عند الحاجة.

---

## المراحل القادمة (تُسار خطوةً فوق سابقتها)

### المرحلة A (`v0.2`) — أدوات الوكيل القياسية (`tools/mcp`) ✅ مكتملة ومُنظَّفة
**الهدف:** استبدال `NDJSON` و`PNG`/`diff` اليدوية بالحزم الرسمية (`mcp*` و`image`).
- [x] `tools/mcp` (`rome.mcp`, `caps: [.Stdio]`) فوق `mcp`/`mcp.stdio`/`jsonrpc` (وبدون `HTTP`/`TLS`/`OAuth`) مع تشفير `JSON` واحد مباشر عبر `mcp.JsonValue.from_typed` (صفر إعادة تحليل، صفر إخفاء للأخطاء).
- [x] `tools/agent` (`caps: []`) تعتمد **`image`** الرسمية (`image.png_encode` **`154×` أصغر وأسرع** من `store-DEFLATE` القديم + `image.diff`)، مع حذف `crc32_ieee` و`adler32_bytes` و`encode_rgba_png` و`serve_stdio_ndjson` و`parse_rpc_line` و`s.png_buf` (`~1.8 MB`) وفرع `out_path` الميت.
- [x] ربط **`apps/mini/dev`** (`9` أدوات + موردَين) و**`apps/demo/dev`** (`10` أدوات + موردَين) وإزالة `handle_rpc`/`handle_rpc_gfx`/`rpc.blood` الميتة.
- **بوابة العبور:**
  - [x] اختبارات **`mcp.testing.Pair`** و**`mcp.process.connect`** (يتخطى بأمان عند غياب `release/` بعد `git clone` نظيف، ويفحص عند وجودها: `tools/list`, `step_input`/`step`, `capture_frame`, `resources/read`, `unknown tool`, وخلوّ `stderr` من `VUID-`/`SYNC-HAZARD`).
  - [x] `0` تبعية من `pkg/*` أو `apps/*/ship` نحو `tools/*` عبر `blood map --deps` (`skipped=0`)، `blood lint`: `0` ملاحظات، وبقاء ثنائيات الشحن كما هي (`241K`/`478K`).

### المرحلة B (`v0.3`) — خامة واحدة و`RenderTarget` واحد (`Textures + RenderTarget`)
**الهدف:** كسر حاجز الدوائر اللونية نحو خامات وسبرايتات بأصغر تصميم `Vulkan 1.3` نظيف (بلا `Bindless` معقد بمصفوفات ضخمة مبكراً).
- [ ] إضافة `pkg/host/c/rome_vk_texture.c` (خامة `RGBA8`/`SRGB` + `Sampler` + `RenderTarget` واحد مع حاجز `ATTACHMENT ↔ SHADER_READ` آلي داخل C، **بلا `Render Graph`**).
- [ ] توسيع `pkg/render2d` لدعم `Textured Quads / Sprites` مع فك صور عبر **`image.decode`** (لا `stb_image.h`).
- [ ] التحقق العملي داخل `apps/mini` (سبرايتات أو HUD بسيط) وتوثيق قياس الزمن والذاكرة.
- **بوابة العبور:** `0` أخطاء و`0` `SYNC-HAZARD` تحت `ROME_VK_SYNC_VALIDATION=1`، وتحقق بصري ذاتي عبر `MCP` + `image.diff` (`pixel_hash` كمرجع محلي لنفس `RADV` فقط).

### المرحلة C (`v0.4`) — مشهد `3D` مقيس فوق `math` الرسمية (`pkg/sim/3d` + `pkg/render3d`)
**الهدف:** إثبات مسار `3D` كامل ومقيس على `RX 9060 XT` بعزل تام عن `2d/` — **بلا إعادة اختراع رياضيات الكاميرا أو توسيع `pkg/sim/3d/` بلا مستهلك**.
- [ ] تأسيس **`pkg/render3d`** فوق حزمة **`math`** الرسمية مباشرة: **`math.Mat4.perspective_infinite_reverse_rh`** + **`look_to_rh`** + **`orthographic_rh_zo`** + **`DMat4`/`DQuat`** (`Floating Origin` + `Reverse-Z` + عكس `Y` الوحيد و`CCW`) + `Mega-Buffer` (Vertex/Index) + كاميرا حرة (`mouse_dx/dy` + `cursor_locked`).
- [ ] عند بدء استهلاك `pkg/sim/3d`: تعميم `seen[16]` على `hash3d` + `Frustum3D` + بنشمارك `open_world_3d` مقيس.
- [ ] مشهد `3D` حي بسيط يختبره الوكيل عبر `MCP` + `Offscreen Vulkan`.
- **بوابة العبور:** أرقام `--release` موثّقة لـ `hash3d`/`Bvh3D`/`Frustum3D` + `Mega-Buffer`، `0` `SYNC-HAZARD`، واجتياز التحقق البصري للـ `Reverse-Z` والـ winding.

### المرحلة D (`v0.5`) — تحميل `glTF` (`.glb`) المباشر والظلال (`pkg/assets` + `Shadow Map`)
**الهدف:** تحميل أصول `3D` حقيقية وخامات ببساطة وموثوقية (**يُؤجَّل `mmap` + `AccessAdvice` + `LRU` + `Slab` حتى تكبر الأصول فعلياً لتتجاوز سعة التحميل المباشر**).
- [ ] مراجعة `sgl-blood` / `nako-renderer` للاستلهام فقط ثم بناء محمّل **`glTF` (`.glb`)** مباشر في الذاكرة + خامات عبر `image.decode`.
- [ ] `Shadow Map` أولي (مع إمكانية تقييم `text.font` الرسمية لنصوص HUD/Debug و`lz4` عند الحاجة).
- **بوابة العبور:** قياس زمن التحميل والإطار، وفحص بصري للظلال والخامات عبر `MCP`.

### المرحلة E — توسّعات تالية (باستخدام المكتبات الرسمية قبل اليدوي)
> تُنفَّذ بأقصر مسار بيانات وبلا تجريدات زائدة:
- **`pkg/physics3d`** (تقييم `R3DIANCE/blood-physics` أولاً قبل أي كتابة يدوية).
- **`pkg/audio`** على خيط مستقل (باستخدام `audio` / `audio.sfx` الرسمية).
- **`Animation / Skinning`**.
- **`mmap` + `LRU` + `Slab`** (فقط عندما تتجاوز الأصول الفعلية التحميل المباشر في الذاكرة).
- **`GPU Compute Culling` / `GPU ID-Buffer`** (عندما تتفوّق على `BVH` في CPU بالقياس).
- **`Command Stream` / `DrawIndirect`** (عندما يبرّر عدد الـ `draw calls` ذلك بالقياس).

---

## ممنوعات دائمة

لا محرر بشري مرئي ولا `patch`/`undo` لتعديل الحقول الحية عبر RPC، لا كود وكيل أو `PNG` أو أدوات تطوير داخل `pkg/*`، لا تبعية من `pkg/*` أو `apps/*/ship` نحو `tools/*`، لا خلط بين مسارات `2d/` و`3d/`، لا `allow_ffi` خارج `pkg/host`، لا `Render Graph` عام مبكراً، لا `dyn`/`TypeId` أو مُجدول Bevy وقت التشغيل، لا توازي للأحمال الصغيرة (`< 65536` عمل خفيف)، لا `str`/`JSON`/`f64` في الجداول الساخنة، لا ساعة نظام أو `tick` ثابت داخل المحرك، لا `crypto`/`tls` غير مدقَّقة في مسار الأدوات المحلية، ولا ادعاء أداء بلا قياس فعلي.

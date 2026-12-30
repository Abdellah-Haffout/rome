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
        Stress3D["stress3d/{core,ship} (4.2M 3D @ 29 FPS)"]
        Scene3D["scene3d/{core,ship,dev} (10km 3D + glTF + Shadows)"]
    end

    subgraph Examples["examples/* — أمثلة المستهلكين (ملف واحد، صفر tools/*)"]
        ExPbr["pbr_showcase (PBR + Parent→Child)"]
        ExPhys["physics_audio_3d (Box3D + Audio + PBR)"]
        Ex2D["sandbox_2d (ECS + SIMD + Sprites)"]
        ExSiege["siege_3d (لعبة 3D مكتملة: PBR + Box3D + Audio + UI)"]
    end

    subgraph Tools["tools/* — إضافات تطوير اختيارية (تُزال 100% عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [])"]
        Mcp["tools/mcp (rome.mcp, caps: [.Stdio])"]
    end

    subgraph Engine["pkg/* — المحرك الخالص"]
        Core["pkg/core (rome.core, caps: [])"]
        Sim["pkg/sim (rome.sim, caps: []) — فصل 2d/ و 3d/"]
        Host["pkg/host (rome.host — الوحيدة بـ ffi)"]
        R2D["pkg/render2d (caps: [])"]
        UI["pkg/ui (rome.ui, caps: [], text.font)"]
        R3D["pkg/render3d (caps: [] — Forward PBR + Shadows)"]
        Assets["pkg/assets (caps: [], image — glTF + PBR + Hierarchy)"]
        Audio["pkg/audio (caps: [], audio.sfx)"]
        Phys["third_party/blood-physics (physics3, MIT)"]
    end

    Demo --> Core
    Demo --> Sim
    Demo --> R2D
    Demo --> Agent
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
    Mcp --> Agent
    Agent --> Core
    UI --> R2D
    UI --> Host
    R2D --> Host
    R3D --> Host
    Audio --> Host
    Sim --> Core
```

*(صفر سهم من `pkg/*` أو `examples/*` أو `apps/*/ship` نحو `tools/*`.)*

---

## الثوابت الهندسية الدائمة

- **نظام الإحداثيات وعكس `Y`:** `Right-Handed, +Y Up, -Z Forward` (مطابق لـ `glTF`). يُعكَس `Y` مرة واحدة داخل مصفوفة الإسقاط (`P[1][1] = -P[1][1]`) مع `Viewport` موجب الارتفاع وترتيب وجوه أمامية **`CCW`**.
- **العمق للـ `3D` (`Reverse-Z`):** `D32_SFLOAT`، قيمة مسح العمق **`0.0`**، واختبار **`GreaterOrEqual`**.
- **حدود `Blood ↔ GLSL`:** مضاعفات **`16 B`** وتجنّب `vec3` في `std430`.
- **عقد `pkg/host` الدائم (خالٍ من أي شيدر أو منطق لعبة):**
  - `Global Bindless Set 0` (`binding 0` = `texture2D[1024]`، `binding 1` = `sampler[32]`، `UPDATE_AFTER_BIND | PARTIALLY_BOUND`، `bindless_sets[2]`) + `VkPipelineLayout` واحد مشترك (`128 B` push constants).
  - `Buffer Device Address` (`BDA` مع `shaderInt64 = VK_TRUE`، `rome_gfx_get_buffer_address`).
  - `PassDesc` موحّد (`0..4` مرفقات لون `MRT` أو `depth-only` — سطح أو خامة — مع انتقال آلي `ATTACHMENT ↔ SHADER_READ_ONLY_OPTIMAL` داخل C بلا `Render Graph` عام مبكراً).
  - **بقاء القوالب داخل `pkg/`:** تبقى `pkg/render2d` (و`pkg/render3d` لاحقاً) داخل `pkg/` كقوالب محرك جاهزة، بينما يملك كاتب اللعبة في `apps/` حرية تمرير شيدراته `SPIR-V` الخاصة مباشرة إلى `pkg/host` دون لمس سطر C واحد.
  - يُؤجَّل `Command Stream` / `DrawIndirect` حتى وجود مئات الـ `draw calls` فعلياً.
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

### المرحلة B (`v0.3`) — العقد الدائم في `pkg/host` (`Bindless + BDA + PassDesc`) وقالب `SpriteRenderer2D` ✅ مكتملة
**الهدف:** استقرار دائم ومحايد للشيدرات في `pkg/host` يسمح بكتابة آلاف الشيدرات المخصصة في `apps/` وتمريرها دون تعديل C، مع **بقاء `pkg/render2d` داخل `pkg/` كقالب جاهز بلا تبعيات خارجية**.
- [x] `pkg/host/c/rome_vk_texture.c` + تحديث `rome_vk_device.c`/`rome_vk_rhi.c`/`pkg/host/rhi/*`:
  - `Global Bindless Set 0` (`texture2D[1024]`, `sampler[32]`, `UPDATE_AFTER_BIND | PARTIALLY_BOUND`, `bindless_sets[2]`) + `VkPipelineLayout` مشترك (`128 B` push constants).
  - `Buffer Device Address` (`BDA`) مع `shaderInt64 = VK_TRUE` ودالة `get_buffer_address`، وتفعيل `shaderDemoteToHelperInvocation = VK_TRUE` لشيدرات `glslc --target-env=vulkan1.3`.
  - حوض عام لـ `Textures` و`Samplers` (`RGBA8_UNORM`, `RGBA8_SRGB`, `R8_UNORM`, `RG16_FLOAT`, `RGBA16_FLOAT`, `D32_SFLOAT`، `PER_FRAME`، وتحرير مؤجل للـ descriptors).
  - `begin_pass_desc` الموحّد (`0..4` مرفقات لون `MRT` + عمق اختياري أو `depth-only` + `CLEAR`/`LOAD`/`DONT_CARE` وانتقال آلي `ATTACHMENT → SHADER_READ_ONLY_OPTIMAL` عند `end_pass`).
- [x] اختبار GPU حقيقي (`glslc --target-env=vulkan1.3 -O`): `Bindless Set 0` + `BDA` + `MRT (2 RT)` + `D32_SFLOAT depth-only` + `Deferred Free` + قراءة خلفية `RGBA8`.
- [x] قالب `SpriteRenderer2D` (`pkg/render2d/sprite2d.blood`, `48 B` للمثيل، نداء رسم واحد لكل الخامات عبر `Bindless Set 0`، و`record_in_pass` لدمج الدوائر والسبرايتات في ممر واحد) — يبقى `pkg/render2d` بتبعية `rome.host` فقط (صفر `image` في `demo`/`stress`).
- [x] فك أيقونة `SHIP_ICON_PNG` (`169 B`) عبر **`image.decode`** الرسمية داخل `apps/mini/ship` و`apps/mini/dev` مع تحقق GPU لاتجاه الـ PNG ودورانها وتلاشي الألفا وتطابق `sRGB`.
- **بوابة العبور:** `0` أخطاء `VUID-` و`0` `SYNC-HAZARD` تحت `ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1`، `blood lint`: `0`، `0` تبعيات ممنوعة. *(متحقَّق بالكامل.)*

### المرحلة C (`v0.4`) — مشهد `3D` مقيس فوق `math` الرسمية (`pkg/sim/3d` + `pkg/render3d`) ✅ مكتملة
**الهدف:** إثبات مسار `3D` كامل ومقيس على `RX 9060 XT` بعزل تام عن `2d/` — **بلا إعادة اختراع رياضيات الكاميرا أو توسيع `pkg/sim/3d/` بلا مستهلك**.
- [x] **`C.1`** تأسيس **`pkg/render3d`** (`caps: []`، تبعيات `rome.host` + `math` الرسمية `[pure]` فقط، صفر تعديل C في `pkg/host`):
  - `Camera3D` (`Floating Origin` `f64` + **`math.Mat4.perspective_infinite_reverse_rh`** + **`look_to_rh`** + عكس `Y` الوحيد `P[1][1] = -P[1][1]`).
  - `MegaBuffer3D` (`32 B` `Vertex3D` + فهارس `u32` موحّدة: `unit_plane`, `unit_cube`, `octahedron` بترتيب RH `CCW`).
  - `MeshRenderer3D` (`80 B` `std430` عبر `BDA` مزدوج الإطار + `96 B` push constants محزومة بالبايتات الخام + `Bindless Set 0` + `CULL_BACK` + `FRONT_FACE_CCW` + `Reverse-Z GREATER_OR_EQUAL`).
  - مشهد **`apps/scene3d/{core,ship,dev}`** عند نقطة ارتكاز `10 km` (`10000, 0, 0`): زوج حجب `Reverse-Z` (أحمر قريب أمام أزرق بعيد)، محاور `RGB`، برج بعيد `450 m`، و`36` عموداً + `36` مثمنات طافية دوّارة مع كاميرا حرة (`mouse_dx/dy` + `cursor_locked`) وخادم `MCP`.
- [x] **`C.2`** توسيع `pkg/sim/3d` بما يستهلكه المشهد فعلياً + بنشمارك `open_world_3d` مقيس على `--release` (`100,000` عنصر `3D`):
  - **`Frustum3D`** (`pkg/sim/3d/frustum3d.blood`, `caps: []`, صفر تبعيات): استخراج Gribb-Hartmann لـ **Vulkan Infinite Reverse-Z** (`Near = row3 - row2`, `Far = row2`) + `p-vertex AABB` + `sphere` — مدمج في `apps/scene3d/{ship,dev}` (يقص **`78/78`** كائناً عند الدوران `180°`).
  - **قياس `seen[32]` على `hash3d` (رفض بالقياس!):** قبل `seen[32]` = **`274 ns`** · بعد `seen[32]` = **`388–392 ns`** (`+42%` أبطأ بسبب المسح الخطي على `27` خلية مقابل ندرة التصادمات!). أُبقِي مسار `floor_cell_3d` الأصلي الأسرع.
  - **أرقام `open_world_3d` (`100k`, `--release`):** `hash3d`: بناء `2,213 µs` / استعلام `274 ns` · `bvh3d`: بناء `4,646 µs` / شعاع `2,650 ns` (`1,901/2,000` إصابة) · `Frustum3D`: قص `100k` كرة في **`120 µs`** (`1.2 ns`/كرة، `25,366` مرئياً).
- **بوابة العبور:** ✅ مكتملة (`0` `VUID-`، `0` `SYNC-HAZARD`، `0` `lint`، أرقام `--release` موثَّقة).

### المرحلة D (`v0.5`) — تحميل `glTF` (`.glb`) المباشر والظلال (`pkg/assets` + `Shadow Map` + `Mipmaps`) ✅ مكتملة
**الهدف:** تحميل أصول `3D` حقيقية وخامات ببساطة وموثوقية + ظلال حقيقية + إزالة التموّج البصري (**يُؤجَّل `mmap` + `AccessAdvice` + `LRU` + `Slab`، و`PBR` metallic-roughness/normal maps، و`text.font`، و`lz4`، و`skinning`** حتى وجود حاجة فعلية).
- [x] إضافة جراحية غير كاسرة في `pkg/host`: راية **`TEX_GEN_MIPS`** (`vkCmdBlitImage` لسلسلة mipmaps كاملة) + تفعيل **`samplerAnisotropy`** (`<= 8.0` على `FILTER_LINEAR`, `maxLod = VK_LOD_CLAMP_NONE`) للقضاء على تموّج لوحة الشطرنج في المسافات البعيدة.
- [x] **`pkg/assets`** (`rome.assets`, `caps: []`, تبعية وحيدة: `image` الرسمية — **بقاء `pkg/render2d` و`pkg/render3d` بلا تبعية `image`**): محمّل **`glTF 2.0` (`.glb`)** نقي في الذاكرة عبر **`std.json.Cursor`** (`zero-DOM`) + `image.decode`؛ يدعم `POSITION`, `NORMAL` (مع توليد flat normal تلقائياً عند الغياب), `TEXCOORD_0`, فهارس `u8`/`u16`/`u32`, `baseColorFactor`, `baseColorTexture` المضمَّنة، و`node TRS`.
- [x] ترقية **`pkg/render3d`**: نقل `vp`, `light_vp`, `sun_dir_ambient`, ومعرّفات الظل/الـ sampler إلى **`FrameUniforms3D` (`160 B` `BDA` مزدوج الإطار)** وتقليص `push constants` إلى **`16 B`** دائمة (`frame_bda`, `instances_bda`)؛ إضافة **`Shadow Map` (`2048×2048 D32_SFLOAT`, `depth-only` pass)** مع **`3×3 PCF`** في `mesh3d.frag` و`MegaBuffer3D.append_raw`.
- [x] دمج مجسّم `.glb` مضمَّن فعلياً (`SAMPLE_CRATE_GLB`, `2,488 B` مع خامة `PNG 64×64` بحجم `681 B`) داخل **`apps/scene3d/{core,ship,dev}`** (3 صناديق مكدَّسة دون حجب محاور `RGB`) مع تمرير `Shadow Pass` ثم `Reverse-Z Main Pass`.
- **بوابة العبور (أرقام مُقاسة على `RX 9060 XT` / `--release`):**
  - [x] **`81/81` اختباراً ناجحاً** (`debug` مع `ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1` و`0` أخطاء `VUID-`/`SYNC-HAZARD`، و`--release`) · `blood lint`: **`0` ملاحظات** · `blood map --deps`: `0` تبعيات ممنوعة.
  - [x] الأداء (`640×360` عبر `MCP`): `glb_load_us = 77 µs` · `shadow_us = 8–35 µs` (حالة مستقرة) · `render_us = 208–600 µs` (تمرير الظل + التمرير الرئيسي + قراءة خلفية `RGBA8`).
  - [x] أحجام ثنائيات `--release`: `rome_demo` **`491K`** (`+1K`) · `rome_stress` **`192K`** (`+2K`) · `rome_stress3d` **`477K`** (`+2K`) · `rome_mini_game` **`1.1M`** · `rome_scene3d` **`1.1M`** (`175K → 1.1M` بسبب ربط `image.decode` عبر `pkg/assets`) · `rome_scene3d_dev` **`1.7M`** (`905K → 1.7M`).
  - [x] فحص بصري عبر `MCP`: صناديق `.glb` حادة الخامة ومكدّسة، ظلال `3×3 PCF` ناعمة على الأرض وفوق الصندوق السفلي بلا acne أو peter-panning، واختفاء تموّج الشطرنج البعيد، وبقاء محاور `RGB` مكشوفة بالكامل (`82` مثيلاً إجمالاً، `81` مقصوصة عند الدوران `180°`).

### المرحلة E — الفيزياء، الصوت، والتوسّعات التالية (باستخدام المكتبات الرسمية/المجتمعية قبل اليدوي)

#### `E.1` — فيزياء `3D` عبر `R3DIANCE/blood-physics` (`v0.4.1`, MIT, Box3D) ✅ مكتملة (`87d01be`)
- [x] اختبار ترقية `core` (`physics`) + `physics3` (`592 KB`، `caps: []`، صفر `FFI`) من `Blood 0.0.23` إلى `0.0.27` بصفر تعديل كود (`121/121` debug، `67/67` `physics3` `--release`).
- [x] `vendor` نظيف داخل `third_party/blood-physics/` (مع `LICENSE` و`THIRD_PARTY.md` و`NOTICE.md` لأن `v0.4.1` يثبّت `toolchain: "0.0.23"` فيمنع `blood pkg add` جلبه بعيداً) وربطه فقط في `apps/scene3d/core` عبر `source: .Path` (صفر أثر على `pkg/*` أو `demo`/`mini`/`stress`/`stress3d`).
- [x] `apps/scene3d`: يعمل `physics3.World` في إحداثيات `f32` محلية (`y = 0.0` سطح الأرض) مع رفع `WORLD_ANCHOR_X = 10000.0` في `f64` للعرض؛ `5` صناديق `.glb` ديناميكية بدوران `math.Quat` كامل وتكدس ونوم (`Space` ركل، `R` إعادة إسقاط) وكشف أحداث `hit_speed` و`tag = Entity`.
- **بنشمارك `physics3` الفعلي (`--release`, `AMD Ryzen 7 7800X3D 8C/16T`, `60 Hz`, `4 substeps`, تطابق `hash` `100%` عبر `1T=8T=16T`):**
  - `large_pyramid` (`4,096` جسم / `12,105` تلامس): `1T = 3,519 µs` · **`8T = 991 µs`** · `16T = 1,196 µs` (`16.2 MB`, `0 allocs` في `1T`).
  - `many_pyramids` (`10,781` جسم / `28,420` تلامس): `1T = 8,515 µs` · **`8T = 2,216 µs`** · `16T = 2,351 µs` (`37.6 MB`).
  - `joint_grid` (`10,000` جسم / `19,800` مفصل): `1T = 8,760 µs` · **`8T = 1,962 µs`** · `16T = 2,239 µs`.
  - `washer` (`8,002` جسم): `1T = 10,048 µs` · `8T = 3,029 µs` · **`16T = 2,942 µs`**.
  - `mix` (`5,001` جسم): `1T = 6,333 µs` · **`8T = 1,695 µs`** · `16T = 1,850 µs`.
  - `heights` / `mesh` (`5,001` جسم فوق تضاريس `80k` مثلث): `1T = 6,852 / 6,867 µs` · **`8T = 1,900 / 1,930 µs`**.
  - `sleep` (`10,126` جسم نائم): `p50 = 0.22 µs` (`1T`), `mean = 69.3 µs` (`8T`). · `rays` (`60 m`): **`1.81 µs`/شعاع**.
- **بوابة العبور:** `blood lint pkg tools apps`: `0` · `0` `VUID-`/`SYNC-HAZARD` · `scene3d` (`MCP`): `physics_us = 11 µs` (ارتطام)، `2 µs` (نوم `4/5`)، `total_hit_events = 29`، `83/83` مقصوصة عند `180°`. · `rome_scene3d`: `1.1M → 1.4M` (`+~300 KB`).

#### `E.2` — الصوت الخالص (`pkg/audio` + جسر `dlopen` غير حاجز في `pkg/host`) ✅ مكتملة
- [x] `pkg/host/c/rome_audio.{h,c}` + `pkg/host/audio/audio.blood` (`NativeAudio` / `NullAudio`): حلقة `lock-free SPSC` (`16,384` إطار ستيريو `f32 @ 48 kHz`) على خيط `pthread` مستقل بتحميل **`dlopen("libpulse-simple.so.0")`** وقت التشغيل (يبقى `pkg/host` الحزمة الوحيدة بـ `allow_ffi: true`، و`ldd` خالٍ من أي ربط إلزامي بـ PulseAudio/PipeWire/ALSA، مع تراجع صامت تلقائي في `Offscreen/MCP`).
- [x] `pkg/audio` (`rome.audio`, `caps: []`): توليف مسبق مرة واحدة عبر **`audio`** و**`audio.sfx`** الرسميتين (`0.1.0`: `ModalMaterial.Wood` + `sub_lock` + `whoosh`)، ومازج ستيريو مكاني (`16` صوتاً، تخفيت مسافة، `equal-power panning`، تحديد ذروة `[-0.98, +0.98]`، صفر تخصيص في `play_*`/`mix_*`).
- [x] ربط `apps/scene3d/{ship,dev}` بأحداث `physics3.events.hits` (صوت ركل مع `Space`، وتشغيل `NullAudio` رأسياً في `dev` لقياس `audio_events`, `audio_active_voices`, `audio_peak`, `audio_mix_us`).
- **بوابة العبور:** `ok: check` · `blood lint pkg tools apps`: `0` · `0` `VUID-`/`SYNC-HAZARD` على `audio` و`scene3d` · **`158/158`** اختباراً ناجحاً في `--release` · `MCP` (`tick 50`: `hits=10 / audio_ev=10 / voices=7 / mix_us=11 µs`؛ `tick 210`: `29/29 / voices=0 / mix_us=1 µs`). · أحجام `release/`: `rome_demo` `491K` (`+0 B`), `rome_stress` `192K` (`+0 B`), `rome_stress3d` `477K` (`+0 B`), `rome_scene3d` **`1.5M`** (`+~100 KB`), `rome_scene3d_dev` **`2.1M`** (`+~100 KB`).

#### `E.3a` — `Forward PBR`، علاقات `Parent → Child`، تقوية النواة، وأمثلة المستهلكين (`examples/*`) ✅ مكتملة (`52b8a4e` · `0ca45b4`)
- [x] **تقوية `pkg/*` و`BUF_STATIC` (`52b8a4e`):**
  - `pkg/host`: إضافة راية **`BUF_STATIC`** (`VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT` صرفة تُرفَع عبر staging copy) وتفعيلها لـ `MegaBuffer3D` في `pkg/render3d` مع اختبار `Sync Validation`.
  - `pkg/core`: تصفير `scratch_u64`/`scratch_f32` عند إعادة استخدام الكتل في `ChunkedTable`، وحماية فيضان `FrameArena.alloc_bytes` و`InputLog.push_tick`.
  - `pkg/audio`: منحنى `soft_clip` مستمر `C1` شفاف ضمن `[-0.70, +0.70]`، إزالة التكرار عبر `mix_voice_into`، وإضافة `AudioMixer.reset()` بصفر تخصيص.
  - `pkg/assets`: فحوص فيضان `checked_add_u64`/`checked_mul_u64`، فك تكرار صور `source` المشتركة، وترقية توليد المتجهات العمودية إلى `compute_area_weighted_normals_if_missing`.
- [x] **`Forward PBR` + `Parent → Child` (`0ca45b4`):**
  - `pkg/assets`: قراءة `metallicFactor`, `roughnessFactor`, `metallicRoughnessTexture`, `normalTexture`, `normalScale`، وعقد `GlbNode` (`matrix`, `children`, `scene_roots`, `local_matrix()`, وحساب `compute_world_matrices()` التكراري المقاوم للدورات).
  - `pkg/render3d`: ترقية الشيدر إلى **`Cook-Torrance GGX PBR`** + `srgb_to_linear` + `normalTexture` عبر إطار cotangent (`dFdx/dFdy` مصحَّح لمحور `Y` في Vulkan) + إضاءة محيطية نصف كروية بـ Fresnel + **`ACES` filmic tonemapping** + ظلال `3×3 PCF` — الكل محزوم داخل الكلمتين `18..19` غير المستعملتين من `Instance3D` (بقاء `Instance3D = 80 B` و`Vertex3D = 32 B` بصفر زيادة عرض حزمة) عبر `PbrMaterial` و`push_instance_pbr`.
- [x] **أمثلة المستهلكين المباشرة (`examples/*`، مجلد واحد / ملف واحد، صفر `tools/*`):**
  - `examples/pbr_showcase`: معرض مواد PBR + هيكل `Parent → Child` دوّار + اختبار GPU فعلي يثبت انحراف إضاءة `normalTexture`.
  - `examples/physics_audio_3d`: برج `Box3D` + قاذف كتل + صوت مكاني `pkg/audio` + `PBR` + `Frustum3D` (`PresentMode.Fifo`).
  - `examples/sandbox_2d`: `Entities` + `ChunkedTable` + `SimClock` + `parallel` `f32x8.fma` + رسم `CircleRenderer2D` و`SpriteRenderer2D` في ممر واحد عبر `Bindless Set 0`.
- **بوابة العبور:** `ok: check` · `blood lint pkg tools apps examples`: `0` · **`166/166`** اختباراً ناجحاً (`debug` مع `ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1` و`0` `VUID-`/`SYNC-HAZARD`، و`--release`).

#### `E.3b` — واجهة `HUD` والنصوص (`pkg/ui` فوق `text.font` الرسمية و`SpriteRenderer2D`) ✅ مكتملة
- [x] **`pkg/ui` (`rome.ui`, `caps: []`، تبعيات: `rome.host` + `rome.render2d` + `text.font` الرسمية `[pure]`):**
  - `pkg/ui/atlas.blood` (`FontAtlasData`, `FontAtlas`, `GlyphMetrics`, `TextBounds`): مرسمة مسح تحليلي مضادة للتعرّج (`analytical signed-area scanline rasterizer`) فوق `text.font.OutlineSink` (`move_to`/`line_to`/`quad_to`/`cubic_to`/`close`)، تحزم محارف `ASCII 32..126` + كتلة بيضاء `4×4` لمستطيلات HUD + جدول kerning ثنائي O(1) داخل خامة `RGBA8_SRGB` واحدة خالية من الهالات الداكنة `(255, 255, 255, alpha)` بتوسّع آلي (`256² → 2048²`)، إضافةً إلى خط بكسل مدمج **`builtin_5x7`** بلا أي ملفات خارجية.
  - `pkg/ui/hud.blood` (`HudRenderer`): غلاف شاشة رقيق فوق `SpriteRenderer2D` بإحداثيات بكسل من الزاوية العلوية اليسرى (`begin`, `draw_rect`, `draw_rect_outline`, `draw_text`, `draw_text_shadow`, `draw_text_centered`, `measure_text`, `upload_queued`, `record_in_pass`, `render_overlay_pass` مع `load_flags = 0u32`) — **صفر شيدر جديد، صفر تعديل C في `pkg/host`، نداء رسم واحد مُثنّى لكل المستطيلات والنصوص، وصفر تخصيص في مسار الرسم الساخن** (يقبل `str` مباشرة أو شرائح `[u8]` ديناميكية معاد استخدامها).
- **بوابة العبور:** `ok: check` · `blood lint pkg tools apps examples`: `0` · `blood map --deps`: `0` تبعيات ممنوعة و`0` دورات · **`169/169`** اختباراً ناجحاً (`debug` مع `ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1` و`--release`) + تحقق GPU وبصري مباشر على `RX 9060 XT` (`AdwaitaSans-Regular.ttf` `32 px` مضاد للتعرّج + `builtin_5x7` فوق سطح `3D` ذي عمق في ممر مدمج وممر overlay مستقل بـ `0` `VUID-`/`SYNC-HAZARD`).

#### `E.4` — لعبة `3D` صغيرة مكتملة في `examples/siege_3d` (`Siege 3D`) ✅ مكتملة
- [x] **`examples/siege_3d/{package.blood, main.blood}`** (مجلد واحد / ملف واحد، صفر `tools/*`، صفر تعديل في `apps/*` أو `pkg/*`): لعبة مدفع حصار ثلاثية الأبعاد من `3` مراحل متصاعدة (`WATCHTOWER` ← `TWIN BASTION` ← `IRON CITADEL`) تجمع كل طبقات المحرك الحية معاً:
  - **هيكل `Parent → Child → Grandchild` متحرك:** قاعدة مدفع تدور بالـ Yaw ← عجلات دوّارة + محور رفع Pitch ← سبطانة فولاذية ومغلاق نحاسي يرتدّان للخلف عند الإطلاق + مسار قذفي ثلاثي الأبعاد حيّ.
  - **فيزياء `Box3D` (`physics3`):** قذائف فولاذية كروية (`physics3.sphere`) مع كرة UV ملساء تصطدم بجدران حجرية ذات خريطة `normalTexture` إجرائية وعوارض خشبية لإسقاط الأهداف الذهبية واحتساب النقاط ومكافأة الذخيرة المتبقية.
  - **صوت مكاني (`pkg/audio`) + `Frustum3D` + `PresentMode.Fifo`:** صوت إطلاق المدفع، نغمات إسقاط الأهداف، وارتطامات الكتل الساقطة ستيريو مكانياً.
  - **واجهة `pkg/ui` (`HudRenderer`) حية بصفر تخصيص:** تحمّل خط `.ttf` من النظام مع تراجع فوري لـ `builtin_5x7`؛ حالات `TITLE` / `PLAYING` / `STAGE_CLEAR` / `VICTORY` / `GAME_OVER`، شريط علوي (`Stage`, `Targets`, `Ammo`, `Score`, `FPS`) وشريط شحن القوة عبر مخزن `[u8]` مُعاد استخدامه.
- **بوابة العبور:** `ok: check` · `blood lint pkg tools apps examples`: **`0`** · `blood map --deps`: `0` حواف ممنوعة · **`170/170`** اختباراً ناجحاً (`debug` مع `ROME_VK_VALIDATION=1 ROME_VK_SYNC_VALIDATION=1` و`0` `VUID-`/`SYNC-HAZARD`، و`--release`) + تحقق بصري مباشر للقطتي `Title` و`Playing` بدقة `1280×720` على `RX 9060 XT`.

#### بنود المرحلة E المتبقية (مرتّبة بالأولوية العملية)
> تُنفَّذ بأقصر مسار بيانات وبلا تجريدات زائدة عند وجود مستهلك حي:
- **`E.5` (الخطوة التالية):** **`Animation / Skinning`** (عظام `glTF` و`joint matrices` + تحريك شخصيات) + **`sub-allocator`** داخل `pkg/host` لتقليل استدعاءات `vkAllocateMemory` عند تعدد الخامات والأصول.
- **مؤجَّل لحين وجود مبرر قياسي فعلي:**
  - `mmap` + `LRU` + `Slab` (عندما تتجاوز الأصول الفعلية التحميل المباشر في الذاكرة).
  - `GPU Compute Culling` / `GPU ID-Buffer` (عندما تتفوّق على `BVH`/`Frustum3D` في CPU بالقياس).
  - `Command Stream` / `DrawIndirect` (عندما يبرّر عدد الـ `draw calls` ذلك بالقياس).

---

## ممنوعات دائمة

لا محرر بشري مرئي ولا `patch`/`undo` لتعديل الحقول الحية عبر RPC، لا كود وكيل أو `PNG` أو أدوات تطوير داخل `pkg/*`، لا تبعية من `pkg/*` أو `apps/*/ship` نحو `tools/*`، لا خلط بين مسارات `2d/` و`3d/`، لا `allow_ffi` خارج `pkg/host`، لا `Render Graph` عام مبكراً، لا `dyn`/`TypeId` أو مُجدول Bevy وقت التشغيل، لا توازي للأحمال الصغيرة (`< 65536` عمل خفيف)، لا `str`/`JSON`/`f64` في الجداول الساخنة، لا ساعة نظام أو `tick` ثابت داخل المحرك، لا `crypto`/`tls` غير مدقَّقة في مسار الأدوات المحلية، ولا ادعاء أداء بلا قياس فعلي.

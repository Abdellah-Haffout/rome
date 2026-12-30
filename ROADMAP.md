# `Rome` Roadmap — محرك ألعاب عوالم مفتوحة بنقاء عتادي وسطح شفاف للتركيب

> **القاعدة العليا (نقاء عتادي 100%):**
> **1. الهاردوير أولاً وبنقاء كامل (`pkg/*`):** كل بايت، كل cache line، كل مسجّل، كل فرع معلوم ومبرّر؛ صفر «توزيع 6 بطاطا على 16 كيساً»؛ صفر كود محرر أو وكيل أو ترميز `PNG` داخل المحرك (`pkg/*`).
> **2. إضافات وأدوات تطوير حقيقية قابلة للإزالة 100% (`tools/*`):** المحرك نفسه (`pkg/*`) خالٍ من أدوات التطوير، لكنه يكشف **سطحاً عتادياً شفافاً** (`0 ns` عند الخمول — بما فيه `Offscreen Vulkan` لإرجاع `RGBA8` خام عند الطلب) يسمح بتركيب **أدوات وقوابس تطوير حقيقية** فوق اللعبة في بناء التطوير (`tools/agent` وغيره: فحص بصري `frame_pixel_stats` + ترميز `PNG` نقي + طبقات تصحيح مرئية `DebugOverlay` + محاكاة الماوس والأزرار عبر `VirtualInput`/`InputLog` + أوامر اختبار وبنشمارك مباشرة + فحص دلالي وحتمية) وتُزال **100% بلا أثر** بمجرد فصل الـ plugin في بناء الشحن (`apps/demo/ship`, `apps/mini/ship`).
> **3. تطوير ذاتي للوكيل بلا محرر وبلا قيود نافذة:** لا محرر بشري مرئي ولا `patch` لتعديل حقول الكود/المشهد حياً عبر RPC — مصدر الحقيقة الوحيد الدائم هو الكود المصدري (إعادة بناء `Blood` تستغرق ~`1.5s`). أثناء التطوير، يملك الوكيل السلطة الكاملة للتجربة الحية (محاكاة الماوس والأزرار والكاميرا والزمن والأوامر التشخيصية والبنشمارك) والرؤية المزدوجة (دلالية فورية + بصرية من GPU الحقيقي) **بدون نافذة OS أو قيودها** عبر `Headless Offscreen Vulkan` + `stdio`، بينما تحتفظ ثنائيات الشحن بالنافذة الحية (`GLFW + Vulkan`) للاعب النهائي.

لا يُعتبر أي بند مكتملاً قبل أن تثبته أرقام `blood bench` وتقارير `blood profile --prove` و`blood profile --static` واختبارات `blood test` على **`Blood 0.0.27`**.

> **قبل كل خطوة:** تُطبَّق مهارة [`rome-step-gate`](./.agents/skills/rome-step-gate/SKILL.md): التحقق أن الخطوة صالحة، ولن تكسر المراحل اللاحقة، وتحافظ على نقاء المحرك وشفافيته، ثم طلب تأكيد صريح قبل التنفيذ.

---

## المعمارية الثلاثية الصارمة (`pkg/` المحرك ← `tools/` الأدوات ← `apps/` الألعاب)

> الأسهم تعني **«يعتمد على»**. لا يوجد أي سهم من `pkg/*` إلى `tools/*`، ولا من `apps/demo` (الإنتاج) إلى `tools/*`. أدوات الوكيل وأدوات الطرف الثالث تُبنى **فوق** المحرك تماماً كما تُبنى الألعاب، وتُنزَع 100% عند اكتمال اللعبة وشحنها.

```mermaid
flowchart TB
    subgraph Apps["apps/* — الألعاب (نسخة الإنتاج تسقط tools/* بالكامل)"]
        Game["demo/core & mini/core (منطق اللعبة النقي — pkg/core + pkg/sim فقط)"]
        Ship["demo/ship & mini/ship (بناء الإنتاج الصرف — core + pkg/host، صفر tools/*)"]
        Dev["demo/dev & mini/dev (بناء التطوير — core + pkg/host + tools/agent)"]
    end

    subgraph Tools["tools/* — إضافات وأدوات التطوير الحقيقية (اختيارية 100%، تُزال بفصل الـ plugin عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [] — أداة الوكيل الذاتي الكاملة)\n• رؤية دلالية: ColdMetaTable + @deriver ComponentSchema + SnapshotBuf + SIMD diff + verify\n• رؤية بصرية عند الطلب: frame_pixel_stats السريع + مُرمّز PNG خالص بـ Blood + DebugOverlay\n• تفاعل حي بدون نافذة: VirtualInput (ماوس/أزرار/عجلة عبر InputLog) + أوامر اختبار وبنشمارك + stdio JSON-RPC"]
        ThirdParty["tools/<any_3rd_party> (قوابس وأدوات مستقبلية اختيارية)\nمحللات أداء · تسجيل فيديو · تصدير بيانات · أدوات اختبار متخصصة\nتُركَّب كـ Static Plugin في apps/*_dev وتُزال 100% عند الشحن"]
    end

    subgraph Engine["pkg/* — المحرك الخالص المشحون مع اللعبة (نقاء عتادي + سطح شفاف)"]
        Core["pkg/core (rome.core, caps: [] — النواة المغلقة)\n• الذاكرة والهوية: Entities (12B + restore_raw), Table, ChunkedTable, DoubleBuffer, FrameArena\n• الزمن والحتمية: SimClock (dt_ns), InputLog, CounterRng, WorldHasher, CommandQueue, HardwareBudget\n• التوازي الشرطي (parallel.blood, ~60 سطراً): عتبة عمل + work-stealing + اختزال بترتيب الشريحة\n• سطح شفاف: slots_view, chunks_view, DirtyBits, InputLog views, PerfProbe"]
        Sim["pkg/sim (rome.sim, caps: [] — إضافات مكانية نقية بلا خيوط)\n• grid2d/3d (CSR محدود) · sector (عالم مفتوح + Floating Origin + LOD)\n• hash2d/3d (CSR Spatial Hash لا نهائي + dropped_count) · bvh (TLAS/BLAS + pick_at + Frustum Cull)\n• سطح شفاف: استعلامات قراءة حتمية مفتوحة لأي أداة"]
        Host["pkg/host (rome.host — الوحيدة بـ ffi: Vulkan 1.3 + GLFW — جسر عتادي صرف!)\n• منصة: نافذة GLFW + إدخال خام (512 مفتاح key_words + mouse_dx/dy + cursor_lock)\n• RHI عام: Buffers ReBAR + Dynamic Pipelines + Depth مضاعف + Multi-pass barriers + Deferred Free\n• صفر رسّامي 2D/3D، صفر شيدرز، صفر FrameStats، صفر مفاتيح لعبة داخل C"]
        R2D["pkg/render2d (rome.render2d — حزمة رسم اختيارية فوق RHI)\n• CircleRenderer2D + shaders/2d/ — صفر تعديل على pkg/host"]
    end

    Game --> Core
    Game --> Sim
    Ship --> Game
    Ship --> Host
    Ship --> R2D
    Dev --> Game
    Dev --> Host
    Dev --> R2D
    Dev --> Agent
    R2D --> Host
    Agent --> Core
    ThirdParty --> Core
    ThirdParty --> Sim
    ThirdParty --> Host
    Sim --> Core
```

### هيكل المجلدات الرسمي (`workspace.blood`: `members: ["pkg/*", "tools/*", "apps/**"]`)
```text
rome/
├── workspace.blood
├── ROADMAP.md
├── .agents/skills/
│   ├── rome-engine/
│   └── rome-step-gate/
├── pkg/                 # === المحرك الخالص المشحون مع اللعبة (صفر أدوات تطوير أو طرف ثالث) ===
│   ├── core/            # rome.core  (caps: [] — storage/ · determinism/ · execution/ · tests/)
│   ├── sim/             # rome.sim   (caps: [] — shared/ · 2d/ · 3d/ · tests/ — فصل تام بين 2D و3D)
│   ├── host/            # rome.host     (الوحيدة بـ ffi — جسر صرف: platform/ · rhi/ · c/ · tests/)
│   └── render2d/        # rome.render2d (رسم 2D اختياري فوق RHI: renderer2d · shaders2d · shaders/2d/)
├── tools/               # === أدوات التطوير والطرف الثالث (تُبنى فوق pkg/* وتُنزع عند الشحن) ===
│   └── agent/           # rome.agent (caps: [] — semantic/ · interactive/ · tests/)
└── apps/                # === الألعاب (نمط موحّد: core/ منطق نقي · ship/ شحن بلا tools/* · dev/ تطوير للوكيل) ===
    ├── demo/            # {core/, ship/, dev/} — العالم المفتوح 164k
    └── mini/            # {core/, ship/, dev/} — اللعبة المصغّرة القابلة للعب
```

---

## السطح الشفاف للمحرك (`Transparent Hardware Surface`)

ليظل المحرك نقياً بلا أي كود أدوات، وفي الوقت نفسه **مفتوحاً لتركيب أي أداة (`tools/agent` أو أي أداة طرف ثالث)** دون تعديل `pkg/*`:

| طبقة المحرك | ما تكشفه بشفافية (`0 ns` عند الخمول) | ما يُمنع داخلها منعاً باتاً |
| :--- | :--- | :--- |
| **`pkg/core`** | `Entities.slots_view()` / `free_head()` / `restore_raw()`، `Table.cols` و`ChunkedTable.chunks_view()`، `DirtyBits` / `ChunkDirty` و`spawned`/`despawned`، `SimClock` و`InputLog`، `WorldHasher`، `PerfProbe` / `HardwareBudget`، وبنى `pub struct` القابلة للعكس وقت الترجمة عبر `std.meta` (`@deriver`). | أي سلاسل نصية أو `JSON` أو كود وكيل أو محرر أو مخطط لعبة. |
| **`pkg/sim`** | استعلامات قراءة نقية (`pick_at`، `for_each_in_radius`، `for_each_in_aabb`، `count_in_aabb`، `root_bounds`، `bucket_stats`، تحويلات `Sector`). | أي خيوط (`Tasks`) أو `FFI` أو تبعية على `tools/*`. |
| **`pkg/host`** | جسر عتادي صرف: `Windowed` (`GLFW + Swapchain`) و`Offscreen` (`Vulkan` خالص بلا GLFW/X11/Wayland بمضاعفة صور `color/depth` لكل `frame-in-flight` + قراءة `RGBA8` عند الطلب فقط)، `RHI` عام (`Buffers ReBAR`, `Dynamic Pipelines`, `Deferred Free`, حواجز `Multi-pass` آلية، `viewport/scissor`)، وإدخال خام (`key_words: [u64; 8]`، `mouse_dx/dy`، `set_cursor_locked`). | أي رسّامي `2D/3D` أو شيدرز، أي `FrameStats`/إحصاءات محاكاة، أي مفاتيح لعبة (`KEY_W..MINUS`)، أي تبعية على `tools/*` أو `PNG`. |

---

## نموذج الإضافات الساكنة (`Static Plugins`) وعقد الحتمية (`Blood 0.0.27`)

- **`Static Plugins` بلا `dyn` وبلا مُجدوِل Bevy:** كل ميزة في `pkg/*` أو `tools/*` عبارة عن `State struct` + دوال نقية بصريح القراءة والكتابة (يتحقق مدقّق `[access]` من عدم تضاربها وقت الترجمة مجاناً) + `trait` دور خفيف عند الحاجة.
- **نطاق الحتمية:** نفس البناء + نفس الهدف `x86-64-v3` + نفس `InputLog` ⇐ نفس `world_hash` بتّياً بنسبة `100%` عبر `BLOOD_THREADS = 1 / 4 / 8 / 16` في وضع **`Fixed`** المعتمد للمحاكاة والفيزياء (مع قدرة `InputLog` على إعادة تشغيل قيم `dt_ns` المسجّلة عند الحاجة).
- **الزمن وسجل المدخلات:** `rome.core.SimClock` بـ `u64` نانوثانية (لا ساعة نظام، لا معدل tick مفروض)، و`InputLog` مسار واحد مشترك للعبة وإعادة التشغيل والتحقق.
- **مسار SIMD وذيله:** `f32x8.fma` + حارس طول مسبق + `while i + 8u64 <= n` + ذيل `std.f32.fma` (بلا صفوف حشو)، ونطاق مفتوح `a..b.wrapping_add(1u64)` بدل `a..=b` لإلغاء مصائد الفيضان (`traps=0`).
- **التوازي الشرطي (`pkg/core/execution/parallel.blood`, `~60` سطراً):** عتبة «لا للبطاطة الست» (`DEFAULT_MIN_WORK = 65536`) + سرقة عمل ديناميكية (`batch = 1`) + اختزال حتمي عبر `TableChunk.scratch_*` بترتيب `0..num_chunks` (`0` False Sharing، `worker_leaks = 0`).

---

## المراحل التنفيذية وبوابات العبور الرقمية

### المرحلة 0أ — إثبات اللغة والهاردوير (`pkg/core`) ✅ مكتملة
- [x] `100.0% loop-proved` (`45 proved, 0 checked`)، `traps=0, spills=0, frame=0B, vec=32B, avx2=45`، **`13.9 µs`** (`0.139 ns/كيان`, `172.2 GB/s`)، `0 allocs / 0 copies`.

### المرحلة 0ب — الهوية والزمن والحتمية والشرائح (`pkg/core`) ✅ مكتملة
- [x] `Entities` المباشرة (`2.04×` أسرع من `std.SlotMap`, `traps=0`)، تقاعد `gen`، `DirtyTracker`، `ChunkedTable<C>`، `DoubleBuffer<T>`، `SimClock`، `InputLog`، `CounterRng`، `WorldHasher`.

### المرحلة 1 — عدة جداول وطابور الأوامر والشبكة المحدودة (`pkg/sim`, `apps/demo/core`) ✅ مكتملة
- [x] `CommandQueue` + `FrameArena` + `grid2d`/`grid3d` (`Entry2D` مدمج: `5.95×` أسرع في الاستعلامات) + `bench_scenario_v1`: **`0.642 ms/tick`** (`1T`)، `11.4 MiB` RSS، `100% loop-proved`، `traps=0`.

### المرحلة 2أ — إضافات الفضاء المفتوح (`pkg/sim`, `caps: []`) ✅ مكتملة
- [x] `sector.blood` + `hash2d/3d.blood` (`seen[16]` على المكدس: `2.93×` أسرع) + `bvh.blood` (`TLAS/BLAS` + Morton Radix Sort `0 allocs`) + `open_world_v1` (`16 km × 16 km`, `64k` ساكن + `100k` ديناميكي، `15.9 MiB` RSS).
- [x] شعاع `2 km` عبر `TLAS/BLAS BVH`: **`79.4 ns/شعاع`** (على `Blood 0.0.26`، `-39.5%` تعليمات!) | `Frustum Cull`: **`18.2 µs`** | `HashGrid 100k`: **`419 µs`**.

### المرحلة 2ب — التوازي الشرطي داخل النواة (`pkg/core/execution/parallel.blood`) + `Blood 0.0.26` ✅ مكتملة
- [x] `open_world_v1` `100k` Heavy Gather: `9.91 ms` (`1T`) → **`1.12 ms`** (`16T`, **`8.99×`**، و`1.21 ms` بعد إطار بارد `10 ms`).
- [x] فخّ المدينة غير المتوازن: `batch=1` حقق **`0.91 ms`** مقابل `2.28 ms` للخشن (**`2.49×` أسرع**).
- [x] «لا للبطاطة الست» (`25k` movers بارد): **`4.87 µs`** محمي مقابل `17.29 µs` توازي ساذج (**`3.55×`** حماية)، و`bench_scenario_v1` هبط إلى **`0.31 ms`**.
- [x] تطابق بتّي `100%` (`Fixed` + `Variable`) عبر `1T/4T/8T/16T`، و`worker_leaks = 0`.

### المرحلة 3 — أول أداة مبنية فوق المحرك (`tools/agent` + `apps/demo/dev`) ✅ مكتملة ومُصفّاة
- **الهيكلة النقية:** نُقلت `agent` بالكامل خارج `pkg/` إلى **`tools/agent`** (`caps: []`، تعتمد على `pkg/core` فقط)، وخالية تماماً من أوامر المحرر (`patch`/`undo`) ومن لقطات الشاشة (`screenshot_path`).
- [x] المستوى البارد (`StringInterner` + `ColdMetaTable` مع `prune_dead` تلقائي عند `restore`) + مولّد `@deriver ComponentSchema` للقراءة والفحص فقط عبر حدود الحزم (بلا أي تبعية من `demo.game` إلى `tools/agent`).
- [x] لقطة ثنائية موحّدة (`SnapshotBuf` بحجز مسبق) لـ `164k` كيان (`6.02 MiB`) + استرجاع بتّي كامل + فرق `O(changed)` بـ `std.simd.u64x4` (**`307 ns`** متفرق و**`70.4 ns`** مفلتر، `100% loop-proved`).
- [x] بوابة `stdio` JSON-RPC 2.0 رقيقة بـ `8` أوامر نقية فقط (`inspect`, `pick_click`, `feedback_next`, `step` مسجّلة في `InputLog`, `snapshot`, `restore`, `diff`, `verify` بمستويين تعيد تشغيل `InputLog` الفعلي)، مع `0 allocs / 0 copies` و`0` picking في الإطارات العادية.

---

### المرحلة 4 (`v0.1`) — مضيف العرض العتادي الخالص وأول لعبة مصغّرة حقيقية (`pkg/host` فوق `Vulkan + GLFW`)
**الهدف:** الوصول بأقصر طريق نظيف وعملي إلى بكسلات حية على `Vulkan + GLFW` ثم نموذج لعبة مصغّرة حقيقية تكشف الاحتكاك الفعلي (بدلاً من توسيع بنشمارك الجسيمات أو هدم الكود الشغّال مبكراً)، مع حفظ `pkg/core`/`pkg/sim`/`tools/agent` مجمّدةً ومستقرةً حتى يثبت الاستخدام الحقيقي ما يستحق التبسيط.

- **4.1 — نواة `pkg/host` + تأمين الأساس ونقطة `git` المرجعية ✅ مكتملة:**
  - `pkg/host` (الوحيدة بـ `ffi: Ffi { symbols: ["rome_gfx_*"], linux: Link { c_sources: ["c/rome_gfx.c"], libs: ["vulkan", "glfw"] } }`، صفر تبعية على `tools/*`).
  - أُثبِت تمرير شرائح `@ptr x: [f32]` بصفر نسخ وصفر تخصيص (`0 allocs / 0 copies`، تطابق IEEE-754 بتّي)، وفتح نافذة `GLFW` وتهيئة `Vulkan 1.4.363` على **`AMD Radeon RX 9060 XT (RADV GFX1200)` (`DISCRETE_GPU`, `vendor=0x1002`)** مع `VkSwapchainKHR` و`VkRenderPass` (`LOAD_OP_CLEAR`).
  - **تأمين الأساس (الخطوة 1):** فهرسة `render_finished[image_index]` بحجم `image_count` وفق مواصفة Vulkan، إضافة `PresentMode` (`Fifo` / `Mailbox` / `Immediate`) وتفعيل اختياري لـ `VK_LAYER_KHRONOS_validation` عبر `ROME_VK_VALIDATION=1`، تحييد اختبار النافذة الحية في `blood test` عبر `has_display()` وعدم اشتراط `is_discrete`، سدّ فجوة `i8`/`i16` في `@deriver ComponentSchema`، سقف `MAX_SNAPSHOTS = 16` والتحقق من `world_hash` عند `restore`، وأول `git commit` نظيف.
- **الخطوة 2 (دمج 4.2 + 4.3 بواقعية) — أقصر طريق للبكسلات الحية في `apps/demo` (صفر `tools/*`) ✅ مكتملة:**
  - شيدر 2D SDF instanced (`pkg/host/shaders/2d/inst2d.{vert,frag}` ← `glslc -O` ← `rome_shaders_spv.h`) بلا Vertex Buffer (`gl_VertexIndex`)، و`VkPipeline` واحد مع `VK_DYNAMIC_STATE_VIEWPORT/SCISSOR`، ومخزني مثيلات مزدوجين بـ Persistent Mapping (تفضيل ReBAR `DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT`)، وعقد C ABI مضمون بـ `@repr(C) struct Instance2D` (`16 B`)، مع مدخلات `scroll_y` و`Q`/`E`/`+`/`-` في `PollState`.
  - حزمة الإنتاج الصرف `apps/demo/ship` (`demo.app`، صفر تبعية على `tools/*` — ثنائي release بحجم **`483 KiB`**): حلقة `Fixed` timestep (`60 Hz`) + Floating Origin (`Camera2D` بـ `f64`) + تحوّل تلقائي من `HashGrid.for_each_in_aabb` إلى مسح خطي للشرائح عند تجاوز `nx * ny > 4096` (علاج فخّ Zoom Out) + `@budget(0 allocs, 0 copies)`.
  - **أرقام `--release` الحية على `RX 9060 XT` + `7800X3D` (`PresentMode.Mailbox`):** لقطة قريبة (`3,269` كيان، `HashGrid`): `gather = 52 µs`, `present = 39 µs` | تكبير الخريطة الكاملة `16 km` (**`164,000` كيان مرئي معاً**، `linear` fallback): `sim = 1,613 µs`, `gather = 834 µs`, `present = 147 µs` (**`2.59 ms` إجمالي**!).
- **الخطوة 3 — نموذج لعبة مصغّرة حقيقية (`apps/mini/ship`، صفر `tools/*`) ✅ مكتملة:**
  - حزمة مستقلة [`apps/mini/ship`](file:///home/abdellah/Projects/rome/apps/mini/ship/package.blood) (`rome.mini`، ثنائي `--release` بحجم **`254 KiB`**، تعتمد فقط على `pkg/core` + `pkg/sim` + `pkg/host` + `apps/mini/core` بلا `tools/*` وبلا خيوط إضافية).
  - لاعب يتحرك بـ `WASD` ويصوّب بـ `mouse_ndc_x/y` (آمن على Wayland HiDPI عبر `glfwGetWindowSize`) ويطلق بـ `LMB`/`Space` مع تسجيل مدخلاته الثنائية (`12 B/tick`) في `InputLog` وإعادة تشغيل بتّية `100%`.
  - **`3` جداول SoA حقيقية متمايزة:** عوائق ومعالم حدود قطاعية (`MonolithRow`) + مطاردون (`ChaserRow`) + مقذوفات (`BoltRow`)، مع تصادم حقيقي، وبث قطاعات `64 m` مفتوح (`3×3` حول اللاعب عبر `rome.sim.sector.Pos2D`)، وولادة/موت حتمي عبر `CommandQueue` ← `Table.swap_remove`.
  - **تخزين `prev_lx, prev_ly` داخل الـ `SoA` نفسها** مع معالجة حالتي الحدودين والتحقق منهما آلياً: تهيئة `prev = curr` عند الولادة + إزاحة `prev ± sector_size` عند عبور حدود القطاع (حتى عند قطاع `(50000, -30000)`) + انتقال ذرّي مع `swap_remove`، و`@budget(0 allocs, 0 copies)` على كل من `step_tick` و`gather_mini_instances`.
  - **أرقام `--release` الحية على `RX 9060 XT` (بعد تحصين `2023fe8`):** `sim = 5 µs`, `gather = 0 µs`, `present = 36 µs` (`57/57` اختباراً ناجحاً في debug و`--release`، `0` lint، `hash2d.count_points` بنسبة `100.0% loop-proved`، واستكمال `MiniWorld.world_hash` وفصل `rebuild_obstacle_hash` وفصل سياسة `ESC` عن `pkg/host` وإضافة `g_glfw_refcount` وتصفير `ChunkDirty` عند التدوير وعدّاد `HashGrid.dropped_count`).
- **الخطوة 4 (`4.4`) — حلقة الوكيل الذاتية بدون نافذة وإضافات التطوير القابلة للفصل (`Offscreen Vulkan` + `tools/agent`) ✅ مكتملة (إقفال `v0.1`!):**
  - **4.4أ — تحديث العقد المعماري وخارطة الطريق ✅ مكتملة:** اعتماد نموذج التطوير الذاتي للوكيل بدون نافذة (رؤية دلالية + بصرية + محاكاة إدخال حية + طبقات تصحيح وبنشمارك داخل `tools/*` تُزال 100% بفصل الـ plugin، مع بقاء الكود المصدري مرجع الحقيقة الوحيد وبلا `patch` للحقول الحية).
  - **4.4ب — `Headless Offscreen Vulkan` (`pkg/host`) + أدوات الرؤية والإدخال والتصحيح المرئي (`tools/agent`) ✅ مكتملة:**
    - مسار `Offscreen` في `pkg/host` (`rome_gfx_open_offscreen` / `rome_gfx_render_offscreen_rgba`) بمشاركة نفس `VkPipeline` و`R8G8B8A8_SRGB` ومخازن المثيلات وبصفر استدعاءات `GLFW` — أثبت التشغيل بلا `DISPLAY`/`WAYLAND_DISPLAY` على `RX 9060 XT` (`draw = 409–441 µs`, `readback = 191–378 µs` وتحت `ROME_VK_VALIDATION=1`).
    - أدوات التطوير النقية في [tools/agent/interactive/visual.blood](file:///home/abdellah/Projects/rome/tools/agent/interactive/visual.blood) (`caps: []`، صفر مكتبات خارجية): `analyze_rgba` (`PixelStats`) + `count_diff_pixels_rgba` + مُرمّز `encode_rgba_png` خالص بـ `Blood` (`CRC-32`/`Adler-32`/`store` DEFLATE) + `VirtualInput` + `DebugOverlay`.
  - **4.4ج — تركيب الحلقة الذاتية بدون نافذة فوق اللعبة الحقيقية + `DDA` ✅ مكتملة:**
    - فصل منطق `mini` النقي ومُصدّر المرئيات `for_each_mini_visual` في [apps/mini/core](file:///home/abdellah/Projects/rome/apps/mini/core/package.blood) (`caps: []`، صفر `allow_ffi`)، وبناء [apps/mini/dev](file:///home/abdellah/Projects/rome/apps/mini/dev/lib.blood) بالـ Static Plugins (`VirtualInput` ← `InputLog`، `DebugOverlay`، `PixelStats` + `PNG`، `bench_ticks`، `verify_replay`، `pick_point`) بدون نافذة — مع بقاء ثنائيات الشحن `apps/mini/ship` (`254 KiB`) و`apps/demo/ship` (`483 KiB`) خالية `100%` من `tools/*`.
    - إضافة `HashGrid.for_each_along_ray_dda` في [pkg/sim/2d/hash2d.blood](file:///home/abdellah/Projects/rome/pkg/sim/2d/hash2d.blood) (متحقق ضد oracle على 32 شعاعاً عشوائياً)، ومشاركة `for_each_open_world_visual` بين `apps/demo/ship` و`apps/demo/dev`، وإضافة `pick_point` و`capture_frame` (`Offscreen Vulkan`) في `apps/demo/dev`.
    - **إثبات التشغيل الذاتي الحي بلا شاشة (`env -u DISPLAY -u WAYLAND_DISPLAY ./release/rome_mini_dev`):** `95` tick لعب حقيقي في `387 µs` (`3` قتلى، عبور قطاع)، `bench_ticks` (`200` tick): `sim = 4.44 µs/tick`, `gather = 0.55 µs/tick`, **`0 allocs / 0 copies`**، `verify_replay` (`295` tick): **`100%` تطابق بتّي**، `capture_frame` (`640×360` + `DebugOverlay`): `render = 1.07 ms`, `PNG encode = 2.55 ms` (`901 KiB`, مُتحقق بـ `file` ومفحوص بصرياً فعلياً) | **`64/64` اختباراً ناجحاً** (debug و`--release` بعد فصل `2d/3d`)، `0` lint، `0` دورات تبعية في `blood map --deps`.

**بوابة العبور للخطوة 4.1 + تأمين الأساس:**
- [x] `blood check --all-errors`، `blood lint` (`0` ملاحظات)، و`blood map --deps` يثبت عزل `pkg/host` التام عن `tools/*`.
- [x] إثبات `@ptr` صفر-نسخ (`0 allocs / 0 copies`) وتطابق بتّي IEEE-754 بين شرائح `Blood` و`c/rome_gfx.c`.
- [x] نجاح `HeadlessGfx` واختبار `Vulkan + GLFW` المحصّن (`render_finished[image_index]`, `PresentMode.Mailbox`, `ROME_VK_VALIDATION=1`) وإقفال أول `git commit` نظيف.

---

## الثوابت المشتركة وعقد الجسر الصرف (مُثبّتة قبل خطوات التوسّع)

- **نظام الإحداثيات وقاعدة عكس `Y` الوحيدة:** `Right-Handed, +Y Up, -Z Forward` (مطابق لمعيار `glTF`). يُعكَس المحور `Y` مرة واحدة فقط داخل مصفوفة الإسقاط (`P[1][1] = -P[1][1]`) مع `Viewport` موجب الارتفاع (`y = 0, height = +h`) وترتيب وجوه أمامية **`CCW`** (`front_face` قابل للضبط عبر `PipelineConfig`).
- **العمق للـ `3D` (`Reverse-Z`):** عمق `D32_SFLOAT`، قيمة مسح العمق **`0.0`**، واختبار **`GreaterOrEqual`** (`depth_compare` قابل للضبط في `PipelineConfig` لدعم `2D`/`3D`/الظلال).
- **عقد `pkg/host` كجسر صرف وضوابط التوسّع:**
  - `pkg/host` لا يحتوي رسّامي `2D/3D` ولا شيدرز ولا `FrameStats` ولا أسماء مفاتيح لعبة داخل C؛ يُوسَّع على دفعات نادرة فقط عند وجود مستهلك حي.
  - تزامن `RenderTarget` بسيط وآلي داخل C (`ATTACHMENT ↔ SHADER_READ`) — بلا `Render Graph` عام مبكراً.
  - حماية حدود `Blood ↔ GLSL` بمضاعفات **`16 B`** وتجنّب `vec3` في `std430`.
  - قبول مسار `staging → memcpy → ReBAR` حالياً كخيار آمن وسريع، وتأجيل `Command Stream` / `DrawIndirect` حتى وجود مئات الـ `draw calls` فعلياً.

---

## خطة الخطوات التدريجية (بعد `v0.1` — كل خطوة فوق سابقتها)

1. **الخطوة 1 (تطهير `pkg/host` وإغلاق الثغرات):** إخراج `2d/` إلى `pkg/render2d`، إخراج `FrameStats` ومفاتيح اللعبة `ROME_KEY_W..MINUS`، إزالة نسخة `Vec<Instance2D>` الوسيطة، مضاعفة `depth_image`/`off_image` بعدد `ROME_MAX_FRAMES_IN_FLIGHT = 2`، حواجز `begin_pass` المتعددة، `Deferred Free` بدل `vkDeviceWaitIdle`، تحكم كامل في `depth_compare`/`front_face`/`polygon_mode` و`set_viewport`/`set_scissor`، `mouse_dx/dy` + `set_cursor_locked` + مواءمة `VirtualInput`، ونقل `Spatial2DView`/`Spatial3DView` من `grid` إلى `geom` في `pkg/sim`.
2. **الخطوة 2 (`Textures + Bindless + RenderTargets`):** إضافة `rome_vk_texture.c` فوق نفس `Vulkan 1.3` وتوسيع `pkg/render2d` (`Textured Quads/Sprites/Rects/Lines`) عند وجود مستهلك حي.
3. **الخطوة 3 (قياس `pkg/sim/3d` + تأسيس `pkg/render3d`):** `Frustum3D` + `seen[16]` في `hash3d` + بنشمارك `3D` + `Camera3D` (`Floating Origin` + `Reverse-Z`) + `Mega-Buffer` + مشهد `3D` حي يختبره الوكيل عبر `Offscreen`.
4. **الخطوة 4 (`pkg/assets` + `Shadow Map`):** تحميل `glTF` (`.glb`) وخامات حقيقية + بث قطاعات غير حاجب (`mmap` + `LRU` + `Slab Allocator`) + `Shadow Map`.
5. **الخطوة 5 (عند الحاجة الفعلية من لعبة):** `pkg/physics3d`، `pkg/audio`، `Animation/Skinning`.

---

## سجل ما بعد `v0.1` (مجمّد — يُبنى فقط عند وجود لعبة وأصول حقيقية تطلبه)

> التزاماً بالقانون الحديدي #2 (**صفر عمل بلا مستهلك حي**)، تُؤجَّل البنود التالية ولا تُبنى قبل وجود مستهلك حقيقي:
- **`pkg/assets` (`caps: [.Fs]`):** `mmap_ro_os` + `std.sys.AccessAdvice` + `Task.is_finished` + `gpu.LruIndex` لبث القطاعات والأصول (تُبنى عند وجود أصول قرص حقيقية متعددة الميغابايت، لا للبيانات المولّدة في `15.9 MiB`).
- **توسّع 3D كامل ومقيس:** سيناريو قياس `open_world_3d` لـ `hash3d`/`Bvh3D`/`Tlas3D` (وتعميم `seen[16]` على `hash3d`) + خط رسم شبكات مثلثية 3D عند بناء أول لعبة 3D.
- **`GPU Compute Culling` / `GPU ID-Buffer`:** فقط عند الوصول لملايين المثلثات أو مجسمات مشوّهة تعجز معها `BVH` على CPU (`79.4 ns` حالياً أسرع بآلاف المرات).
- **الصوت (`pkg/audio` على خيط مستقل):** عند وجود لعبة قابلة للعب تحتاج صوتاً.
- **أدوات طرف ثالث إضافية في `tools/*`:** التقاط صور/فيديو خارجي، محللات أداء، مراقبة حية — تُركَّب وتُزال فوق السطح الشفاف لـ `pkg/*` بلا لمس المحرك.

---

## ممنوعات دائمة
لا محرر بشري مرئي ولا `patch`/`undo` لتعديل حقول الكود/المشهد حياً عبر RPC، لا ترميز `PNG` أو كود وكيل أو أدوات تطوير داخل `pkg/*`، لا تبعية من `pkg/*` أو ثنائيات الشحن (`apps/demo/ship`, `apps/mini/ship`) إلى `tools/*`، لا خلط بين مسارات `2d/` و`3d/`، لا مُجدول Bevy وقت التشغيل، لا `dyn` أو `TypeId`، لا توزيع أحمال صغيرة على خيوط («6 بطاطا»)، لا `allow_ffi` خارج `pkg/host`، لا `str`/`JSON`/`f64` في الجداول الساخنة، لا ساعة نظام ولا `tick` ثابت داخل المحرك، ولا ادعاء أداء بلا أرقام مقيسة.

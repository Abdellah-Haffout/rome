# `Rome` Roadmap — محرك ألعاب عوالم مفتوحة بنقاء عتادي وسطح شفاف للتركيب

> **القاعدة العليا (نقاء عتادي 100%):**
> **1. الهاردوير أولاً وبنقاء كامل:** كل بايت، كل cache line، كل مسجّل، كل فرع معلوم ومبرّر؛ صفر «توزيع 6 بطاطا على 16 كيساً»؛ صفر كود محرر أو أدوات طرف ثالث داخل المحرك (`pkg/*`).
> **2. شفافية ومرونة التركيب (Transparent Hardware Surface):** المحرك نفسه (`pkg/*`) خالٍ من أدوات التطوير، لكنه **مرن وشفاف تماماً** — يكشف واجهات قراءة خام ومنخفضة الكلفة (`0 ns` عند الخمول) لتسمح بتركيب **أي أداة خارجية أو طرف ثالث** فوقه (`tools/agent`، أدوات التقاط صور/فيديو، محللات أداء، مراقبة، اختبارات آلية...) وإزالتها بالكامل عند شحن اللعبة دون لمس سطر واحد في المحرك.
> **3. صفر محرر (Zero Editor — لا مرئي ولا خفي):** لا محرر، لا لوحات خصائص، لا gizmos، لا `patch`/`undo` لتعديل المشهد عبر RPC، ولا التقاط PNG داخل المحرك. مصدر الحقيقة الوحيد هو كود وبيانات اللعبة؛ والإنسان في بناء التطوير يشغّل اللعبة فقط ويمكنه تجميد الإطار (`Freeze`) والنقر على مجسم أو نقطة لإرسال البيانات الهندسية الصافية للوكيل عبر `tools/agent`.

لا يُعتبر أي بند مكتملاً قبل أن تثبته أرقام `blood bench` وتقارير `blood profile --prove` و`blood profile --static` واختبارات `blood test` على **`Blood 0.0.26`**.

> **قبل كل خطوة:** تُطبَّق مهارة [`rome-step-gate`](./.agents/skills/rome-step-gate/SKILL.md): التحقق أن الخطوة صالحة، ولن تكسر المراحل اللاحقة، وتحافظ على نقاء المحرك وشفافيته، ثم طلب تأكيد صريح قبل التنفيذ.

---

## المعمارية الثلاثية الصارمة (`pkg/` المحرك ← `tools/` الأدوات ← `apps/` الألعاب)

> الأسهم تعني **«يعتمد على»**. لا يوجد أي سهم من `pkg/*` إلى `tools/*`، ولا من `apps/demo` (الإنتاج) إلى `tools/*`. أدوات الوكيل وأدوات الطرف الثالث تُبنى **فوق** المحرك تماماً كما تُبنى الألعاب، وتُنزَع 100% عند اكتمال اللعبة وشحنها.

```mermaid
flowchart TB
    subgraph Apps["apps/* — الألعاب (نسخة الإنتاج تسقط tools/* بالكامل)"]
        Game["demo_game (منطق اللعبة النقي — pkg/core + pkg/sim فقط)"]
        Ship["demo (بناء الإنتاج الصرف — demo_game + pkg/host، صفر tools/*)"]
        Dev["demo_dev (بناء التطوير — demo_game + pkg/host + tools/agent)"]
    end

    subgraph Tools["tools/* — إضافات التطوير والطرف الثالث (اختيارية 100%، تُحذف عند الشحن)"]
        Agent["tools/agent (rome.agent, caps: [] — قراءة فقط)\n• المستوى البارد (StringInterner + ColdMetaTable)\n• @deriver ComponentSchema (قراءة وفحص صفر انحراف)\n• SnapshotBuf + diff O(changed) بـ SIMD u64x4\n• PickFeedbackEvent هندسي صافٍ + VerifyReport + stdio JSON-RPC"]
        ThirdParty["tools/<any_3rd_party> (أدوات مستقبلية اختيارية)\nالتقاط صور/فيديو · محللات أداء · تصدير بيانات · أدوات خارجية\nتُركَّب فوق السطح الشفاف لـ pkg/* وتُزال بلا أثر"]
    end

    subgraph Engine["pkg/* — المحرك الخالص المشحون مع اللعبة (نقاء عتادي + سطح شفاف)"]
        Core["pkg/core (rome.core, caps: [] — النواة المغلقة)\n• الذاكرة والهوية: Entities (12B + restore_raw), Table, ChunkedTable, DoubleBuffer, FrameArena\n• الزمن والحتمية: SimClock (dt_ns), InputLog, CounterRng, WorldHasher, CommandQueue, HardwareBudget\n• التوازي الشرطي (parallel.blood, ~60 سطراً): عتبة عمل + work-stealing + اختزال بترتيب الشريحة\n• سطح شفاف: slots_view, chunks_view, DirtyBits, InputLog views, PerfProbe"]
        Sim["pkg/sim (rome.sim, caps: [] — إضافات مكانية نقية بلا خيوط)\n• grid2d/3d (CSR محدود) · sector (عالم مفتوح + Floating Origin + LOD)\n• hash2d/3d (CSR Spatial Hash لا نهائي) · bvh (TLAS/BLAS + pick_at + Frustum Cull)\n• سطح شفاف: استعلامات قراءة حتمية مفتوحة لأي أداة"]
        Host["pkg/host (rome.host — الوحيدة بـ allow_ffi: true، المرحلة 4)\n• غلاف rome_gfx رقيق (Vulkan + GLFW عبر Ffi.linux.c_sources) يرفع مخزن مثيلات بـ @ptr\n• مدخلات خام + PresentMode + تحقق Vulkan اختياري\n• سطح شفاف: FrameStats, CameraPose, PickRequest خام لتركيب أي أداة فوقه"]
    end

    Game --> Core
    Game --> Sim
    Ship --> Game
    Ship --> Host
    Dev --> Game
    Dev --> Host
    Dev --> Agent
    Agent --> Core
    ThirdParty --> Core
    ThirdParty --> Sim
    ThirdParty --> Host
    Sim --> Core
    Host --> Core
    Host --> Sim
```

### هيكل المجلدات الرسمي (`workspace.blood`: `members: ["pkg/*", "tools/*", "apps/*"]`)
```text
rome/
├── workspace.blood
├── ROADMAP.md
├── .agents/skills/
│   ├── rome-engine/
│   └── rome-step-gate/
├── pkg/                 # === المحرك الخالص المشحون مع اللعبة (صفر أدوات تطوير أو طرف ثالث) ===
│   ├── core/            # rome.core  (caps: [] — النواة: ذاكرة + زمن/حتمية + توازي شرطي)
│   ├── sim/             # rome.sim   (caps: [] — إضافات مكانية نقية بلا خيوط)
│   └── host/            # rome.host  (الوحيدة بـ allow_ffi: true — العرض والمدخلات الخام فقط)
├── tools/               # === أدوات التطوير والطرف الثالث (تُبنى فوق pkg/* وتُنزع عند الشحن) ===
│   └── agent/           # rome.agent (caps: [] — قراءة فقط، مستوى بارد، @deriver، diff، verify، stdio)
└── apps/                # === الألعاب ===
    ├── demo_game/       # منطق اللعبة وجداولها (pkg/core + pkg/sim فقط)
    ├── demo/            # بناء الإنتاج الصرف (demo_game + pkg/host — صفر tools/*)
    └── demo_dev/        # بناء التطوير (demo_game + pkg/host + tools/agent)
```

---

## السطح الشفاف للمحرك (`Transparent Hardware Surface`)

ليظل المحرك نقياً بلا أي كود أدوات، وفي الوقت نفسه **مفتوحاً لتركيب أي أداة (`tools/agent` أو أي أداة طرف ثالث)** دون تعديل `pkg/*`:

| طبقة المحرك | ما تكشفه بشفافية (`0 ns` عند الخمول) | ما يُمنع داخلها منعاً باتاً |
| :--- | :--- | :--- |
| **`pkg/core`** | `Entities.slots_view()` / `free_head()` / `restore_raw()`، `Table.cols` و`ChunkedTable.chunks_view()`، `DirtyBits` / `ChunkDirty` و`spawned`/`despawned`، `SimClock` و`InputLog`، `WorldHasher`، `PerfProbe` / `HardwareBudget`، وبنى `pub struct` القابلة للعكس وقت الترجمة عبر `std.meta` (`@deriver`). | أي سلاسل نصية أو `JSON` أو كود وكيل أو محرر أو مخطط لعبة. |
| **`pkg/sim`** | استعلامات قراءة نقية (`pick_at`، `for_each_in_radius`، `for_each_in_aabb`، `count_in_aabb`، `root_bounds`، `bucket_stats`، تحويلات `Sector`). | أي خيوط (`Tasks`) أو `FFI` أو تبعية على `tools/*`. |
| **`pkg/host`** | بيانات إطار ومدخلات خام (`FrameStats`، `CameraPose`، أحداث `PickRequest` هندسية خام عند النقر، ومقبض/خطاف إطار نظيف لتركيب أي أداة تسجيل/التقاط/مراقبة خارجية في `apps/*`). | أي تبعية على `tools/agent`، أو ترميز PNG/فيديو، أو لوحات محرر أو gizmos. |

---

## نموذج الإضافات الساكنة (`Static Plugins`) وعقد الحتمية (`Blood 0.0.26`)

- **`Static Plugins` بلا `dyn` وبلا مُجدوِل Bevy:** كل ميزة في `pkg/*` أو `tools/*` عبارة عن `State struct` + دوال نقية بصريح القراءة والكتابة (يتحقق مدقّق `[access]` من عدم تضاربها وقت الترجمة مجاناً) + `trait` دور خفيف عند الحاجة.
- **نطاق الحتمية:** نفس البناء + نفس الهدف `x86-64-v3` + نفس `InputLog` ⇐ نفس `world_hash` بتّياً بنسبة `100%` عبر `BLOOD_THREADS = 1 / 4 / 8 / 16` في وضع **`Fixed`** المعتمد للمحاكاة والفيزياء (مع قدرة `InputLog` على إعادة تشغيل قيم `dt_ns` المسجّلة عند الحاجة).
- **الزمن وسجل المدخلات:** `rome.core.SimClock` بـ `u64` نانوثانية (لا ساعة نظام، لا معدل tick مفروض)، و`InputLog` مسار واحد مشترك للعبة وإعادة التشغيل والتحقق.
- **مسار SIMD وذيله:** `f32x8.fma` + حارس طول مسبق + `while i + 8u64 <= n` + ذيل `std.f32.fma` (بلا صفوف حشو)، ونطاق مفتوح `a..b.wrapping_add(1u64)` بدل `a..=b` لإلغاء مصائد الفيضان (`traps=0`).
- **التوازي الشرطي (`pkg/core/parallel.blood`, `~60` سطراً):** عتبة «لا للبطاطة الست» (`DEFAULT_MIN_WORK = 65536`) + سرقة عمل ديناميكية (`batch = 1`) + اختزال حتمي عبر `TableChunk.scratch_*` بترتيب `0..num_chunks` (`0` False Sharing، `worker_leaks = 0`).

---

## المراحل التنفيذية وبوابات العبور الرقمية

### المرحلة 0أ — إثبات اللغة والهاردوير (`pkg/core`) ✅ مكتملة
- [x] `100.0% loop-proved` (`45 proved, 0 checked`)، `traps=0, spills=0, frame=0B, vec=32B, avx2=45`، **`13.9 µs`** (`0.139 ns/كيان`, `172.2 GB/s`)، `0 allocs / 0 copies`.

### المرحلة 0ب — الهوية والزمن والحتمية والشرائح (`pkg/core`) ✅ مكتملة
- [x] `Entities` المباشرة (`2.04×` أسرع من `std.SlotMap`, `traps=0`)، تقاعد `gen`، `DirtyTracker`، `ChunkedTable<C>`، `DoubleBuffer<T>`، `SimClock`، `InputLog`، `CounterRng`، `WorldHasher`.

### المرحلة 1 — عدة جداول وطابور الأوامر والشبكة المحدودة (`pkg/sim`, `apps/demo_game`) ✅ مكتملة
- [x] `CommandQueue` + `FrameArena` + `grid2d`/`grid3d` (`Entry2D` مدمج: `5.95×` أسرع في الاستعلامات) + `bench_scenario_v1`: **`0.642 ms/tick`** (`1T`)، `11.4 MiB` RSS، `100% loop-proved`، `traps=0`.

### المرحلة 2أ — إضافات الفضاء المفتوح (`pkg/sim`, `caps: []`) ✅ مكتملة
- [x] `sector.blood` + `hash2d/3d.blood` (`seen[16]` على المكدس: `2.93×` أسرع) + `bvh.blood` (`TLAS/BLAS` + Morton Radix Sort `0 allocs`) + `open_world_v1` (`16 km × 16 km`, `64k` ساكن + `100k` ديناميكي، `15.9 MiB` RSS).
- [x] شعاع `2 km` عبر `TLAS/BLAS BVH`: **`79.4 ns/شعاع`** (على `Blood 0.0.26`، `-39.5%` تعليمات!) | `Frustum Cull`: **`18.2 µs`** | `HashGrid 100k`: **`419 µs`**.

### المرحلة 2ب — التوازي الشرطي داخل النواة (`pkg/core/parallel.blood`) + `Blood 0.0.26` ✅ مكتملة
- [x] `open_world_v1` `100k` Heavy Gather: `9.91 ms` (`1T`) → **`1.12 ms`** (`16T`, **`8.99×`**، و`1.21 ms` بعد إطار بارد `10 ms`).
- [x] فخّ المدينة غير المتوازن: `batch=1` حقق **`0.91 ms`** مقابل `2.28 ms` للخشن (**`2.49×` أسرع**).
- [x] «لا للبطاطة الست» (`25k` movers بارد): **`4.87 µs`** محمي مقابل `17.29 µs` توازي ساذج (**`3.55×`** حماية)، و`bench_scenario_v1` هبط إلى **`0.31 ms`**.
- [x] تطابق بتّي `100%` (`Fixed` + `Variable`) عبر `1T/4T/8T/16T`، و`worker_leaks = 0`.

### المرحلة 3 — أول أداة مبنية فوق المحرك (`tools/agent` + `apps/demo_dev`) ✅ مكتملة ومُصفّاة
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
  - شيدر 2D SDF instanced (`pkg/host/shaders/inst2d.{vert,frag}` ← `glslc -O` ← `rome_shaders_spv.h`) بلا Vertex Buffer (`gl_VertexIndex`)، و`VkPipeline` واحد مع `VK_DYNAMIC_STATE_VIEWPORT/SCISSOR`، ومخزني مثيلات مزدوجين بـ Persistent Mapping (تفضيل ReBAR `DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT`)، وعقد C ABI مضمون بـ `@repr(C) struct Instance2D` (`16 B`)، مع مدخلات `scroll_y` و`Q`/`E`/`+`/`-` في `PollState`.
  - حزمة الإنتاج الصرف `apps/demo` (`demo.app`، صفر تبعية على `tools/*` — ثنائي release بحجم **`477 KiB`**): حلقة `Fixed` timestep (`60 Hz`) + Floating Origin (`Camera2D` بـ `f64`) + تحوّل تلقائي من `HashGrid.for_each_in_aabb` إلى مسح خطي للشرائح عند تجاوز `nx * ny > 2048` (علاج فخّ Zoom Out) + `@budget(0 allocs, 0 copies)`.
  - **أرقام `--release` الحية على `RX 9060 XT` + `7800X3D` (`PresentMode.Mailbox`):** لقطة قريبة (`3,269` كيان، `HashGrid`): `gather = 52 µs`, `present = 39 µs` | تكبير الخريطة الكاملة `16 km` (**`164,000` كيان مرئي معاً**، `linear` fallback): `sim = 1,613 µs`, `gather = 834 µs`, `present = 147 µs` (**`2.59 ms` إجمالي**!).
- **الخطوة 3 — نموذج لعبة مصغّرة حقيقية (`apps/mini_game`، صفر `tools/*`) ✅ مكتملة:**
  - حزمة مستقلة [`apps/mini_game`](file:///home/abdellah/Projects/rome/apps/mini_game/package.blood) (`rome.mini`، ثنائي `--release` بحجم **`236 KiB`**، تعتمد فقط على `pkg/core` + `pkg/sim` + `pkg/host` بلا `tools/*` وبلا خيوط إضافية).
  - لاعب يتحرك بـ `WASD` ويصوّب بـ `mouse_ndc_x/y` (آمن على Wayland HiDPI عبر `glfwGetWindowSize`) ويطلق بـ `LMB`/`Space` مع تسجيل مدخلاته الثنائية (`12 B/tick`) في `InputLog` وإعادة تشغيل بتّية `100%`.
  - **`3` جداول SoA حقيقية متمايزة:** عوائق ومعالم حدود قطاعية (`MonolithRow`) + مطاردون (`ChaserRow`) + مقذوفات (`BoltRow`)، مع تصادم حقيقي، وبث قطاعات `64 m` مفتوح (`3×3` حول اللاعب عبر `rome.sim.sector.Pos2D`)، وولادة/موت حتمي عبر `CommandQueue` ← `Table.swap_remove`.
  - **تخزين `prev_lx, prev_ly` داخل الـ `SoA` نفسها** مع معالجة حالتي الحدودين والتحقق منهما آلياً: تهيئة `prev = curr` عند الولادة + إزاحة `prev ± sector_size` عند عبور حدود القطاع (حتى عند قطاع `(50000, -30000)`) + انتقال ذرّي مع `swap_remove`، و`@budget(0 allocs, 0 copies)` على كل من `step_tick` و`gather_mini_instances`.
  - **أرقام `--release` الحية على `RX 9060 XT`:** `sim = 6 µs`, `gather < 1 µs`, `present = 29 µs` (`53/53` اختباراً ناجحاً، `0` lint).
- **الخطوة 4 (`4.4`) — تركيب `tools/agent` على النافذة الحية في `apps/demo_dev`:**
  - `Freeze` (`Space`) + خيط `stdio` غير حاجز (`std.sync.Channel`) + استبدال مسح AABB الكامل لشعاع الالتقاط الديناميكي بـ `DDA` + إثبات حتمية إعادة تشغيل `InputLog` المسجّل من اللعب الحي.

**بوابة العبور للخطوة 4.1 + تأمين الأساس:**
- [x] `blood check --all-errors`، `blood lint` (`0` ملاحظات)، و`blood map --deps` يثبت عزل `pkg/host` التام عن `tools/*`.
- [x] إثبات `@ptr` صفر-نسخ (`0 allocs / 0 copies`) وتطابق بتّي IEEE-754 بين شرائح `Blood` و`c/rome_gfx.c`.
- [x] نجاح `HeadlessGfx` واختبار `Vulkan + GLFW` المحصّن (`render_finished[image_index]`, `PresentMode.Mailbox`, `ROME_VK_VALIDATION=1`) وإقفال أول `git commit` نظيف.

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
لا محرر مرئي ولا خفي (`patch`/`undo` عبر RPC)، لا لقطات PNG أو أدوات طرف ثالث داخل `pkg/*`، لا تبعية من `pkg/*` أو `apps/demo` إلى `tools/*`، لا مُجدول Bevy وقت التشغيل، لا `dyn` أو `TypeId`، لا توزيع أحمال صغيرة على خيوط («6 بطاطا»)، لا `allow_ffi` خارج `pkg/host`، لا `str`/`JSON`/`f64` في الجداول الساخنة، لا ساعة نظام ولا `tick` ثابت داخل المحرك، ولا ادعاء أداء بلا أرقام مقيسة.

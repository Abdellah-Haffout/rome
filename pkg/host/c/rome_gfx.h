#ifndef ROME_GFX_H
#define ROME_GFX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// Pure Hardware Bridge Constants (Zero Game Keys, Zero 2D/3D Game Schema)
// Permanent Vulkan 1.3 Shader-Agnostic Contract:
//   - Global Bindless Set 0: binding 0 = texture2D[], binding 1 = sampler[]
//   - Buffer Device Address (BDA): 64-bit GPU pointers in 128 B push constants
//   - Unified PassDesc: 0..4 color targets (surface or texture) + optional depth
// ============================================================================

// Full keyboard raw bitset size: 8 * 64 = 512 keys (covers all GLFW_KEY_* 0..348).
#define ROME_KEY_WORDS 8u

// Mouse button bitflags.
#define ROME_MOUSE_LEFT   (1u << 0)
#define ROME_MOUSE_RIGHT  (1u << 1)
#define ROME_MOUSE_MIDDLE (1u << 2)

// Present mode preference for `rome_gfx_open` (falls back safely to FIFO).
#define ROME_PRESENT_FIFO      0u
#define ROME_PRESENT_MAILBOX   1u
#define ROME_PRESENT_IMMEDIATE 2u

// Buffer usage bitflags.
#define ROME_BUF_VERTEX         (1u << 0)
#define ROME_BUF_INDEX          (1u << 1)
#define ROME_BUF_STORAGE        (1u << 2) // Automatically enables BDA
#define ROME_BUF_PER_FRAME      (1u << 3) // Double-buffered streaming (ReBAR preferred)
#define ROME_BUF_DEVICE_ADDRESS (1u << 4) // Explicit 64-bit GPU BDA pointer
#define ROME_BUF_STATIC         (1u << 5) // Pure DEVICE_LOCAL VRAM uploaded via staging copy

// Texture formats.
#define ROME_TEX_FMT_RGBA8_UNORM  0u
#define ROME_TEX_FMT_RGBA8_SRGB   1u
#define ROME_TEX_FMT_R8_UNORM     2u
#define ROME_TEX_FMT_RG16_FLOAT   3u
#define ROME_TEX_FMT_RGBA16_FLOAT 4u
#define ROME_TEX_FMT_D32_SFLOAT   5u

// Texture usage bitflags.
#define ROME_TEX_SAMPLED          (1u << 0)
#define ROME_TEX_COLOR_ATTACHMENT (1u << 1)
#define ROME_TEX_DEPTH_ATTACHMENT (1u << 2)
#define ROME_TEX_TRANSFER_DST     (1u << 3)
#define ROME_TEX_TRANSFER_SRC     (1u << 4)
#define ROME_TEX_PER_FRAME        (1u << 5)
#define ROME_TEX_GEN_MIPS         (1u << 6) // Auto-generate linear mip chain on pixel upload

// Sampler filters & address modes.
#define ROME_FILTER_NEAREST 0u
#define ROME_FILTER_LINEAR  1u

#define ROME_ADDR_REPEAT       0u
#define ROME_ADDR_CLAMP_EDGE   1u
#define ROME_ADDR_CLAMP_BORDER 2u

// Pipeline target format overrides (0 = active surface format, 0xFFFFFFFF = none, 1..6 = ROME_TEX_FMT_* + 1).
#define ROME_PASS_FMT_SURFACE 0u
#define ROME_PASS_FMT_NONE    0xFFFFFFFFu

// Vertex attribute formats.
#define ROME_FMT_F32   0u // VK_FORMAT_R32_SFLOAT
#define ROME_FMT_VEC2  1u // VK_FORMAT_R32G32_SFLOAT
#define ROME_FMT_VEC3  2u // VK_FORMAT_R32G32B32_SFLOAT
#define ROME_FMT_VEC4  3u // VK_FORMAT_R32G32B32A32_SFLOAT
#define ROME_FMT_U32   4u // VK_FORMAT_R32_UINT
#define ROME_FMT_RGBA8 5u // VK_FORMAT_R8G8B8A8_UNORM

// Vertex input rate.
#define ROME_RATE_VERTEX   0u
#define ROME_RATE_INSTANCE 1u

// Primitive topology.
#define ROME_TOPO_TRIANGLES  0u
#define ROME_TOPO_LINES      1u
#define ROME_TOPO_LINE_STRIP 2u
#define ROME_TOPO_POINTS     3u

// Blend mode.
#define ROME_BLEND_NONE  0u
#define ROME_BLEND_ALPHA 1u
#define ROME_BLEND_ADD   2u

// Cull mode.
#define ROME_CULL_NONE  0u
#define ROME_CULL_BACK  1u
#define ROME_CULL_FRONT 2u

// Depth compare op (matches VkCompareOp values 0..7; Reverse-Z uses GREATER_OR_EQUAL = 6).
#define ROME_DEPTH_CMP_NEVER            0u
#define ROME_DEPTH_CMP_LESS             1u
#define ROME_DEPTH_CMP_EQUAL            2u
#define ROME_DEPTH_CMP_LESS_OR_EQUAL    3u
#define ROME_DEPTH_CMP_GREATER          4u
#define ROME_DEPTH_CMP_NOT_EQUAL        5u
#define ROME_DEPTH_CMP_GREATER_OR_EQUAL 6u
#define ROME_DEPTH_CMP_ALWAYS           7u

// Front face winding (default engine contract: Right-Handed +Y Up + Y-flip in P -> CCW).
#define ROME_FRONT_FACE_CCW 0u
#define ROME_FRONT_FACE_CW  1u

// Rasterizer polygon mode.
#define ROME_POLY_FILL  0u
#define ROME_POLY_LINE  1u
#define ROME_POLY_POINT 2u

// Pass load flags.
#define ROME_CLEAR_COLOR     (1u << 0)
#define ROME_CLEAR_DEPTH     (1u << 1)
#define ROME_DONT_CARE_COLOR (1u << 2)
#define ROME_DONT_CARE_DEPTH (1u << 3)

// Index buffer element types.
#define ROME_INDEX_U16 0u
#define ROME_INDEX_U32 1u

#define ROME_MAX_PUSH_BYTES        128u
#define ROME_MAX_COLOR_ATTACHMENTS 4u
#define ROME_MAX_TEXTURES          1024u
#define ROME_MAX_SAMPLERS          32u

typedef struct RomeVertexBinding {
    uint32_t binding;
    uint32_t stride;
    uint32_t input_rate;
} RomeVertexBinding;

typedef struct RomeVertexAttr {
    uint32_t location;
    uint32_t binding;
    uint32_t format;
    uint32_t offset;
} RomeVertexAttr;

typedef struct RomePipelineConfig {
    uint32_t topology;
    uint32_t blend_mode;
    uint32_t cull_mode;
    uint32_t depth_test;
    uint32_t depth_write;
    uint32_t depth_compare;
    uint32_t front_face;
    uint32_t polygon_mode;
    uint32_t push_constant_size;
    // Render target formats (0 = 1 active surface color / active surface depth).
    uint32_t color_count; // 0 = 1 surface color, 1..4 = MRT, 0xFF = depth-only pass
    uint32_t color_formats[ROME_MAX_COLOR_ATTACHMENTS];
    uint32_t depth_format; // ROME_PASS_FMT_SURFACE, ROME_PASS_FMT_NONE, or ROME_TEX_FMT_* + 1
} RomePipelineConfig;

typedef struct RomePassDesc {
    uint32_t color_count; // 0 = depth-only (unless color_targets[0] == 0 and use_surface_color != 0)
    uint32_t color_targets[ROME_MAX_COLOR_ATTACHMENTS]; // 0 = surface color, >0 = TextureHandle.id
    uint32_t depth_target;      // 0 = surface depth (if use_surface_depth) or none; >0 = TextureHandle.id
    uint32_t use_surface_depth; // 1 = attach surface depth when depth_target == 0
    float clear_r;
    float clear_g;
    float clear_b;
    float clear_a;
    float clear_depth;
    uint32_t load_flags;
} RomePassDesc;

// ============================================================================
// Surface Lifecycle, Raw Input & Hardware Inspection
// ============================================================================

int32_t rome_gfx_has_display(void);

uint64_t rome_gfx_open(
    uint32_t width,
    uint32_t height,
    const uint8_t *title,
    size_t title_len,
    uint32_t present_mode,
    uint32_t enable_depth
);

uint64_t rome_gfx_open_offscreen(
    uint32_t width,
    uint32_t height,
    uint32_t enable_depth
);

void rome_gfx_close(uint64_t handle);

void rome_gfx_set_cursor_locked(uint64_t handle, uint32_t locked);

int32_t rome_gfx_poll_events(
    uint64_t handle,
    uint32_t *out_fb_w,
    uint32_t *out_fb_h,
    double *out_mouse_x,
    double *out_mouse_y,
    double *out_mouse_dx,
    double *out_mouse_dy,
    float *out_mouse_ndc_x,
    float *out_mouse_ndc_y,
    double *out_scroll_y,
    uint32_t *out_mouse_buttons,
    uint64_t *out_key_words,
    size_t out_key_words_len
);

uint64_t rome_gfx_device_info(
    uint64_t handle,
    uint32_t *out_vendor_id,
    uint32_t *out_device_id,
    uint32_t *out_api_version,
    uint32_t *out_is_discrete,
    uint8_t *out_name,
    size_t out_name_cap
);

uint64_t rome_gfx_probe_soa_ptr(const float *xs, const float *ys, uint64_t count);

// ============================================================================
// Generic Vulkan 1.3 RHI (Buffers + BDA, Bindless Textures/Samplers, PassDesc)
// ============================================================================

uint32_t rome_gfx_create_buffer(uint64_t handle, uint64_t byte_size, uint32_t usage_flags);
int32_t rome_gfx_upload_buffer_raw(
    uint64_t handle,
    uint32_t buf_id,
    uint64_t offset,
    const void *data,
    uint64_t byte_len
);
uint64_t rome_gfx_get_buffer_address(uint64_t handle, uint32_t buf_id);
void rome_gfx_destroy_buffer(uint64_t handle, uint32_t buf_id);

uint32_t rome_gfx_create_texture(
    uint64_t handle,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    uint32_t usage_flags,
    const uint8_t *pixels,
    size_t byte_len
);
void rome_gfx_destroy_texture(uint64_t handle, uint32_t tex_id);

uint32_t rome_gfx_create_sampler(
    uint64_t handle,
    uint32_t filter,
    uint32_t address_mode
);
void rome_gfx_destroy_sampler(uint64_t handle, uint32_t samp_id);

uint32_t rome_gfx_create_pipeline(
    uint64_t handle,
    const uint8_t *vert_spv,
    size_t vert_spv_len,
    const uint8_t *frag_spv,
    size_t frag_spv_len,
    const RomeVertexBinding *bindings,
    size_t binding_count,
    const RomeVertexAttr *attrs,
    size_t attr_count,
    const RomePipelineConfig *config
);
void rome_gfx_destroy_pipeline(uint64_t handle, uint32_t pipe_id);

// Returns: 0 = ready, 1 = frame skipped (minimized/resized; skip end_frame), < 0 = error.
int32_t rome_gfx_begin_frame(uint64_t handle);

int32_t rome_gfx_begin_pass(
    uint64_t handle,
    float clear_r,
    float clear_g,
    float clear_b,
    float clear_a,
    float clear_depth,
    uint32_t clear_flags
);

int32_t rome_gfx_begin_pass_desc(
    uint64_t handle,
    const RomePassDesc *desc
);

void rome_gfx_set_viewport(
    uint64_t handle,
    float x,
    float y,
    float width,
    float height,
    float min_depth,
    float max_depth
);

void rome_gfx_set_scissor(
    uint64_t handle,
    int32_t x,
    int32_t y,
    uint32_t width,
    uint32_t height
);

void rome_gfx_bind_pipeline(uint64_t handle, uint32_t pipe_id);

void rome_gfx_push_constants_raw(
    uint64_t handle,
    uint32_t offset,
    const void *data,
    uint32_t byte_len
);

void rome_gfx_bind_vertex_buffer(
    uint64_t handle,
    uint32_t slot,
    uint32_t buf_id,
    uint64_t offset
);

void rome_gfx_bind_index_buffer(
    uint64_t handle,
    uint32_t buf_id,
    uint64_t offset,
    uint32_t index_type
);

void rome_gfx_draw(
    uint64_t handle,
    uint32_t vertex_count,
    uint32_t instance_count,
    uint32_t first_vertex,
    uint32_t first_instance
);

void rome_gfx_draw_indexed(
    uint64_t handle,
    uint32_t index_count,
    uint32_t instance_count,
    uint32_t first_index,
    int32_t vertex_offset,
    uint32_t first_instance
);

void rome_gfx_end_pass(uint64_t handle);

// Ends command buffer, transitions target image, submits, and presents (windowed)
// or optionally copies raw RGBA8 pixels back to `out_rgba` (offscreen; 0 cost if empty/NULL).
int32_t rome_gfx_end_frame(uint64_t handle, uint8_t *out_rgba, size_t out_rgba_len);

#ifdef __cplusplus
}
#endif

#endif // ROME_GFX_H

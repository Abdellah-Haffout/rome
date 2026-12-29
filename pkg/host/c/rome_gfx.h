#ifndef ROME_GFX_H
#define ROME_GFX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Key bitflags returned by `rome_gfx_poll_events`.
#define ROME_KEY_W      (1u << 0)
#define ROME_KEY_A      (1u << 1)
#define ROME_KEY_S      (1u << 2)
#define ROME_KEY_D      (1u << 3)
#define ROME_KEY_SPACE  (1u << 4)
#define ROME_KEY_ESC    (1u << 5)
#define ROME_KEY_Q      (1u << 6)
#define ROME_KEY_E      (1u << 7)
#define ROME_KEY_PLUS   (1u << 8)
#define ROME_KEY_MINUS  (1u << 9)

// Mouse button bitflags returned by `rome_gfx_poll_events`.
#define ROME_MOUSE_LEFT   (1u << 0)
#define ROME_MOUSE_RIGHT  (1u << 1)
#define ROME_MOUSE_MIDDLE (1u << 2)

// Present mode preference passed to `rome_gfx_open` (falls back safely to FIFO).
#define ROME_PRESENT_FIFO      0u
#define ROME_PRESENT_MAILBOX   1u
#define ROME_PRESENT_IMMEDIATE 2u

// Hard per-frame instanced buffer cap (262,144 * 16 B = 4 MiB per frame-in-flight).
#define ROME_MAX_INSTANCES 262144u

// Exact 16-byte C ABI match for `@repr(C) pub struct Instance2D` in `rome.host`.
typedef struct RomeInstance2D {
    float x;
    float y;
    float radius;
    uint32_t rgba;
} RomeInstance2D;

// Returns `1` if an OS display (Wayland/X11) is available and `ROME_SKIP_LIVE_GPU != 1`, else `0`.
int32_t rome_gfx_has_display(void);

// Opens a GLFW window and initializes Vulkan (`DISCRETE_GPU` preferred) + swapchain + instanced pipeline.
// Set `ROME_VK_VALIDATION=1` in the environment to request `VK_LAYER_KHRONOS_validation`.
// Returns opaque non-zero handle on success, or `0` on failure.
uint64_t rome_gfx_open(
    uint32_t width,
    uint32_t height,
    const uint8_t *title,
    size_t title_len,
    uint32_t present_mode
);

// Opens a headless offscreen Vulkan target (ZERO GLFW, ZERO X11/Wayland display needed!).
// Uses the exact same 2D instanced SDF pipeline and prefers `R8G8B8A8_SRGB` to match screen color.
// Returns opaque non-zero handle on success, or `0` on failure.
uint64_t rome_gfx_open_offscreen(uint32_t width, uint32_t height);

// Cleanly destroys buffers, pipeline, swapchain/offscreen target, Vulkan device/instance, and GLFW window (if any). Safe with `0`.
void rome_gfx_close(uint64_t handle);

// Polls OS window/input events and drains accumulated vertical mouse scroll since last poll.
// `out_mouse_ndc_x/y` are HiDPI-safe normalized window coords in `[-1, +1]` (+X right, +Y up).
// Returns `1` while window remains open, `0` when closing.
int32_t rome_gfx_poll_events(
    uint64_t handle,
    uint32_t *out_fb_w,
    uint32_t *out_fb_h,
    double *out_mouse_x,
    double *out_mouse_y,
    float *out_mouse_ndc_x,
    float *out_mouse_ndc_y,
    double *out_scroll_y,
    uint32_t *out_mouse_buttons,
    uint32_t *out_key_bits
);

// Acquires swapchain image, clears to `(r, g, b, a)`, submits, and presents (0 instances).
int32_t rome_gfx_clear_present(uint64_t handle, float r, float g, float b, float a);

// Uploads `instance_count` `RomeInstance2D` records via persistent-mapped VkBuffer,
// draws all circles in one `vkCmdDraw(6, instance_count)` pass (`gl_VertexIndex`, zero vertex buffer),
// and presents. Returns `0` on success, `1` if skipped/rebuilt, `< 0` on fatal error.
int32_t rome_gfx_render_instances(
    uint64_t handle,
    float clear_r,
    float clear_g,
    float clear_b,
    float clear_a,
    float inv_half_w,
    float inv_half_h,
    float min_world_r,
    const RomeInstance2D *instances,
    uint64_t instance_count
);

// Renders `instance_count` `RomeInstance2D` records into the headless offscreen `VkImage`.
// If `out_rgba != NULL && out_rgba_len >= width * height * 4`, copies raw `RGBA8` pixels back to CPU.
// If `out_rgba == NULL || out_rgba_len == 0`, skips GPU->CPU readback completely (`0` readback cost).
// Returns `0` on success, `< 0` on error.
int32_t rome_gfx_render_offscreen_rgba(
    uint64_t handle,
    float clear_r,
    float clear_g,
    float clear_b,
    float clear_a,
    float inv_half_w,
    float inv_half_h,
    float min_world_r,
    const RomeInstance2D *instances,
    uint64_t instance_count,
    uint8_t *out_rgba,
    size_t out_rgba_len
);

// Copies selected Vulkan physical device metadata into caller-owned buffers.
// Returns byte length written to `out_name`.
uint64_t rome_gfx_device_info(
    uint64_t handle,
    uint32_t *out_vendor_id,
    uint32_t *out_device_id,
    uint32_t *out_api_version,
    uint32_t *out_is_discrete,
    uint8_t *out_name,
    size_t out_name_cap
);

// Zero-copy `@ptr` SoA verification probe: reads raw `const float *` slices directly from Blood
// without allocation or copy and returns an exact IEEE-754 bit XOR checksum.
uint64_t rome_gfx_probe_soa_ptr(const float *xs, const float *ys, uint64_t count);

#ifdef __cplusplus
}
#endif

#endif // ROME_GFX_H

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

// Mouse button bitflags returned by `rome_gfx_poll_events`.
#define ROME_MOUSE_LEFT   (1u << 0)
#define ROME_MOUSE_RIGHT  (1u << 1)
#define ROME_MOUSE_MIDDLE (1u << 2)

// Present mode preference passed to `rome_gfx_open` (falls back safely to FIFO).
#define ROME_PRESENT_FIFO      0u
#define ROME_PRESENT_MAILBOX   1u
#define ROME_PRESENT_IMMEDIATE 2u

// Returns `1` if an OS display (Wayland/X11) is available and `ROME_SKIP_LIVE_GPU != 1`, else `0`.
int32_t rome_gfx_has_display(void);

// Opens a GLFW window and initializes Vulkan (`DISCRETE_GPU` preferred) + swapchain + render pass.
// Set `ROME_VK_VALIDATION=1` in the environment to request `VK_LAYER_KHRONOS_validation`.
// Returns opaque non-zero handle on success, or `0` on failure.
uint64_t rome_gfx_open(
    uint32_t width,
    uint32_t height,
    const uint8_t *title,
    size_t title_len,
    uint32_t present_mode
);

// Cleanly destroys swapchain, Vulkan device/instance, and GLFW window. Safe to call with `0`.
void rome_gfx_close(uint64_t handle);

// Polls OS window/input events. Returns `1` while window remains open, `0` when closing.
int32_t rome_gfx_poll_events(
    uint64_t handle,
    uint32_t *out_fb_w,
    uint32_t *out_fb_h,
    double *out_mouse_x,
    double *out_mouse_y,
    uint32_t *out_mouse_buttons,
    uint32_t *out_key_bits
);

// Acquires swapchain image, runs the clear render pass `(r, g, b, a)`, submits, and presents.
// Handles resize (`VK_ERROR_OUT_OF_DATE_KHR`) and minimized windows cleanly.
// Returns `0` on success, `1` if frame was skipped (minimized/rebuilt), `< 0` on fatal error.
int32_t rome_gfx_clear_present(uint64_t handle, float r, float g, float b, float a);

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

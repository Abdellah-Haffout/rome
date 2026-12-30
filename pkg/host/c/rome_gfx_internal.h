#ifndef ROME_GFX_INTERNAL_H
#define ROME_GFX_INTERNAL_H

#include "rome_gfx.h"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <stddef.h>
#include <stdint.h>

#define ROME_MAX_FRAMES_IN_FLIGHT 2u
#define ROME_MAX_BUFFERS          256u
#define ROME_MAX_PIPELINES        64u
#define ROME_MAX_VERTEX_BINDINGS  8u
#define ROME_MAX_VERTEX_ATTRS     16u
#define ROME_DEFERRED_FREE_CAP    1024u

typedef struct RomeBufferSlot {
    int alive;
    uint32_t usage_flags;
    uint64_t byte_size;
    int is_rebar;
    VkBuffer bufs[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory mems[ROME_MAX_FRAMES_IN_FLIGHT];
    void *mapped[ROME_MAX_FRAMES_IN_FLIGHT];
} RomeBufferSlot;

typedef struct RomePipelineSlot {
    int alive;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    uint32_t push_size;
    VkShaderStageFlags push_stages;
} RomePipelineSlot;

typedef enum RomeDeferredKind {
    ROME_DEF_NONE = 0,
    ROME_DEF_BUFFER = 1,
    ROME_DEF_MEMORY = 2,
    ROME_DEF_PIPELINE = 3,
    ROME_DEF_PIPE_LAYOUT = 4,
} RomeDeferredKind;

typedef struct RomeDeferredItem {
    uint64_t retire_epoch;
    uint32_t kind;
    uint64_t vk_handle;
    void *mapped;
} RomeDeferredItem;

typedef struct RomeGfxContext {
    int is_offscreen;
    int glfw_ref_held;
    int enable_depth;
    int supports_non_solid_fill;
    GLFWwindow *window;

    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice phys_device;
    VkPhysicalDeviceProperties phys_props;
    uint32_t graphics_family;
    uint32_t present_family;
    VkDevice device;
    VkQueue graphics_queue;
    VkQueue present_queue;

    // Active color format & per-frame-in-flight depth attachments (prevents WAW hazards!).
    VkFormat active_color_format;
    VkFormat depth_format;
    VkImage depth_images[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory depth_mems[ROME_MAX_FRAMES_IN_FLIGHT];
    VkImageView depth_views[ROME_MAX_FRAMES_IN_FLIGHT];

    // Windowed swapchain state.
    VkSwapchainKHR swapchain;
    VkFormat swapchain_format;
    VkExtent2D swapchain_extent;
    uint32_t preferred_present_mode;
    VkPresentModeKHR active_present_mode;
    uint32_t image_count;
    VkImage *images;
    VkImageView *image_views;
    // Indexed by acquired `image_index` (sized to `image_count`) per Vulkan sync spec.
    VkSemaphore *render_finished;

    // Headless offscreen target (ZERO GLFW / Swapchain), per-frame-in-flight (prevents WAW!).
    uint32_t off_width;
    uint32_t off_height;
    VkFormat off_format;
    VkImage off_images[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory off_image_mems[ROME_MAX_FRAMES_IN_FLIGHT];
    VkImageView off_image_views[ROME_MAX_FRAMES_IN_FLIGHT];
    VkBuffer readback_buf;
    VkDeviceMemory readback_mem;
    void *readback_mapped;
    VkDeviceSize readback_size;

    // Generic RHI resource pools + Deferred Free queue (no vkDeviceWaitIdle during gameplay!).
    RomeBufferSlot buffers[ROME_MAX_BUFFERS];
    RomePipelineSlot pipelines[ROME_MAX_PIPELINES];
    RomeDeferredItem deferred[ROME_DEFERRED_FREE_CAP];
    uint32_t deferred_count;
    uint64_t frame_epoch;
    uint64_t slot_epoch[ROME_MAX_FRAMES_IN_FLIGHT];
    int slot_busy[ROME_MAX_FRAMES_IN_FLIGHT];

    // Frame synchronization & active recording state.
    VkCommandPool command_pool;
    VkCommandBuffer command_buffers[ROME_MAX_FRAMES_IN_FLIGHT];
    VkSemaphore image_available[ROME_MAX_FRAMES_IN_FLIGHT];
    VkFence in_flight[ROME_MAX_FRAMES_IN_FLIGHT];
    uint32_t current_frame;
    uint32_t acquired_image_index;
    int frame_in_progress;
    int pass_in_progress;
    int color_transitioned;
    int depth_transitioned;
    uint32_t bound_pipe_id;

    // Window event & raw mouse delta state.
    int framebuffer_resized;
    double scroll_y_accum;
    int cursor_locked;
    int mouse_delta_reset;
    double last_mouse_x;
    double last_mouse_y;
} RomeGfxContext;

// rome_vk_device.c
int rome_vk_has_instance_layer(const char *layer_name);
int rome_vk_has_instance_ext(const char *ext_name);
int rome_vk_find_memory_type(
    VkPhysicalDevice phys,
    uint32_t type_filter,
    VkMemoryPropertyFlags required
);
int rome_vk_create_instance(
    RomeGfxContext *ctx,
    const char *const *extra_exts,
    uint32_t extra_ext_count
);
int rome_vk_pick_physical_device(RomeGfxContext *ctx);
int rome_vk_create_logical_device_and_sync(RomeGfxContext *ctx);
int rome_vk_create_depth_resources(RomeGfxContext *ctx, uint32_t width, uint32_t height);
void rome_vk_destroy_depth_resources(RomeGfxContext *ctx);

// rome_vk_swapchain.c
int rome_vk_create_swapchain_resources(RomeGfxContext *ctx);
void rome_vk_destroy_swapchain_resources(RomeGfxContext *ctx);
int rome_vk_recreate_swapchain(RomeGfxContext *ctx);
void rome_glfw_release_ref(void);

// rome_vk_offscreen.c
int rome_vk_create_offscreen_resources(RomeGfxContext *ctx, uint32_t width, uint32_t height);
void rome_vk_destroy_offscreen_resources(RomeGfxContext *ctx);

// rome_vk_rhi.c
void rome_rhi_flush_deferred(RomeGfxContext *ctx, int force_all);
void rome_rhi_destroy_all_resources(RomeGfxContext *ctx);

#endif // ROME_GFX_INTERNAL_H

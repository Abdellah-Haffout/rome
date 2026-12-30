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

typedef struct RomeGfxContext {
    int is_offscreen;
    int glfw_ref_held;
    int enable_depth;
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

    // Active color & optional depth format used by Vulkan 1.3 Dynamic Rendering pipelines.
    VkFormat active_color_format;
    VkFormat depth_format;
    VkImage depth_image;
    VkDeviceMemory depth_mem;
    VkImageView depth_view;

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

    // Headless offscreen target (ZERO GLFW / Swapchain).
    uint32_t off_width;
    uint32_t off_height;
    VkFormat off_format;
    VkImage off_image;
    VkDeviceMemory off_image_mem;
    VkImageView off_image_view;
    VkBuffer readback_buf;
    VkDeviceMemory readback_mem;
    void *readback_mapped;
    VkDeviceSize readback_size;

    // Generic RHI resource pools (0 heap allocs during rendering).
    RomeBufferSlot buffers[ROME_MAX_BUFFERS];
    RomePipelineSlot pipelines[ROME_MAX_PIPELINES];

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

    // Window event state.
    int framebuffer_resized;
    double scroll_y_accum;
} RomeGfxContext;

// rome_vk_device.c
int rome_vk_has_instance_layer(const char *layer_name);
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
void rome_rhi_destroy_all_resources(RomeGfxContext *ctx);

#endif // ROME_GFX_INTERNAL_H

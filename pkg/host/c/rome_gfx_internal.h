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
#define ROME_DEFERRED_FREE_CAP    2048u

#define ROME_GLOBAL_PUSH_STAGES \
    (VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT)

typedef struct RomeBufferSlot {
    int alive;
    uint32_t usage_flags;
    uint64_t byte_size;
    int is_rebar;
    int has_bda;
    VkBuffer bufs[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory mems[ROME_MAX_FRAMES_IN_FLIGHT];
    void *mapped[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceAddress addrs[ROME_MAX_FRAMES_IN_FLIGHT];
} RomeBufferSlot;

typedef struct RomeTextureSlot {
    int alive;
    int retiring;
    uint32_t width;
    uint32_t height;
    uint32_t mip_levels;
    uint32_t format_id;
    uint32_t usage_flags;
    VkFormat vk_format;
    VkImageAspectFlags aspect;
    VkImage images[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory mems[ROME_MAX_FRAMES_IN_FLIGHT];
    VkImageView views[ROME_MAX_FRAMES_IN_FLIGHT];
    VkImageLayout layouts[ROME_MAX_FRAMES_IN_FLIGHT];
} RomeTextureSlot;

typedef struct RomeSamplerSlot {
    int alive;
    int retiring;
    VkSampler sampler;
} RomeSamplerSlot;

typedef struct RomePipelineSlot {
    int alive;
    VkPipeline pipeline;
} RomePipelineSlot;

typedef enum RomeDeferredKind {
    ROME_DEF_NONE = 0,
    ROME_DEF_BUFFER = 1,
    ROME_DEF_MEMORY = 2,
    ROME_DEF_PIPELINE = 3,
    ROME_DEF_PIPE_LAYOUT = 4,
    ROME_DEF_IMAGE = 5,
    ROME_DEF_IMAGE_VIEW = 6,
    ROME_DEF_SAMPLER = 7,
    ROME_DEF_TEX_SLOT_RELEASE = 8,
    ROME_DEF_SAMP_SLOT_RELEASE = 9,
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
    int supports_anisotropy;
    float max_anisotropy;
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

    // Permanent Global Bindless Set 0 (`binding 0 = texture2D[]`, `binding 1 = sampler[]`)
    // + ONE shared VkPipelineLayout (128 B push constants) for all shaders!
    VkDescriptorSetLayout bindless_set_layout;
    VkDescriptorPool bindless_pool;
    VkDescriptorSet bindless_sets[ROME_MAX_FRAMES_IN_FLIGHT];
    VkPipelineLayout global_pipeline_layout;

    // Generic RHI resource pools + Deferred Free queue (no vkDeviceWaitIdle during gameplay!).
    RomeBufferSlot buffers[ROME_MAX_BUFFERS];
    RomeTextureSlot textures[ROME_MAX_TEXTURES];
    RomeSamplerSlot samplers[ROME_MAX_SAMPLERS];
    RomePipelineSlot pipelines[ROME_MAX_PIPELINES];
    RomeDeferredItem deferred[ROME_DEFERRED_FREE_CAP];
    uint32_t deferred_count;
    uint64_t frame_epoch;
    uint64_t slot_epoch[ROME_MAX_FRAMES_IN_FLIGHT];
    int slot_busy[ROME_MAX_FRAMES_IN_FLIGHT];

    // Dedicated upload command buffer & fence for staging texture uploads (avoids device idle).
    VkCommandBuffer upload_cmd;
    VkFence upload_fence;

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
    int bindless_bound;
    uint32_t bound_pipe_id;

    // Active pass texture attachments (automatically transitioned back to SHADER_READ on end_pass!).
    uint32_t pass_color_count;
    uint32_t pass_color_tex_ids[ROME_MAX_COLOR_ATTACHMENTS];
    uint32_t pass_depth_tex_id;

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

// rome_vk_texture.c
VkFormat rome_vk_map_tex_format(uint32_t fmt_id);
int rome_vk_create_bindless_resources(RomeGfxContext *ctx);
void rome_vk_destroy_bindless_resources(RomeGfxContext *ctx);
void rome_vk_destroy_all_textures_and_samplers(RomeGfxContext *ctx);
void rome_vk_transition_image(
    VkCommandBuffer cb,
    VkImage image,
    VkImageAspectFlags aspect,
    VkImageLayout old_layout,
    VkImageLayout new_layout,
    VkPipelineStageFlags src_stage,
    VkAccessFlags src_access,
    VkPipelineStageFlags dst_stage,
    VkAccessFlags dst_access
);
void rome_vk_transition_tex_slot(
    VkCommandBuffer cb,
    RomeTextureSlot *slot,
    uint32_t copy_idx,
    VkImageLayout new_layout,
    VkPipelineStageFlags dst_stage,
    VkAccessFlags dst_access
);

// rome_vk_rhi.c
void rome_rhi_enqueue_deferred(RomeGfxContext *ctx, uint32_t kind, uint64_t vk_handle, void *mapped);
void rome_rhi_flush_deferred(RomeGfxContext *ctx, int force_all);
void rome_rhi_destroy_all_resources(RomeGfxContext *ctx);

#endif // ROME_GFX_INTERNAL_H

#include "rome_gfx.h"
#include "rome_shaders_spv.h"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(RomeInstance2D) == 16u, "RomeInstance2D must be exactly 16 bytes");

#define ROME_MAX_FRAMES_IN_FLIGHT 2u

static int g_glfw_refcount = 0;

typedef struct RomeGfxContext {
    int is_offscreen;
    int glfw_ref_held;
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

    VkSwapchainKHR swapchain;
    VkFormat swapchain_format;
    VkExtent2D swapchain_extent;
    uint32_t preferred_present_mode;
    VkPresentModeKHR active_present_mode;
    uint32_t image_count;
    VkImage *images;
    VkImageView *image_views;
    VkRenderPass render_pass;
    VkFramebuffer *framebuffers;
    // Indexed by acquired `image_index` (sized to `image_count`) per Vulkan sync spec.
    VkSemaphore *render_finished;

    // Headless offscreen target (ZERO GLFW/Swapchain; shares `render_pass`, `pipeline`, `inst_buf`).
    uint32_t off_width;
    uint32_t off_height;
    VkFormat off_format;
    VkImage off_image;
    VkDeviceMemory off_image_mem;
    VkImageView off_image_view;
    VkFramebuffer off_framebuffer;
    VkBuffer readback_buf;
    VkDeviceMemory readback_mem;
    void *readback_mapped;
    VkDeviceSize readback_size;

    // 2D instanced SDF pipeline (built once with dynamic viewport/scissor; zero vertex buffer).
    VkPipelineLayout pipeline_layout;
    VkPipeline pipeline;

    // Persistently-mapped double-buffered instance storage (prefers ReBAR DEVICE_LOCAL|HOST_VISIBLE).
    VkBuffer inst_buf[ROME_MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory inst_mem[ROME_MAX_FRAMES_IN_FLIGHT];
    void *inst_mapped[ROME_MAX_FRAMES_IN_FLIGHT];
    int inst_is_rebar;

    VkCommandPool command_pool;
    VkCommandBuffer command_buffers[ROME_MAX_FRAMES_IN_FLIGHT];
    VkSemaphore image_available[ROME_MAX_FRAMES_IN_FLIGHT];
    VkFence in_flight[ROME_MAX_FRAMES_IN_FLIGHT];
    uint32_t current_frame;
    int framebuffer_resized;
    double scroll_y_accum;
} RomeGfxContext;

static void rome_scroll_cb(GLFWwindow *win, double xoffset, double yoffset) {
    (void)xoffset;
    RomeGfxContext *ctx = (RomeGfxContext *)glfwGetWindowUserPointer(win);
    if (ctx) {
        ctx->scroll_y_accum += yoffset;
    }
}

int32_t rome_gfx_has_display(void) {
    const char *skip = getenv("ROME_SKIP_LIVE_GPU");
    if (skip != NULL && strcmp(skip, "1") == 0) {
        return 0;
    }
    const char *wayland = getenv("WAYLAND_DISPLAY");
    if (wayland != NULL && wayland[0] != '\0') {
        return 1;
    }
    const char *x11 = getenv("DISPLAY");
    if (x11 != NULL && x11[0] != '\0') {
        return 1;
    }
    return 0;
}

static int has_instance_layer(const char *layer_name) {
    uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, NULL) != VK_SUCCESS || count == 0) {
        return 0;
    }
    VkLayerProperties *props = (VkLayerProperties *)calloc(count, sizeof(*props));
    if (!props) return 0;
    vkEnumerateInstanceLayerProperties(&count, props);
    int found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (strcmp(props[i].layerName, layer_name) == 0) {
            found = 1;
            break;
        }
    }
    free(props);
    return found;
}

static VkPresentModeKHR choose_present_mode(
    VkPhysicalDevice dev,
    VkSurfaceKHR surface,
    uint32_t preferred
) {
    uint32_t count = 0;
    if (vkGetPhysicalDeviceSurfacePresentModesKHR(dev, surface, &count, NULL) != VK_SUCCESS || count == 0) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    VkPresentModeKHR *modes = (VkPresentModeKHR *)calloc(count, sizeof(*modes));
    if (!modes) return VK_PRESENT_MODE_FIFO_KHR;
    vkGetPhysicalDeviceSurfacePresentModesKHR(dev, surface, &count, modes);

    int has_mailbox = 0;
    int has_immediate = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) has_mailbox = 1;
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has_immediate = 1;
    }
    free(modes);

    if (preferred == ROME_PRESENT_MAILBOX && has_mailbox) {
        return VK_PRESENT_MODE_MAILBOX_KHR;
    }
    if (preferred == ROME_PRESENT_IMMEDIATE) {
        if (has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
        if (has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

static void rome_fb_resize_cb(GLFWwindow *win, int w, int h) {
    (void)w;
    (void)h;
    RomeGfxContext *ctx = (RomeGfxContext *)glfwGetWindowUserPointer(win);
    if (ctx) {
        ctx->framebuffer_resized = 1;
    }
}

static int find_queue_families(
    VkPhysicalDevice dev,
    VkSurfaceKHR surface,
    uint32_t *out_gfx,
    uint32_t *out_present
) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, NULL);
    if (count == 0) return 0;

    VkQueueFamilyProperties *props = (VkQueueFamilyProperties *)calloc(count, sizeof(*props));
    if (!props) return 0;
    vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, props);

    int has_gfx = 0;
    int has_present = 0;
    uint32_t gfx = 0;
    uint32_t present = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if ((props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && !has_gfx) {
            gfx = i;
            has_gfx = 1;
        }
        VkBool32 sup = VK_FALSE;
        if (vkGetPhysicalDeviceSurfaceSupportKHR(dev, i, surface, &sup) == VK_SUCCESS && sup && !has_present) {
            present = i;
            has_present = 1;
        }
        if (has_gfx && has_present && gfx == present) break;
    }
    free(props);
    if (!has_gfx || !has_present) return 0;
    *out_gfx = gfx;
    *out_present = present;
    return 1;
}

static int device_has_swapchain_ext(VkPhysicalDevice dev) {
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(dev, NULL, &count, NULL) != VK_SUCCESS || count == 0) {
        return 0;
    }
    VkExtensionProperties *exts = (VkExtensionProperties *)calloc(count, sizeof(*exts));
    if (!exts) return 0;
    vkEnumerateDeviceExtensionProperties(dev, NULL, &count, exts);
    int found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (strcmp(exts[i].extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            found = 1;
            break;
        }
    }
    free(exts);
    return found;
}

static int find_graphics_family_only(VkPhysicalDevice dev, uint32_t *out_gfx) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, NULL);
    if (count == 0) return 0;

    VkQueueFamilyProperties *props = (VkQueueFamilyProperties *)calloc(count, sizeof(*props));
    if (!props) return 0;
    vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, props);

    int found = 0;
    uint32_t gfx = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            gfx = i;
            found = 1;
            break;
        }
    }
    free(props);
    if (!found) return 0;
    *out_gfx = gfx;
    return 1;
}

static int pick_physical_device(RomeGfxContext *ctx) {
    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(ctx->instance, &count, NULL) != VK_SUCCESS || count == 0) {
        return 0;
    }
    VkPhysicalDevice *devs = (VkPhysicalDevice *)calloc(count, sizeof(*devs));
    if (!devs) return 0;
    vkEnumeratePhysicalDevices(ctx->instance, &count, devs);

    int best_score = -1;
    VkPhysicalDevice best_dev = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties best_props;
    uint32_t best_gfx = 0;
    uint32_t best_present = 0;
    memset(&best_props, 0, sizeof(best_props));

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t gfx = 0, present = 0;
        if (ctx->is_offscreen) {
            if (!find_graphics_family_only(devs[i], &gfx)) continue;
            present = gfx;
        } else {
            if (!device_has_swapchain_ext(devs[i])) continue;
            if (!find_queue_families(devs[i], ctx->surface, &gfx, &present)) continue;

            uint32_t fmt_count = 0, mode_count = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(devs[i], ctx->surface, &fmt_count, NULL);
            vkGetPhysicalDeviceSurfacePresentModesKHR(devs[i], ctx->surface, &mode_count, NULL);
            if (fmt_count == 0 || mode_count == 0) continue;
        }

        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(devs[i], &props);
        int score = 10;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            score = 1000;
        } else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
            score = 100;
        }
        if (score > best_score) {
            best_score = score;
            best_dev = devs[i];
            best_props = props;
            best_gfx = gfx;
            best_present = present;
        }
    }
    free(devs);

    if (best_dev == VK_NULL_HANDLE) return 0;
    ctx->phys_device = best_dev;
    ctx->phys_props = best_props;
    ctx->graphics_family = best_gfx;
    ctx->present_family = best_present;
    return 1;
}

static void destroy_pipeline(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    if (ctx->pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(ctx->device, ctx->pipeline, NULL);
        ctx->pipeline = VK_NULL_HANDLE;
    }
    if (ctx->pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(ctx->device, ctx->pipeline_layout, NULL);
        ctx->pipeline_layout = VK_NULL_HANDLE;
    }
}

static int create_inst2d_pipeline(RomeGfxContext *ctx) {
    if (ctx->render_pass == VK_NULL_HANDLE) return 0;

    VkShaderModuleCreateInfo vs_ci;
    memset(&vs_ci, 0, sizeof(vs_ci));
    vs_ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    vs_ci.codeSize = sizeof(rome_inst2d_vert_spv);
    vs_ci.pCode = rome_inst2d_vert_spv;

    VkShaderModule vert_mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(ctx->device, &vs_ci, NULL, &vert_mod) != VK_SUCCESS) {
        return 0;
    }

    VkShaderModuleCreateInfo fs_ci;
    memset(&fs_ci, 0, sizeof(fs_ci));
    fs_ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    fs_ci.codeSize = sizeof(rome_inst2d_frag_spv);
    fs_ci.pCode = rome_inst2d_frag_spv;

    VkShaderModule frag_mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(ctx->device, &fs_ci, NULL, &frag_mod) != VK_SUCCESS) {
        vkDestroyShaderModule(ctx->device, vert_mod, NULL);
        return 0;
    }

    VkPipelineShaderStageCreateInfo stages[2];
    memset(stages, 0, sizeof(stages));
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert_mod;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag_mod;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding;
    binding.binding = 0u;
    binding.stride = (uint32_t)sizeof(RomeInstance2D);
    binding.inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;

    VkVertexInputAttributeDescription attrs[3];
    attrs[0].location = 0u;
    attrs[0].binding = 0u;
    attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
    attrs[0].offset = (uint32_t)offsetof(RomeInstance2D, x);

    attrs[1].location = 1u;
    attrs[1].binding = 0u;
    attrs[1].format = VK_FORMAT_R32_SFLOAT;
    attrs[1].offset = (uint32_t)offsetof(RomeInstance2D, radius);

    attrs[2].location = 2u;
    attrs[2].binding = 0u;
    attrs[2].format = VK_FORMAT_R32_UINT;
    attrs[2].offset = (uint32_t)offsetof(RomeInstance2D, rgba);

    VkPipelineVertexInputStateCreateInfo vi;
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1u;
    vi.pVertexBindingDescriptions = &binding;
    vi.vertexAttributeDescriptionCount = 3u;
    vi.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia;
    memset(&ia, 0, sizeof(ia));
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp;
    memset(&vp, 0, sizeof(vp));
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1u;
    vp.scissorCount = 1u;

    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn;
    memset(&dyn, 0, sizeof(dyn));
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2u;
    dyn.pDynamicStates = dyn_states;

    VkPipelineRasterizationStateCreateInfo rast;
    memset(&rast, 0, sizeof(rast));
    rast.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rast.polygonMode = VK_POLYGON_MODE_FILL;
    rast.cullMode = VK_CULL_MODE_NONE;
    rast.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rast.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof(ms));
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blend_att;
    memset(&blend_att, 0, sizeof(blend_att));
    blend_att.blendEnable = VK_TRUE;
    blend_att.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_att.colorBlendOp = VK_BLEND_OP_ADD;
    blend_att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_att.alphaBlendOp = VK_BLEND_OP_ADD;
    blend_att.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo blend;
    memset(&blend, 0, sizeof(blend));
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1u;
    blend.pAttachments = &blend_att;

    VkPushConstantRange pc_range;
    pc_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pc_range.offset = 0u;
    pc_range.size = 16u;

    VkPipelineLayoutCreateInfo pl_ci;
    memset(&pl_ci, 0, sizeof(pl_ci));
    pl_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pl_ci.pushConstantRangeCount = 1u;
    pl_ci.pPushConstantRanges = &pc_range;

    if (vkCreatePipelineLayout(ctx->device, &pl_ci, NULL, &ctx->pipeline_layout) != VK_SUCCESS) {
        vkDestroyShaderModule(ctx->device, frag_mod, NULL);
        vkDestroyShaderModule(ctx->device, vert_mod, NULL);
        return 0;
    }

    VkGraphicsPipelineCreateInfo gp_ci;
    memset(&gp_ci, 0, sizeof(gp_ci));
    gp_ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gp_ci.stageCount = 2u;
    gp_ci.pStages = stages;
    gp_ci.pVertexInputState = &vi;
    gp_ci.pInputAssemblyState = &ia;
    gp_ci.pViewportState = &vp;
    gp_ci.pRasterizationState = &rast;
    gp_ci.pMultisampleState = &ms;
    gp_ci.pColorBlendState = &blend;
    gp_ci.pDynamicState = &dyn;
    gp_ci.layout = ctx->pipeline_layout;
    gp_ci.renderPass = ctx->render_pass;
    gp_ci.subpass = 0u;

    VkResult pr = vkCreateGraphicsPipelines(ctx->device, VK_NULL_HANDLE, 1u, &gp_ci, NULL, &ctx->pipeline);
    vkDestroyShaderModule(ctx->device, frag_mod, NULL);
    vkDestroyShaderModule(ctx->device, vert_mod, NULL);
    if (pr != VK_SUCCESS) {
        destroy_pipeline(ctx);
        return 0;
    }
    return 1;
}

static int find_memory_type(
    VkPhysicalDevice phys,
    uint32_t type_filter,
    VkMemoryPropertyFlags required,
    uint32_t *out_index
) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) &&
            ((mp.memoryTypes[i].propertyFlags & required) == required)) {
            *out_index = i;
            return 1;
        }
    }
    return 0;
}

static int create_instance_buffers(RomeGfxContext *ctx) {
    const VkDeviceSize byte_size = (VkDeviceSize)ROME_MAX_INSTANCES * (VkDeviceSize)sizeof(RomeInstance2D);
    ctx->inst_is_rebar = 0;
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        VkBufferCreateInfo b_ci;
        memset(&b_ci, 0, sizeof(b_ci));
        b_ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        b_ci.size = byte_size;
        b_ci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        b_ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(ctx->device, &b_ci, NULL, &ctx->inst_buf[i]) != VK_SUCCESS) {
            return 0;
        }
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(ctx->device, ctx->inst_buf[i], &req);

        uint32_t mem_idx = 0;
        VkMemoryPropertyFlags rebar_flags =
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkMemoryPropertyFlags host_flags =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        if (find_memory_type(ctx->phys_device, req.memoryTypeBits, rebar_flags, &mem_idx)) {
            ctx->inst_is_rebar = 1;
        } else if (!find_memory_type(ctx->phys_device, req.memoryTypeBits, host_flags, &mem_idx)) {
            return 0;
        }

        VkMemoryAllocateInfo a_ci;
        memset(&a_ci, 0, sizeof(a_ci));
        a_ci.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        a_ci.allocationSize = req.size;
        a_ci.memoryTypeIndex = mem_idx;
        if (vkAllocateMemory(ctx->device, &a_ci, NULL, &ctx->inst_mem[i]) != VK_SUCCESS) {
            return 0;
        }
        if (vkBindBufferMemory(ctx->device, ctx->inst_buf[i], ctx->inst_mem[i], 0) != VK_SUCCESS) {
            return 0;
        }
        if (vkMapMemory(ctx->device, ctx->inst_mem[i], 0, byte_size, 0, &ctx->inst_mapped[i]) != VK_SUCCESS) {
            return 0;
        }
    }
    return 1;
}

static void destroy_swapchain_resources(RomeGfxContext *ctx, int destroy_render_pass) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    if (ctx->render_finished) {
        for (uint32_t i = 0; i < ctx->image_count; ++i) {
            if (ctx->render_finished[i] != VK_NULL_HANDLE) {
                vkDestroySemaphore(ctx->device, ctx->render_finished[i], NULL);
            }
        }
        free(ctx->render_finished);
        ctx->render_finished = NULL;
    }
    if (ctx->framebuffers) {
        for (uint32_t i = 0; i < ctx->image_count; ++i) {
            if (ctx->framebuffers[i] != VK_NULL_HANDLE) {
                vkDestroyFramebuffer(ctx->device, ctx->framebuffers[i], NULL);
            }
        }
        free(ctx->framebuffers);
        ctx->framebuffers = NULL;
    }
    if (destroy_render_pass && ctx->render_pass != VK_NULL_HANDLE) {
        destroy_pipeline(ctx);
        vkDestroyRenderPass(ctx->device, ctx->render_pass, NULL);
        ctx->render_pass = VK_NULL_HANDLE;
    }
    if (ctx->image_views) {
        for (uint32_t i = 0; i < ctx->image_count; ++i) {
            if (ctx->image_views[i] != VK_NULL_HANDLE) {
                vkDestroyImageView(ctx->device, ctx->image_views[i], NULL);
            }
        }
        free(ctx->image_views);
        ctx->image_views = NULL;
    }
    if (ctx->images) {
        free(ctx->images);
        ctx->images = NULL;
    }
    if (ctx->swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(ctx->device, ctx->swapchain, NULL);
        ctx->swapchain = VK_NULL_HANDLE;
    }
    ctx->image_count = 0;
}

static int create_swapchain_resources(RomeGfxContext *ctx) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx->phys_device, ctx->surface, &caps) != VK_SUCCESS) {
        return 0;
    }

    uint32_t fmt_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->phys_device, ctx->surface, &fmt_count, NULL);
    if (fmt_count == 0) return 0;
    VkSurfaceFormatKHR *fmts = (VkSurfaceFormatKHR *)calloc(fmt_count, sizeof(*fmts));
    if (!fmts) return 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->phys_device, ctx->surface, &fmt_count, fmts);

    VkSurfaceFormatKHR chosen_fmt = fmts[0];
    for (uint32_t i = 0; i < fmt_count; ++i) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_SRGB &&
            fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen_fmt = fmts[i];
            break;
        }
    }
    free(fmts);

    VkExtent2D extent;
    if (caps.currentExtent.width != UINT32_MAX) {
        extent = caps.currentExtent;
    } else {
        int fbw = 0, fbh = 0;
        glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
        if (fbw <= 0 || fbh <= 0) return 0;
        extent.width = (uint32_t)fbw;
        extent.height = (uint32_t)fbh;
        if (extent.width < caps.minImageExtent.width) extent.width = caps.minImageExtent.width;
        if (extent.width > caps.maxImageExtent.width) extent.width = caps.maxImageExtent.width;
        if (extent.height < caps.minImageExtent.height) extent.height = caps.minImageExtent.height;
        if (extent.height > caps.maxImageExtent.height) extent.height = caps.maxImageExtent.height;
    }
    if (extent.width == 0 || extent.height == 0) return 0;

    uint32_t desired_images = caps.minImageCount + 1u;
    if (caps.maxImageCount > 0 && desired_images > caps.maxImageCount) {
        desired_images = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR sc_ci;
    memset(&sc_ci, 0, sizeof(sc_ci));
    sc_ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sc_ci.surface = ctx->surface;
    sc_ci.minImageCount = desired_images;
    sc_ci.imageFormat = chosen_fmt.format;
    sc_ci.imageColorSpace = chosen_fmt.colorSpace;
    sc_ci.imageExtent = extent;
    sc_ci.imageArrayLayers = 1;
    sc_ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    uint32_t queue_indices[2] = { ctx->graphics_family, ctx->present_family };
    if (ctx->graphics_family != ctx->present_family) {
        sc_ci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        sc_ci.queueFamilyIndexCount = 2;
        sc_ci.pQueueFamilyIndices = queue_indices;
    } else {
        sc_ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    sc_ci.preTransform = caps.currentTransform;
    sc_ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    ctx->active_present_mode = choose_present_mode(
        ctx->phys_device,
        ctx->surface,
        ctx->preferred_present_mode
    );
    sc_ci.presentMode = ctx->active_present_mode;
    sc_ci.clipped = VK_TRUE;

    VkFormat prev_format = ctx->swapchain_format;
    if (vkCreateSwapchainKHR(ctx->device, &sc_ci, NULL, &ctx->swapchain) != VK_SUCCESS) {
        return 0;
    }
    ctx->swapchain_format = chosen_fmt.format;
    ctx->swapchain_extent = extent;

    vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &ctx->image_count, NULL);
    ctx->images = (VkImage *)calloc(ctx->image_count, sizeof(VkImage));
    ctx->image_views = (VkImageView *)calloc(ctx->image_count, sizeof(VkImageView));
    ctx->framebuffers = (VkFramebuffer *)calloc(ctx->image_count, sizeof(VkFramebuffer));
    ctx->render_finished = (VkSemaphore *)calloc(ctx->image_count, sizeof(VkSemaphore));
    if (!ctx->images || !ctx->image_views || !ctx->framebuffers || !ctx->render_finished) {
        destroy_swapchain_resources(ctx, 0);
        return 0;
    }
    vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &ctx->image_count, ctx->images);

    for (uint32_t i = 0; i < ctx->image_count; ++i) {
        VkImageViewCreateInfo iv_ci;
        memset(&iv_ci, 0, sizeof(iv_ci));
        iv_ci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        iv_ci.image = ctx->images[i];
        iv_ci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        iv_ci.format = ctx->swapchain_format;
        iv_ci.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv_ci.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv_ci.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv_ci.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv_ci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        iv_ci.subresourceRange.baseMipLevel = 0;
        iv_ci.subresourceRange.levelCount = 1;
        iv_ci.subresourceRange.baseArrayLayer = 0;
        iv_ci.subresourceRange.layerCount = 1;
        if (vkCreateImageView(ctx->device, &iv_ci, NULL, &ctx->image_views[i]) != VK_SUCCESS) {
            destroy_swapchain_resources(ctx, 0);
            return 0;
        }
    }

    // Build `render_pass` and `pipeline` once (only recreate if surface format actually changes).
    if (ctx->render_pass != VK_NULL_HANDLE && prev_format != ctx->swapchain_format) {
        destroy_pipeline(ctx);
        vkDestroyRenderPass(ctx->device, ctx->render_pass, NULL);
        ctx->render_pass = VK_NULL_HANDLE;
    }
    if (ctx->render_pass == VK_NULL_HANDLE) {
        VkAttachmentDescription color_att;
        memset(&color_att, 0, sizeof(color_att));
        color_att.format = ctx->swapchain_format;
        color_att.samples = VK_SAMPLE_COUNT_1_BIT;
        color_att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color_att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color_att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color_att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color_att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentReference color_ref;
        color_ref.attachment = 0;
        color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass;
        memset(&subpass, 0, sizeof(subpass));
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_ref;

        VkSubpassDependency dep;
        memset(&dep, 0, sizeof(dep));
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rp_ci;
        memset(&rp_ci, 0, sizeof(rp_ci));
        rp_ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rp_ci.attachmentCount = 1;
        rp_ci.pAttachments = &color_att;
        rp_ci.subpassCount = 1;
        rp_ci.pSubpasses = &subpass;
        rp_ci.dependencyCount = 1;
        rp_ci.pDependencies = &dep;

        if (vkCreateRenderPass(ctx->device, &rp_ci, NULL, &ctx->render_pass) != VK_SUCCESS) {
            destroy_swapchain_resources(ctx, 1);
            return 0;
        }
    }
    if (ctx->pipeline == VK_NULL_HANDLE) {
        if (!create_inst2d_pipeline(ctx)) {
            destroy_swapchain_resources(ctx, 1);
            return 0;
        }
    }

    for (uint32_t i = 0; i < ctx->image_count; ++i) {
        VkFramebufferCreateInfo fb_ci;
        memset(&fb_ci, 0, sizeof(fb_ci));
        fb_ci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb_ci.renderPass = ctx->render_pass;
        fb_ci.attachmentCount = 1;
        fb_ci.pAttachments = &ctx->image_views[i];
        fb_ci.width = ctx->swapchain_extent.width;
        fb_ci.height = ctx->swapchain_extent.height;
        fb_ci.layers = 1;
        if (vkCreateFramebuffer(ctx->device, &fb_ci, NULL, &ctx->framebuffers[i]) != VK_SUCCESS) {
            destroy_swapchain_resources(ctx, 0);
            return 0;
        }
    }

    VkSemaphoreCreateInfo sem_ci;
    memset(&sem_ci, 0, sizeof(sem_ci));
    sem_ci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (uint32_t i = 0; i < ctx->image_count; ++i) {
        if (vkCreateSemaphore(ctx->device, &sem_ci, NULL, &ctx->render_finished[i]) != VK_SUCCESS) {
            destroy_swapchain_resources(ctx, 0);
            return 0;
        }
    }
    return 1;
}

static int recreate_swapchain(RomeGfxContext *ctx) {
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
    if (fbw <= 0 || fbh <= 0) {
        return 0;
    }
    vkDeviceWaitIdle(ctx->device);
    destroy_swapchain_resources(ctx, 0);
    ctx->framebuffer_resized = 0;
    return create_swapchain_resources(ctx);
}

static void destroy_offscreen_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    if (ctx->off_framebuffer != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(ctx->device, ctx->off_framebuffer, NULL);
        ctx->off_framebuffer = VK_NULL_HANDLE;
    }
    if (ctx->off_image_view != VK_NULL_HANDLE) {
        vkDestroyImageView(ctx->device, ctx->off_image_view, NULL);
        ctx->off_image_view = VK_NULL_HANDLE;
    }
    if (ctx->off_image != VK_NULL_HANDLE) {
        vkDestroyImage(ctx->device, ctx->off_image, NULL);
        ctx->off_image = VK_NULL_HANDLE;
    }
    if (ctx->off_image_mem != VK_NULL_HANDLE) {
        vkFreeMemory(ctx->device, ctx->off_image_mem, NULL);
        ctx->off_image_mem = VK_NULL_HANDLE;
    }
    if (ctx->readback_mapped != NULL && ctx->readback_mem != VK_NULL_HANDLE) {
        vkUnmapMemory(ctx->device, ctx->readback_mem);
        ctx->readback_mapped = NULL;
    }
    if (ctx->readback_buf != VK_NULL_HANDLE) {
        vkDestroyBuffer(ctx->device, ctx->readback_buf, NULL);
        ctx->readback_buf = VK_NULL_HANDLE;
    }
    if (ctx->readback_mem != VK_NULL_HANDLE) {
        vkFreeMemory(ctx->device, ctx->readback_mem, NULL);
        ctx->readback_mem = VK_NULL_HANDLE;
    }
    ctx->readback_size = 0;
}

static VkFormat choose_offscreen_format(VkPhysicalDevice phys) {
    VkFormatFeatureFlags need =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_R8G8B8A8_SRGB, &fp);
    if ((fp.optimalTilingFeatures & need) == need) {
        return VK_FORMAT_R8G8B8A8_SRGB;
    }
    return VK_FORMAT_R8G8B8A8_UNORM;
}

static int create_offscreen_resources(RomeGfxContext *ctx, uint32_t width, uint32_t height) {
    ctx->off_width = width > 0u ? width : 640u;
    ctx->off_height = height > 0u ? height : 360u;
    ctx->off_format = choose_offscreen_format(ctx->phys_device);
    ctx->readback_size = (VkDeviceSize)ctx->off_width * (VkDeviceSize)ctx->off_height * 4u;

    VkImageCreateInfo img_ci;
    memset(&img_ci, 0, sizeof(img_ci));
    img_ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    img_ci.imageType = VK_IMAGE_TYPE_2D;
    img_ci.format = ctx->off_format;
    img_ci.extent.width = ctx->off_width;
    img_ci.extent.height = ctx->off_height;
    img_ci.extent.depth = 1u;
    img_ci.mipLevels = 1u;
    img_ci.arrayLayers = 1u;
    img_ci.samples = VK_SAMPLE_COUNT_1_BIT;
    img_ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    img_ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    img_ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    img_ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(ctx->device, &img_ci, NULL, &ctx->off_image) != VK_SUCCESS) {
        return 0;
    }

    VkMemoryRequirements img_req;
    vkGetImageMemoryRequirements(ctx->device, ctx->off_image, &img_req);
    uint32_t img_mem_idx = 0;
    if (!find_memory_type(ctx->phys_device, img_req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &img_mem_idx)) {
        return 0;
    }
    VkMemoryAllocateInfo img_ai;
    memset(&img_ai, 0, sizeof(img_ai));
    img_ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    img_ai.allocationSize = img_req.size;
    img_ai.memoryTypeIndex = img_mem_idx;
    if (vkAllocateMemory(ctx->device, &img_ai, NULL, &ctx->off_image_mem) != VK_SUCCESS) {
        return 0;
    }
    if (vkBindImageMemory(ctx->device, ctx->off_image, ctx->off_image_mem, 0) != VK_SUCCESS) {
        return 0;
    }

    VkImageViewCreateInfo iv_ci;
    memset(&iv_ci, 0, sizeof(iv_ci));
    iv_ci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    iv_ci.image = ctx->off_image;
    iv_ci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    iv_ci.format = ctx->off_format;
    iv_ci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    iv_ci.subresourceRange.baseMipLevel = 0u;
    iv_ci.subresourceRange.levelCount = 1u;
    iv_ci.subresourceRange.baseArrayLayer = 0u;
    iv_ci.subresourceRange.layerCount = 1u;
    if (vkCreateImageView(ctx->device, &iv_ci, NULL, &ctx->off_image_view) != VK_SUCCESS) {
        return 0;
    }

    VkAttachmentDescription color_att;
    memset(&color_att, 0, sizeof(color_att));
    color_att.format = ctx->off_format;
    color_att.samples = VK_SAMPLE_COUNT_1_BIT;
    color_att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color_att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color_att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color_att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color_att.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

    VkAttachmentReference color_ref;
    color_ref.attachment = 0u;
    color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass;
    memset(&subpass, 0, sizeof(subpass));
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1u;
    subpass.pColorAttachments = &color_ref;

    VkSubpassDependency deps[2];
    memset(deps, 0, sizeof(deps));
    deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    deps[0].dstSubpass = 0u;
    deps[0].srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    deps[1].srcSubpass = 0u;
    deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
    deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;

    VkRenderPassCreateInfo rp_ci;
    memset(&rp_ci, 0, sizeof(rp_ci));
    rp_ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rp_ci.attachmentCount = 1u;
    rp_ci.pAttachments = &color_att;
    rp_ci.subpassCount = 1u;
    rp_ci.pSubpasses = &subpass;
    rp_ci.dependencyCount = 2u;
    rp_ci.pDependencies = deps;
    if (vkCreateRenderPass(ctx->device, &rp_ci, NULL, &ctx->render_pass) != VK_SUCCESS) {
        return 0;
    }

    if (!create_inst2d_pipeline(ctx)) {
        return 0;
    }

    VkFramebufferCreateInfo fb_ci;
    memset(&fb_ci, 0, sizeof(fb_ci));
    fb_ci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fb_ci.renderPass = ctx->render_pass;
    fb_ci.attachmentCount = 1u;
    fb_ci.pAttachments = &ctx->off_image_view;
    fb_ci.width = ctx->off_width;
    fb_ci.height = ctx->off_height;
    fb_ci.layers = 1u;
    if (vkCreateFramebuffer(ctx->device, &fb_ci, NULL, &ctx->off_framebuffer) != VK_SUCCESS) {
        return 0;
    }

    VkBufferCreateInfo rb_ci;
    memset(&rb_ci, 0, sizeof(rb_ci));
    rb_ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    rb_ci.size = ctx->readback_size;
    rb_ci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    rb_ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(ctx->device, &rb_ci, NULL, &ctx->readback_buf) != VK_SUCCESS) {
        return 0;
    }

    VkMemoryRequirements rb_req;
    vkGetBufferMemoryRequirements(ctx->device, ctx->readback_buf, &rb_req);
    uint32_t rb_mem_idx = 0;
    VkMemoryPropertyFlags cached_flags =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
        VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    VkMemoryPropertyFlags host_flags =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (!find_memory_type(ctx->phys_device, rb_req.memoryTypeBits, cached_flags, &rb_mem_idx)) {
        if (!find_memory_type(ctx->phys_device, rb_req.memoryTypeBits, host_flags, &rb_mem_idx)) {
            return 0;
        }
    }

    VkMemoryAllocateInfo rb_ai;
    memset(&rb_ai, 0, sizeof(rb_ai));
    rb_ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    rb_ai.allocationSize = rb_req.size;
    rb_ai.memoryTypeIndex = rb_mem_idx;
    if (vkAllocateMemory(ctx->device, &rb_ai, NULL, &ctx->readback_mem) != VK_SUCCESS) {
        return 0;
    }
    if (vkBindBufferMemory(ctx->device, ctx->readback_buf, ctx->readback_mem, 0) != VK_SUCCESS) {
        return 0;
    }
    if (vkMapMemory(ctx->device, ctx->readback_mem, 0, ctx->readback_size, 0, &ctx->readback_mapped) != VK_SUCCESS) {
        return 0;
    }
    return 1;
}

uint64_t rome_gfx_open_offscreen(uint32_t width, uint32_t height) {
    RomeGfxContext *ctx = (RomeGfxContext *)calloc(1, sizeof(RomeGfxContext));
    if (!ctx) return 0;
    ctx->is_offscreen = 1;
    ctx->glfw_ref_held = 0;

    VkApplicationInfo app_info;
    memset(&app_info, 0, sizeof(app_info));
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "Rome Offscreen";
    app_info.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.pEngineName = "Rome";
    app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.apiVersion = VK_API_VERSION_1_2;

    VkInstanceCreateInfo inst_ci;
    memset(&inst_ci, 0, sizeof(inst_ci));
    inst_ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    inst_ci.pApplicationInfo = &app_info;

    const char *validation_layers[1] = { "VK_LAYER_KHRONOS_validation" };
    const char *val_env = getenv("ROME_VK_VALIDATION");
    if (val_env != NULL && strcmp(val_env, "1") == 0 && has_instance_layer(validation_layers[0])) {
        inst_ci.enabledLayerCount = 1u;
        inst_ci.ppEnabledLayerNames = validation_layers;
    }

    if (vkCreateInstance(&inst_ci, NULL, &ctx->instance) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    if (!pick_physical_device(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    float priority = 1.0f;
    VkDeviceQueueCreateInfo q_ci;
    memset(&q_ci, 0, sizeof(q_ci));
    q_ci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    q_ci.queueFamilyIndex = ctx->graphics_family;
    q_ci.queueCount = 1u;
    q_ci.pQueuePriorities = &priority;

    VkDeviceCreateInfo dev_ci;
    memset(&dev_ci, 0, sizeof(dev_ci));
    dev_ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dev_ci.queueCreateInfoCount = 1u;
    dev_ci.pQueueCreateInfos = &q_ci;

    if (vkCreateDevice(ctx->phys_device, &dev_ci, NULL, &ctx->device) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }
    vkGetDeviceQueue(ctx->device, ctx->graphics_family, 0, &ctx->graphics_queue);
    ctx->present_queue = ctx->graphics_queue;

    if (!create_offscreen_resources(ctx, width, height)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    if (!create_instance_buffers(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkCommandPoolCreateInfo pool_ci;
    memset(&pool_ci, 0, sizeof(pool_ci));
    pool_ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_ci.queueFamilyIndex = ctx->graphics_family;
    if (vkCreateCommandPool(ctx->device, &pool_ci, NULL, &ctx->command_pool) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkCommandBufferAllocateInfo cb_ai;
    memset(&cb_ai, 0, sizeof(cb_ai));
    cb_ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cb_ai.commandPool = ctx->command_pool;
    cb_ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cb_ai.commandBufferCount = ROME_MAX_FRAMES_IN_FLIGHT;
    if (vkAllocateCommandBuffers(ctx->device, &cb_ai, ctx->command_buffers) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkFenceCreateInfo fence_ci;
    memset(&fence_ci, 0, sizeof(fence_ci));
    fence_ci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_ci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (vkCreateFence(ctx->device, &fence_ci, NULL, &ctx->in_flight[i]) != VK_SUCCESS) {
            rome_gfx_close((uint64_t)(uintptr_t)ctx);
            return 0;
        }
    }
    return (uint64_t)(uintptr_t)ctx;
}

uint64_t rome_gfx_open(
    uint32_t width,
    uint32_t height,
    const uint8_t *title,
    size_t title_len,
    uint32_t present_mode
) {
    char title_buf[128];
    if (title != NULL && title_len > 0) {
        size_t n = title_len < 127 ? title_len : 127;
        memcpy(title_buf, title, n);
        title_buf[n] = '\0';
    } else {
        strcpy(title_buf, "Rome");
    }
    if (g_glfw_refcount == 0) {
        if (!glfwInit()) {
            return 0;
        }
    }
    g_glfw_refcount += 1;
    if (!glfwVulkanSupported()) {
        g_glfw_refcount -= 1;
        if (g_glfw_refcount == 0) {
            glfwTerminate();
        }
        return 0;
    }

    RomeGfxContext *ctx = (RomeGfxContext *)calloc(1, sizeof(RomeGfxContext));
    if (!ctx) {
        g_glfw_refcount -= 1;
        if (g_glfw_refcount == 0) {
            glfwTerminate();
        }
        return 0;
    }
    ctx->glfw_ref_held = 1;
    ctx->preferred_present_mode = present_mode;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    ctx->window = glfwCreateWindow(
        (int)(width > 0 ? width : 1280u),
        (int)(height > 0 ? height : 720u),
        title_buf,
        NULL,
        NULL
    );
    if (!ctx->window) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }
    glfwSetWindowUserPointer(ctx->window, ctx);
    glfwSetFramebufferSizeCallback(ctx->window, rome_fb_resize_cb);
    glfwSetScrollCallback(ctx->window, rome_scroll_cb);

    uint32_t ext_count = 0;
    const char **exts = glfwGetRequiredInstanceExtensions(&ext_count);
    if (!exts || ext_count == 0) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkApplicationInfo app_info;
    memset(&app_info, 0, sizeof(app_info));
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = title_buf;
    app_info.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.pEngineName = "Rome";
    app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.apiVersion = VK_API_VERSION_1_2;

    VkInstanceCreateInfo inst_ci;
    memset(&inst_ci, 0, sizeof(inst_ci));
    inst_ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    inst_ci.pApplicationInfo = &app_info;
    inst_ci.enabledExtensionCount = ext_count;
    inst_ci.ppEnabledExtensionNames = exts;

    const char *validation_layers[1] = { "VK_LAYER_KHRONOS_validation" };
    const char *val_env = getenv("ROME_VK_VALIDATION");
    if (val_env != NULL && strcmp(val_env, "1") == 0) {
        if (has_instance_layer(validation_layers[0])) {
            inst_ci.enabledLayerCount = 1;
            inst_ci.ppEnabledLayerNames = validation_layers;
            fprintf(stderr, "[rome_gfx] Vulkan validation layer enabled: %s\n", validation_layers[0]);
        } else {
            fprintf(
                stderr,
                "[rome_gfx] ROME_VK_VALIDATION=1 requested, but %s is not installed; continuing without validation.\n",
                validation_layers[0]
            );
        }
    }

    if (vkCreateInstance(&inst_ci, NULL, &ctx->instance) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    if (glfwCreateWindowSurface(ctx->instance, ctx->window, NULL, &ctx->surface) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    if (!pick_physical_device(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    float priority = 1.0f;
    VkDeviceQueueCreateInfo q_cis[2];
    uint32_t q_count = 1;
    memset(q_cis, 0, sizeof(q_cis));
    q_cis[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    q_cis[0].queueFamilyIndex = ctx->graphics_family;
    q_cis[0].queueCount = 1;
    q_cis[0].pQueuePriorities = &priority;
    if (ctx->present_family != ctx->graphics_family) {
        q_cis[1].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        q_cis[1].queueFamilyIndex = ctx->present_family;
        q_cis[1].queueCount = 1;
        q_cis[1].pQueuePriorities = &priority;
        q_count = 2;
    }

    const char *dev_exts[1] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dev_ci;
    memset(&dev_ci, 0, sizeof(dev_ci));
    dev_ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dev_ci.queueCreateInfoCount = q_count;
    dev_ci.pQueueCreateInfos = q_cis;
    dev_ci.enabledExtensionCount = 1;
    dev_ci.ppEnabledExtensionNames = dev_exts;

    if (vkCreateDevice(ctx->phys_device, &dev_ci, NULL, &ctx->device) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }
    vkGetDeviceQueue(ctx->device, ctx->graphics_family, 0, &ctx->graphics_queue);
    vkGetDeviceQueue(ctx->device, ctx->present_family, 0, &ctx->present_queue);

    if (!create_swapchain_resources(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    if (!create_instance_buffers(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkCommandPoolCreateInfo pool_ci;
    memset(&pool_ci, 0, sizeof(pool_ci));
    pool_ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_ci.queueFamilyIndex = ctx->graphics_family;
    if (vkCreateCommandPool(ctx->device, &pool_ci, NULL, &ctx->command_pool) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkCommandBufferAllocateInfo cb_ai;
    memset(&cb_ai, 0, sizeof(cb_ai));
    cb_ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cb_ai.commandPool = ctx->command_pool;
    cb_ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cb_ai.commandBufferCount = ROME_MAX_FRAMES_IN_FLIGHT;
    if (vkAllocateCommandBuffers(ctx->device, &cb_ai, ctx->command_buffers) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0;
    }

    VkSemaphoreCreateInfo sem_ci;
    memset(&sem_ci, 0, sizeof(sem_ci));
    sem_ci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fence_ci;
    memset(&fence_ci, 0, sizeof(fence_ci));
    fence_ci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_ci.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (vkCreateSemaphore(ctx->device, &sem_ci, NULL, &ctx->image_available[i]) != VK_SUCCESS ||
            vkCreateFence(ctx->device, &fence_ci, NULL, &ctx->in_flight[i]) != VK_SUCCESS) {
            rome_gfx_close((uint64_t)(uintptr_t)ctx);
            return 0;
        }
    }

    return (uint64_t)(uintptr_t)ctx;
}

void rome_gfx_close(uint64_t handle) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;

    if (ctx->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(ctx->device);
        for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
            if (ctx->inst_mapped[i] != NULL) {
                vkUnmapMemory(ctx->device, ctx->inst_mem[i]);
                ctx->inst_mapped[i] = NULL;
            }
            if (ctx->inst_buf[i] != VK_NULL_HANDLE) {
                vkDestroyBuffer(ctx->device, ctx->inst_buf[i], NULL);
            }
            if (ctx->inst_mem[i] != VK_NULL_HANDLE) {
                vkFreeMemory(ctx->device, ctx->inst_mem[i], NULL);
            }
            if (ctx->image_available[i] != VK_NULL_HANDLE) {
                vkDestroySemaphore(ctx->device, ctx->image_available[i], NULL);
            }
            if (ctx->in_flight[i] != VK_NULL_HANDLE) {
                vkDestroyFence(ctx->device, ctx->in_flight[i], NULL);
            }
        }
        if (ctx->command_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(ctx->device, ctx->command_pool, NULL);
        }
        destroy_offscreen_resources(ctx);
        destroy_swapchain_resources(ctx, 1);
        vkDestroyDevice(ctx->device, NULL);
    }
    if (ctx->surface != VK_NULL_HANDLE && ctx->instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(ctx->instance, ctx->surface, NULL);
    }
    if (ctx->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(ctx->instance, NULL);
    }
    if (ctx->window) {
        glfwDestroyWindow(ctx->window);
    }
    int held_glfw = ctx->glfw_ref_held;
    free(ctx);
    if (held_glfw && g_glfw_refcount > 0) {
        g_glfw_refcount -= 1;
        if (g_glfw_refcount == 0) {
            glfwTerminate();
        }
    }
}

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
) {
    if (handle == 0) return 0;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->is_offscreen || ctx->window == NULL) {
        *out_fb_w = ctx->off_width;
        *out_fb_h = ctx->off_height;
        *out_mouse_x = 0.0;
        *out_mouse_y = 0.0;
        *out_mouse_ndc_x = 0.0f;
        *out_mouse_ndc_y = 0.0f;
        *out_scroll_y = 0.0;
        *out_mouse_buttons = 0u;
        *out_key_bits = 0u;
        return 1;
    }
    glfwPollEvents();

    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
    *out_fb_w = fbw > 0 ? (uint32_t)fbw : 0u;
    *out_fb_h = fbh > 0 ? (uint32_t)fbh : 0u;

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(ctx->window, &win_w, &win_h);

    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(ctx->window, &mx, &my);
    *out_mouse_x = mx;
    *out_mouse_y = my;
    if (win_w > 0 && win_h > 0) {
        *out_mouse_ndc_x = (float)((mx / (double)win_w) * 2.0 - 1.0);
        *out_mouse_ndc_y = (float)(1.0 - (my / (double)win_h) * 2.0);
    } else {
        *out_mouse_ndc_x = 0.0f;
        *out_mouse_ndc_y = 0.0f;
    }
    *out_scroll_y = ctx->scroll_y_accum;
    ctx->scroll_y_accum = 0.0;

    uint32_t mb = 0u;
    if (glfwGetMouseButton(ctx->window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) mb |= ROME_MOUSE_LEFT;
    if (glfwGetMouseButton(ctx->window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) mb |= ROME_MOUSE_RIGHT;
    if (glfwGetMouseButton(ctx->window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) mb |= ROME_MOUSE_MIDDLE;
    *out_mouse_buttons = mb;

    uint32_t kb = 0u;
    if (glfwGetKey(ctx->window, GLFW_KEY_W) == GLFW_PRESS) kb |= ROME_KEY_W;
    if (glfwGetKey(ctx->window, GLFW_KEY_A) == GLFW_PRESS) kb |= ROME_KEY_A;
    if (glfwGetKey(ctx->window, GLFW_KEY_S) == GLFW_PRESS) kb |= ROME_KEY_S;
    if (glfwGetKey(ctx->window, GLFW_KEY_D) == GLFW_PRESS) kb |= ROME_KEY_D;
    if (glfwGetKey(ctx->window, GLFW_KEY_SPACE) == GLFW_PRESS) kb |= ROME_KEY_SPACE;
    if (glfwGetKey(ctx->window, GLFW_KEY_ESCAPE) == GLFW_PRESS) kb |= ROME_KEY_ESC;
    if (glfwGetKey(ctx->window, GLFW_KEY_Q) == GLFW_PRESS) kb |= ROME_KEY_Q;
    if (glfwGetKey(ctx->window, GLFW_KEY_E) == GLFW_PRESS) kb |= ROME_KEY_E;
    if (glfwGetKey(ctx->window, GLFW_KEY_EQUAL) == GLFW_PRESS ||
        glfwGetKey(ctx->window, GLFW_KEY_KP_ADD) == GLFW_PRESS) {
        kb |= ROME_KEY_PLUS;
    }
    if (glfwGetKey(ctx->window, GLFW_KEY_MINUS) == GLFW_PRESS ||
        glfwGetKey(ctx->window, GLFW_KEY_KP_SUBTRACT) == GLFW_PRESS) {
        kb |= ROME_KEY_MINUS;
    }
    *out_key_bits = kb;

    if (glfwWindowShouldClose(ctx->window)) {
        return 0;
    }
    return 1;
}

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
) {
    if (handle == 0) return -1;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;

    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
    if (fbw <= 0 || fbh <= 0) {
        return 1;
    }
    if (ctx->framebuffer_resized || ctx->swapchain == VK_NULL_HANDLE) {
        if (!recreate_swapchain(ctx)) return 1;
    }

    uint32_t fi = ctx->current_frame;
    if (vkWaitForFences(ctx->device, 1, &ctx->in_flight[fi], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        return -2;
    }

    uint32_t image_index = 0;
    VkResult acq = vkAcquireNextImageKHR(
        ctx->device,
        ctx->swapchain,
        UINT64_MAX,
        ctx->image_available[fi],
        VK_NULL_HANDLE,
        &image_index
    );
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        recreate_swapchain(ctx);
        return 1;
    }
    if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) {
        return -3;
    }
    if (image_index >= ctx->image_count) {
        return -3;
    }

    uint32_t draw_count = 0u;
    if (instances != NULL && instance_count > 0u && ctx->inst_mapped[fi] != NULL) {
        draw_count = instance_count > (uint64_t)ROME_MAX_INSTANCES
            ? ROME_MAX_INSTANCES
            : (uint32_t)instance_count;
        memcpy(ctx->inst_mapped[fi], instances, (size_t)draw_count * sizeof(RomeInstance2D));
    }

    VkCommandBuffer cb = ctx->command_buffers[fi];
    if (vkResetCommandBuffer(cb, 0) != VK_SUCCESS) {
        return -4;
    }

    VkCommandBufferBeginInfo begin_info;
    memset(&begin_info, 0, sizeof(begin_info));
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cb, &begin_info) != VK_SUCCESS) {
        return -4;
    }

    VkClearValue clear_val;
    clear_val.color.float32[0] = clear_r;
    clear_val.color.float32[1] = clear_g;
    clear_val.color.float32[2] = clear_b;
    clear_val.color.float32[3] = clear_a;

    VkRenderPassBeginInfo rp_bi;
    memset(&rp_bi, 0, sizeof(rp_bi));
    rp_bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp_bi.renderPass = ctx->render_pass;
    rp_bi.framebuffer = ctx->framebuffers[image_index];
    rp_bi.renderArea.offset.x = 0;
    rp_bi.renderArea.offset.y = 0;
    rp_bi.renderArea.extent = ctx->swapchain_extent;
    rp_bi.clearValueCount = 1;
    rp_bi.pClearValues = &clear_val;

    vkCmdBeginRenderPass(cb, &rp_bi, VK_SUBPASS_CONTENTS_INLINE);
    if (draw_count > 0u && ctx->pipeline != VK_NULL_HANDLE) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, ctx->pipeline);

        VkViewport vp;
        vp.x = 0.0f;
        vp.y = 0.0f;
        vp.width = (float)ctx->swapchain_extent.width;
        vp.height = (float)ctx->swapchain_extent.height;
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        vkCmdSetViewport(cb, 0u, 1u, &vp);

        VkRect2D sc;
        sc.offset.x = 0;
        sc.offset.y = 0;
        sc.extent = ctx->swapchain_extent;
        vkCmdSetScissor(cb, 0u, 1u, &sc);

        float pc[4] = { inv_half_w, inv_half_h, min_world_r, 0.0f };
        vkCmdPushConstants(cb, ctx->pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0u, sizeof(pc), pc);

        VkDeviceSize vb_offset = 0;
        vkCmdBindVertexBuffers(cb, 0u, 1u, &ctx->inst_buf[fi], &vb_offset);
        vkCmdDraw(cb, 6u, draw_count, 0u, 0u);
    }
    vkCmdEndRenderPass(cb);

    if (vkEndCommandBuffer(cb) != VK_SUCCESS) {
        return -5;
    }

    VkPipelineStageFlags wait_stages[1] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
    VkSubmitInfo sub;
    memset(&sub, 0, sizeof(sub));
    sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    sub.waitSemaphoreCount = 1;
    sub.pWaitSemaphores = &ctx->image_available[fi];
    sub.pWaitDstStageMask = wait_stages;
    sub.commandBufferCount = 1;
    sub.pCommandBuffers = &cb;
    sub.signalSemaphoreCount = 1;
    sub.pSignalSemaphores = &ctx->render_finished[image_index];

    if (vkResetFences(ctx->device, 1, &ctx->in_flight[fi]) != VK_SUCCESS) {
        return -6;
    }
    if (vkQueueSubmit(ctx->graphics_queue, 1, &sub, ctx->in_flight[fi]) != VK_SUCCESS) {
        return -6;
    }

    VkPresentInfoKHR pres;
    memset(&pres, 0, sizeof(pres));
    pres.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pres.waitSemaphoreCount = 1;
    pres.pWaitSemaphores = &ctx->render_finished[image_index];
    pres.swapchainCount = 1;
    pres.pSwapchains = &ctx->swapchain;
    pres.pImageIndices = &image_index;

    VkResult pr = vkQueuePresentKHR(ctx->present_queue, &pres);
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR || ctx->framebuffer_resized) {
        recreate_swapchain(ctx);
    } else if (pr != VK_SUCCESS) {
        return -7;
    }

    ctx->current_frame = (ctx->current_frame + 1u) % ROME_MAX_FRAMES_IN_FLIGHT;
    return 0;
}

int32_t rome_gfx_clear_present(uint64_t handle, float r, float g, float b, float a) {
    return rome_gfx_render_instances(handle, r, g, b, a, 1.0f, 1.0f, 0.0f, NULL, 0u);
}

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
) {
    if (handle == 0) return -1;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->is_offscreen || ctx->off_framebuffer == VK_NULL_HANDLE) return -1;

    uint32_t fi = ctx->current_frame;
    if (vkWaitForFences(ctx->device, 1, &ctx->in_flight[fi], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        return -2;
    }

    uint32_t draw_count = 0u;
    if (instances != NULL && instance_count > 0u && ctx->inst_mapped[fi] != NULL) {
        draw_count = instance_count > (uint64_t)ROME_MAX_INSTANCES
            ? ROME_MAX_INSTANCES
            : (uint32_t)instance_count;
        memcpy(ctx->inst_mapped[fi], instances, (size_t)draw_count * sizeof(RomeInstance2D));
    }

    VkCommandBuffer cb = ctx->command_buffers[fi];
    if (vkResetCommandBuffer(cb, 0) != VK_SUCCESS) {
        return -4;
    }

    VkCommandBufferBeginInfo begin_info;
    memset(&begin_info, 0, sizeof(begin_info));
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cb, &begin_info) != VK_SUCCESS) {
        return -4;
    }

    VkClearValue clear_val;
    clear_val.color.float32[0] = clear_r;
    clear_val.color.float32[1] = clear_g;
    clear_val.color.float32[2] = clear_b;
    clear_val.color.float32[3] = clear_a;

    VkRenderPassBeginInfo rp_bi;
    memset(&rp_bi, 0, sizeof(rp_bi));
    rp_bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp_bi.renderPass = ctx->render_pass;
    rp_bi.framebuffer = ctx->off_framebuffer;
    rp_bi.renderArea.offset.x = 0;
    rp_bi.renderArea.offset.y = 0;
    rp_bi.renderArea.extent.width = ctx->off_width;
    rp_bi.renderArea.extent.height = ctx->off_height;
    rp_bi.clearValueCount = 1u;
    rp_bi.pClearValues = &clear_val;

    vkCmdBeginRenderPass(cb, &rp_bi, VK_SUBPASS_CONTENTS_INLINE);
    if (draw_count > 0u && ctx->pipeline != VK_NULL_HANDLE) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, ctx->pipeline);

        VkViewport vp;
        vp.x = 0.0f;
        vp.y = 0.0f;
        vp.width = (float)ctx->off_width;
        vp.height = (float)ctx->off_height;
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        vkCmdSetViewport(cb, 0u, 1u, &vp);

        VkRect2D sc;
        sc.offset.x = 0;
        sc.offset.y = 0;
        sc.extent.width = ctx->off_width;
        sc.extent.height = ctx->off_height;
        vkCmdSetScissor(cb, 0u, 1u, &sc);

        float pc[4] = { inv_half_w, inv_half_h, min_world_r, 0.0f };
        vkCmdPushConstants(cb, ctx->pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0u, sizeof(pc), pc);

        VkDeviceSize vb_offset = 0;
        vkCmdBindVertexBuffers(cb, 0u, 1u, &ctx->inst_buf[fi], &vb_offset);
        vkCmdDraw(cb, 6u, draw_count, 0u, 0u);
    }
    vkCmdEndRenderPass(cb);

    int want_readback = (out_rgba != NULL && (VkDeviceSize)out_rgba_len >= ctx->readback_size);
    if (want_readback) {
        VkBufferImageCopy region;
        memset(&region, 0, sizeof(region));
        region.bufferOffset = 0;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel = 0u;
        region.imageSubresource.baseArrayLayer = 0u;
        region.imageSubresource.layerCount = 1u;
        region.imageExtent.width = ctx->off_width;
        region.imageExtent.height = ctx->off_height;
        region.imageExtent.depth = 1u;
        vkCmdCopyImageToBuffer(
            cb,
            ctx->off_image,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            ctx->readback_buf,
            1u,
            &region
        );

        VkBufferMemoryBarrier bmb;
        memset(&bmb, 0, sizeof(bmb));
        bmb.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        bmb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        bmb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        bmb.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bmb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bmb.buffer = ctx->readback_buf;
        bmb.offset = 0;
        bmb.size = ctx->readback_size;
        vkCmdPipelineBarrier(
            cb,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,
            0u,
            0u, NULL,
            1u, &bmb,
            0u, NULL
        );
    }

    if (vkEndCommandBuffer(cb) != VK_SUCCESS) {
        return -5;
    }

    VkSubmitInfo sub;
    memset(&sub, 0, sizeof(sub));
    sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    sub.commandBufferCount = 1u;
    sub.pCommandBuffers = &cb;

    if (vkResetFences(ctx->device, 1, &ctx->in_flight[fi]) != VK_SUCCESS) {
        return -6;
    }
    if (vkQueueSubmit(ctx->graphics_queue, 1, &sub, ctx->in_flight[fi]) != VK_SUCCESS) {
        return -6;
    }

    if (want_readback) {
        if (vkWaitForFences(ctx->device, 1, &ctx->in_flight[fi], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
            return -7;
        }
        memcpy(out_rgba, ctx->readback_mapped, (size_t)ctx->readback_size);
    }

    ctx->current_frame = (fi + 1u) % ROME_MAX_FRAMES_IN_FLIGHT;
    return 0;
}

uint64_t rome_gfx_device_info(
    uint64_t handle,
    uint32_t *out_vendor_id,
    uint32_t *out_device_id,
    uint32_t *out_api_version,
    uint32_t *out_is_discrete,
    uint8_t *out_name,
    size_t out_name_cap
) {
    if (handle == 0) {
        *out_vendor_id = 0u;
        *out_device_id = 0u;
        *out_api_version = 0u;
        *out_is_discrete = 0u;
        return 0u;
    }
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    *out_vendor_id = ctx->phys_props.vendorID;
    *out_device_id = ctx->phys_props.deviceID;
    *out_api_version = ctx->phys_props.apiVersion;
    *out_is_discrete = (ctx->phys_props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 1u : 0u;

    size_t n = strlen(ctx->phys_props.deviceName);
    if (n > out_name_cap) n = out_name_cap;
    if (n > 0 && out_name != NULL) {
        memcpy(out_name, ctx->phys_props.deviceName, n);
    }
    return (uint64_t)n;
}

uint64_t rome_gfx_probe_soa_ptr(const float *xs, const float *ys, uint64_t count) {
    if (count == 0u || xs == NULL || ys == NULL) return 0u;
    uint64_t acc = 0x9E3779B97F4A7C15ULL;
    for (uint64_t i = 0; i < count; ++i) {
        uint32_t bx = 0, by = 0;
        memcpy(&bx, &xs[i], sizeof(uint32_t));
        memcpy(&by, &ys[i], sizeof(uint32_t));
        uint64_t pair = ((uint64_t)by << 32) | (uint64_t)bx;
        acc ^= pair + 0x9E3779B97F4A7C15ULL + (acc << 6) + (acc >> 2);
    }
    return acc;
}

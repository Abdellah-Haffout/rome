#include "rome_gfx_internal.h"

#include <stdlib.h>
#include <string.h>

static int g_glfw_refcount = 0;

void rome_glfw_release_ref(void) {
    if (g_glfw_refcount > 0) {
        g_glfw_refcount -= 1;
        if (g_glfw_refcount == 0) {
            glfwTerminate();
        }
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

static void rome_scroll_cb(GLFWwindow *win, double xoffset, double yoffset) {
    (void)xoffset;
    RomeGfxContext *ctx = (RomeGfxContext *)glfwGetWindowUserPointer(win);
    if (ctx) {
        ctx->scroll_y_accum += yoffset;
    }
}

static void rome_fb_resize_cb(GLFWwindow *win, int w, int h) {
    (void)w;
    (void)h;
    RomeGfxContext *ctx = (RomeGfxContext *)glfwGetWindowUserPointer(win);
    if (ctx) {
        ctx->framebuffer_resized = 1;
    }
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

    int has_mailbox = 0, has_immediate = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) has_mailbox = 1;
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has_immediate = 1;
    }
    free(modes);

    if (preferred == ROME_PRESENT_MAILBOX && has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
    if (preferred == ROME_PRESENT_IMMEDIATE) {
        if (has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
        if (has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

void rome_vk_destroy_swapchain_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;

    rome_vk_destroy_depth_resources(ctx);

    if (ctx->render_finished) {
        for (uint32_t i = 0; i < ctx->image_count; ++i) {
            if (ctx->render_finished[i] != VK_NULL_HANDLE) {
                vkDestroySemaphore(ctx->device, ctx->render_finished[i], NULL);
            }
        }
        free(ctx->render_finished);
        ctx->render_finished = NULL;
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
    free(ctx->images);
    ctx->images = NULL;
    ctx->image_count = 0u;

    if (ctx->swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(ctx->device, ctx->swapchain, NULL);
        ctx->swapchain = VK_NULL_HANDLE;
    }
}

int rome_vk_create_swapchain_resources(RomeGfxContext *ctx) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx->phys_device, ctx->surface, &caps) != VK_SUCCESS) {
        return 0;
    }

    uint32_t fmt_cnt = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->phys_device, ctx->surface, &fmt_cnt, NULL);
    if (fmt_cnt == 0) return 0;
    VkSurfaceFormatKHR *fmts = (VkSurfaceFormatKHR *)calloc(fmt_cnt, sizeof(*fmts));
    if (!fmts) return 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->phys_device, ctx->surface, &fmt_cnt, fmts);

    VkSurfaceFormatKHR chosen = fmts[0];
    for (uint32_t i = 0; i < fmt_cnt; ++i) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_SRGB &&
            fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = fmts[i];
            break;
        }
    }
    free(fmts);

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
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

    uint32_t img_count = caps.minImageCount + 1u;
    if (caps.maxImageCount > 0u && img_count > caps.maxImageCount) {
        img_count = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sci.surface = ctx->surface;
    sci.minImageCount = img_count;
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent = extent;
    sci.imageArrayLayers = 1u;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    uint32_t q_indices[2] = { ctx->graphics_family, ctx->present_family };
    if (ctx->graphics_family != ctx->present_family) {
        sci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        sci.queueFamilyIndexCount = 2u;
        sci.pQueueFamilyIndices = q_indices;
    } else {
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    VkPresentModeKHR chosen_mode =
        choose_present_mode(ctx->phys_device, ctx->surface, ctx->preferred_present_mode);
    sci.presentMode = chosen_mode;
    sci.clipped = VK_TRUE;

    if (vkCreateSwapchainKHR(ctx->device, &sci, NULL, &ctx->swapchain) != VK_SUCCESS) {
        return 0;
    }

    ctx->active_present_mode = chosen_mode;
    ctx->swapchain_format = chosen.format;
    ctx->active_color_format = chosen.format;
    ctx->swapchain_extent = extent;

    vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &ctx->image_count, NULL);
    if (ctx->image_count == 0u) return 0;

    ctx->images = (VkImage *)calloc(ctx->image_count, sizeof(VkImage));
    ctx->image_views = (VkImageView *)calloc(ctx->image_count, sizeof(VkImageView));
    ctx->render_finished = (VkSemaphore *)calloc(ctx->image_count, sizeof(VkSemaphore));
    if (!ctx->images || !ctx->image_views || !ctx->render_finished) {
        rome_vk_destroy_swapchain_resources(ctx);
        return 0;
    }

    vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &ctx->image_count, ctx->images);

    VkSemaphoreCreateInfo sem_ci;
    memset(&sem_ci, 0, sizeof(sem_ci));
    sem_ci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    for (uint32_t i = 0; i < ctx->image_count; ++i) {
        VkImageViewCreateInfo ivci;
        memset(&ivci, 0, sizeof(ivci));
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = ctx->images[i];
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = ctx->swapchain_format;
        ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.levelCount = 1u;
        ivci.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(ctx->device, &ivci, NULL, &ctx->image_views[i]) != VK_SUCCESS) {
            rome_vk_destroy_swapchain_resources(ctx);
            return 0;
        }
        if (vkCreateSemaphore(ctx->device, &sem_ci, NULL, &ctx->render_finished[i]) != VK_SUCCESS) {
            rome_vk_destroy_swapchain_resources(ctx);
            return 0;
        }
    }

    if (!rome_vk_create_depth_resources(ctx, extent.width, extent.height)) {
        rome_vk_destroy_swapchain_resources(ctx);
        return 0;
    }

    return 1;
}

int rome_vk_recreate_swapchain(RomeGfxContext *ctx) {
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
    if (fbw <= 0 || fbh <= 0) return 0;

    vkDeviceWaitIdle(ctx->device);
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        ctx->slot_busy[i] = 0;
    }
    rome_rhi_flush_deferred(ctx, 1);
    rome_vk_destroy_swapchain_resources(ctx);
    ctx->framebuffer_resized = 0;
    return rome_vk_create_swapchain_resources(ctx);
}

uint64_t rome_gfx_open(
    uint32_t width,
    uint32_t height,
    const uint8_t *title,
    size_t title_len,
    uint32_t present_mode,
    uint32_t enable_depth
) {
    if (width == 0u || height == 0u) return 0u;
    if (!rome_gfx_has_display()) return 0u;

    if (g_glfw_refcount == 0) {
        if (!glfwInit()) return 0u;
    }
    g_glfw_refcount += 1;

    if (!glfwVulkanSupported()) {
        rome_glfw_release_ref();
        return 0u;
    }

    char title_buf[256];
    size_t copy_n = (title != NULL && title_len > 0) ? (title_len < 255 ? title_len : 255) : 0;
    if (copy_n > 0) {
        memcpy(title_buf, title, copy_n);
        title_buf[copy_n] = '\0';
    } else {
        strcpy(title_buf, "Rome");
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    GLFWwindow *win = glfwCreateWindow((int)width, (int)height, title_buf, NULL, NULL);
    if (!win) {
        rome_glfw_release_ref();
        return 0u;
    }

    RomeGfxContext *ctx = (RomeGfxContext *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        glfwDestroyWindow(win);
        rome_glfw_release_ref();
        return 0u;
    }
    ctx->is_offscreen = 0;
    ctx->glfw_ref_held = 1;
    ctx->enable_depth = enable_depth != 0u ? 1 : 0;
    ctx->window = win;
    ctx->preferred_present_mode = present_mode;
    // Zero mouse delta on the very first poll frame (prevents initial jump).
    ctx->mouse_delta_reset = 1;

    glfwSetWindowUserPointer(win, ctx);
    glfwSetFramebufferSizeCallback(win, rome_fb_resize_cb);
    glfwSetScrollCallback(win, rome_scroll_cb);

    uint32_t ext_count = 0;
    const char **exts = glfwGetRequiredInstanceExtensions(&ext_count);
    if (!exts || ext_count == 0) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0u;
    }

    if (!rome_vk_create_instance(ctx, exts, ext_count)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0u;
    }

    if (glfwCreateWindowSurface(ctx->instance, ctx->window, NULL, &ctx->surface) != VK_SUCCESS) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0u;
    }

    if (!rome_vk_pick_physical_device(ctx) ||
        !rome_vk_create_logical_device_and_sync(ctx) ||
        !rome_vk_create_swapchain_resources(ctx)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0u;
    }

    return (uint64_t)(uintptr_t)ctx;
}

void rome_gfx_set_cursor_locked(uint64_t handle, uint32_t locked) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->is_offscreen || ctx->window == NULL) return;
    int want = locked != 0u ? 1 : 0;
    if (want == ctx->cursor_locked) return;

    glfwSetInputMode(ctx->window, GLFW_CURSOR, want ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(ctx->window, GLFW_RAW_MOUSE_MOTION, want ? GLFW_TRUE : GLFW_FALSE);
    }
    ctx->cursor_locked = want;
    // Reset delta on lock/unlock transition so camera never snaps.
    ctx->mouse_delta_reset = 1;
}

// All standard GLFW keyboard codes scanned into the raw 512-key bitset (zero game hardcoding!).
static const int ROME_SCAN_KEYS[] = {
    GLFW_KEY_SPACE, GLFW_KEY_APOSTROPHE, GLFW_KEY_COMMA, GLFW_KEY_MINUS, GLFW_KEY_PERIOD, GLFW_KEY_SLASH,
    GLFW_KEY_0, GLFW_KEY_1, GLFW_KEY_2, GLFW_KEY_3, GLFW_KEY_4, GLFW_KEY_5, GLFW_KEY_6, GLFW_KEY_7, GLFW_KEY_8, GLFW_KEY_9,
    GLFW_KEY_SEMICOLON, GLFW_KEY_EQUAL,
    GLFW_KEY_A, GLFW_KEY_B, GLFW_KEY_C, GLFW_KEY_D, GLFW_KEY_E, GLFW_KEY_F, GLFW_KEY_G, GLFW_KEY_H, GLFW_KEY_I, GLFW_KEY_J,
    GLFW_KEY_K, GLFW_KEY_L, GLFW_KEY_M, GLFW_KEY_N, GLFW_KEY_O, GLFW_KEY_P, GLFW_KEY_Q, GLFW_KEY_R, GLFW_KEY_S, GLFW_KEY_T,
    GLFW_KEY_U, GLFW_KEY_V, GLFW_KEY_W, GLFW_KEY_X, GLFW_KEY_Y, GLFW_KEY_Z,
    GLFW_KEY_LEFT_BRACKET, GLFW_KEY_BACKSLASH, GLFW_KEY_RIGHT_BRACKET, GLFW_KEY_GRAVE_ACCENT,
    GLFW_KEY_ESCAPE, GLFW_KEY_ENTER, GLFW_KEY_TAB, GLFW_KEY_BACKSPACE, GLFW_KEY_INSERT, GLFW_KEY_DELETE,
    GLFW_KEY_RIGHT, GLFW_KEY_LEFT, GLFW_KEY_DOWN, GLFW_KEY_UP,
    GLFW_KEY_PAGE_UP, GLFW_KEY_PAGE_DOWN, GLFW_KEY_HOME, GLFW_KEY_END,
    GLFW_KEY_CAPS_LOCK, GLFW_KEY_SCROLL_LOCK, GLFW_KEY_NUM_LOCK, GLFW_KEY_PRINT_SCREEN, GLFW_KEY_PAUSE,
    GLFW_KEY_F1, GLFW_KEY_F2, GLFW_KEY_F3, GLFW_KEY_F4, GLFW_KEY_F5, GLFW_KEY_F6,
    GLFW_KEY_F7, GLFW_KEY_F8, GLFW_KEY_F9, GLFW_KEY_F10, GLFW_KEY_F11, GLFW_KEY_F12,
    GLFW_KEY_KP_0, GLFW_KEY_KP_1, GLFW_KEY_KP_2, GLFW_KEY_KP_3, GLFW_KEY_KP_4,
    GLFW_KEY_KP_5, GLFW_KEY_KP_6, GLFW_KEY_KP_7, GLFW_KEY_KP_8, GLFW_KEY_KP_9,
    GLFW_KEY_KP_DECIMAL, GLFW_KEY_KP_DIVIDE, GLFW_KEY_KP_MULTIPLY, GLFW_KEY_KP_SUBTRACT, GLFW_KEY_KP_ADD, GLFW_KEY_KP_ENTER, GLFW_KEY_KP_EQUAL,
    GLFW_KEY_LEFT_SHIFT, GLFW_KEY_LEFT_CONTROL, GLFW_KEY_LEFT_ALT, GLFW_KEY_LEFT_SUPER,
    GLFW_KEY_RIGHT_SHIFT, GLFW_KEY_RIGHT_CONTROL, GLFW_KEY_RIGHT_ALT, GLFW_KEY_RIGHT_SUPER,
};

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
) {
    if (out_key_words != NULL && out_key_words_len > 0) {
        memset(out_key_words, 0, out_key_words_len * sizeof(uint64_t));
    }
    if (handle == 0) return 0;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->is_offscreen || ctx->window == NULL) {
        *out_fb_w = ctx->off_width;
        *out_fb_h = ctx->off_height;
        *out_mouse_x = 0.0;
        *out_mouse_y = 0.0;
        *out_mouse_dx = 0.0;
        *out_mouse_dy = 0.0;
        *out_mouse_ndc_x = 0.0f;
        *out_mouse_ndc_y = 0.0f;
        *out_scroll_y = 0.0;
        *out_mouse_buttons = 0u;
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
    if (ctx->mouse_delta_reset) {
        *out_mouse_dx = 0.0;
        *out_mouse_dy = 0.0;
        ctx->mouse_delta_reset = 0;
    } else {
        *out_mouse_dx = mx - ctx->last_mouse_x;
        *out_mouse_dy = my - ctx->last_mouse_y;
    }
    ctx->last_mouse_x = mx;
    ctx->last_mouse_y = my;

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

    // Pure raw 512-key bitset — ZERO game-specific key hardcoding in C!
    if (out_key_words != NULL && out_key_words_len >= ROME_KEY_WORDS) {
        size_t n_keys = sizeof(ROME_SCAN_KEYS) / sizeof(ROME_SCAN_KEYS[0]);
        for (size_t i = 0; i < n_keys; ++i) {
            int k = ROME_SCAN_KEYS[i];
            if (k >= 0 && k < (int)(ROME_KEY_WORDS * 64u) &&
                glfwGetKey(ctx->window, k) == GLFW_PRESS) {
                out_key_words[(uint32_t)k >> 6u] |= (1ULL << ((uint32_t)k & 63u));
            }
        }
    }

    return glfwWindowShouldClose(ctx->window) ? 0 : 1;
}

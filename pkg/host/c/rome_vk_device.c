#include "rome_gfx_internal.h"

#include <stdlib.h>
#include <string.h>

int rome_vk_has_instance_layer(const char *layer_name) {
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

int rome_vk_has_instance_ext(const char *ext_name) {
    uint32_t count = 0;
    if (vkEnumerateInstanceExtensionProperties(NULL, &count, NULL) != VK_SUCCESS || count == 0) {
        return 0;
    }
    VkExtensionProperties *exts = (VkExtensionProperties *)calloc(count, sizeof(*exts));
    if (!exts) return 0;
    vkEnumerateInstanceExtensionProperties(NULL, &count, exts);
    int found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (strcmp(exts[i].extensionName, ext_name) == 0) {
            found = 1;
            break;
        }
    }
    free(exts);
    return found;
}

int rome_vk_find_memory_type(
    VkPhysicalDevice phys,
    uint32_t type_filter,
    VkMemoryPropertyFlags required
) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) != 0u &&
            (mp.memoryTypes[i].propertyFlags & required) == required) {
            return (int)i;
        }
    }
    return -1;
}

int rome_vk_create_instance(
    RomeGfxContext *ctx,
    const char *const *extra_exts,
    uint32_t extra_ext_count
) {
    VkApplicationInfo app;
    memset(&app, 0, sizeof(app));
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Rome";
    app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app.pEngineName = "Rome";
    app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app.apiVersion = VK_API_VERSION_1_3;

    const char *val_layers[1] = { "VK_LAYER_KHRONOS_validation" };
    const char *want_val = getenv("ROME_VK_VALIDATION");
    int enable_val = (want_val != NULL && strcmp(want_val, "1") == 0 &&
                      rome_vk_has_instance_layer(val_layers[0]));

    const char *want_sync = getenv("ROME_VK_SYNC_VALIDATION");
    int enable_sync_feat = enable_val &&
                           (want_sync == NULL || strcmp(want_sync, "0") != 0) &&
                           rome_vk_has_instance_ext(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);

    uint32_t total_exts = extra_ext_count + (enable_sync_feat ? 1u : 0u);
    const char **all_exts = NULL;
    if (total_exts > 0u) {
        all_exts = (const char **)calloc(total_exts, sizeof(const char *));
        if (!all_exts) return 0;
        for (uint32_t i = 0; i < extra_ext_count; ++i) {
            all_exts[i] = extra_exts[i];
        }
        if (enable_sync_feat) {
            all_exts[extra_ext_count] = VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME;
        }
    }

    VkValidationFeatureEnableEXT sync_enables[1] = {
        VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT,
    };
    VkValidationFeaturesEXT val_feats;
    memset(&val_feats, 0, sizeof(val_feats));
    val_feats.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    val_feats.enabledValidationFeatureCount = 1u;
    val_feats.pEnabledValidationFeatures = sync_enables;

    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = total_exts;
    ici.ppEnabledExtensionNames = all_exts;
    if (enable_val) {
        ici.enabledLayerCount = 1u;
        ici.ppEnabledLayerNames = val_layers;
        if (enable_sync_feat) {
            ici.pNext = &val_feats;
        }
    }

    VkResult res = vkCreateInstance(&ici, NULL, &ctx->instance);
    free(all_exts);
    return res == VK_SUCCESS;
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

static int device_supports_rome_vk13(VkPhysicalDevice dev) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(dev, &props);
    if (props.apiVersion < VK_API_VERSION_1_3) {
        return 0;
    }
    VkPhysicalDeviceVulkan13Features v13;
    memset(&v13, 0, sizeof(v13));
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;

    VkPhysicalDeviceVulkan12Features v12;
    memset(&v12, 0, sizeof(v12));
    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.pNext = &v13;

    VkPhysicalDeviceFeatures2 feats2;
    memset(&feats2, 0, sizeof(feats2));
    feats2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    feats2.pNext = &v12;

    vkGetPhysicalDeviceFeatures2(dev, &feats2);
    return feats2.features.shaderInt64 == VK_TRUE &&
           v13.dynamicRendering == VK_TRUE &&
           v13.shaderDemoteToHelperInvocation == VK_TRUE &&
           v12.bufferDeviceAddress == VK_TRUE &&
           v12.descriptorIndexing == VK_TRUE &&
           v12.shaderSampledImageArrayNonUniformIndexing == VK_TRUE &&
           v12.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE &&
           v12.descriptorBindingPartiallyBound == VK_TRUE &&
           v12.runtimeDescriptorArray == VK_TRUE;
}

static int find_queue_families_surface(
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

    int has_gfx = 0, has_present = 0;
    uint32_t gfx = 0, present = 0;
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

int rome_vk_pick_physical_device(RomeGfxContext *ctx) {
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
    uint32_t best_gfx = 0, best_present = 0;
    memset(&best_props, 0, sizeof(best_props));

    for (uint32_t i = 0; i < count; ++i) {
        if (!device_supports_rome_vk13(devs[i])) continue;

        uint32_t gfx = 0, present = 0;
        if (ctx->is_offscreen) {
            if (!find_graphics_family_only(devs[i], &gfx)) continue;
            present = gfx;
        } else {
            if (!device_has_swapchain_ext(devs[i])) continue;
            if (!find_queue_families_surface(devs[i], ctx->surface, &gfx, &present)) continue;
            uint32_t fmt_cnt = 0, mode_cnt = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(devs[i], ctx->surface, &fmt_cnt, NULL);
            vkGetPhysicalDeviceSurfacePresentModesKHR(devs[i], ctx->surface, &mode_cnt, NULL);
            if (fmt_cnt == 0 || mode_cnt == 0) continue;
        }

        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(devs[i], &props);
        int score = 10;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score = 1000;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score = 500;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score = 200;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) score = 50;
        if (gfx == present) score += 20;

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

int rome_vk_create_logical_device_and_sync(RomeGfxContext *ctx) {
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qcis[2];
    uint32_t q_count = 0;
    memset(qcis, 0, sizeof(qcis));

    qcis[q_count].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qcis[q_count].queueFamilyIndex = ctx->graphics_family;
    qcis[q_count].queueCount = 1u;
    qcis[q_count].pQueuePriorities = &prio;
    q_count++;

    if (!ctx->is_offscreen && ctx->present_family != ctx->graphics_family) {
        qcis[q_count].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qcis[q_count].queueFamilyIndex = ctx->present_family;
        qcis[q_count].queueCount = 1u;
        qcis[q_count].pQueuePriorities = &prio;
        q_count++;
    }

    VkPhysicalDeviceFeatures avail_feats;
    vkGetPhysicalDeviceFeatures(ctx->phys_device, &avail_feats);
    VkPhysicalDeviceFeatures enable_feats;
    memset(&enable_feats, 0, sizeof(enable_feats));
    if (avail_feats.fillModeNonSolid) {
        enable_feats.fillModeNonSolid = VK_TRUE;
        ctx->supports_non_solid_fill = 1;
    }
    if (avail_feats.shaderInt64) {
        enable_feats.shaderInt64 = VK_TRUE;
    }
    if (avail_feats.samplerAnisotropy) {
        enable_feats.samplerAnisotropy = VK_TRUE;
        ctx->supports_anisotropy = 1;
        float lim = ctx->phys_props.limits.maxSamplerAnisotropy;
        ctx->max_anisotropy = (lim > 8.0f) ? 8.0f : lim;
    }

    VkPhysicalDeviceVulkan13Features v13;
    memset(&v13, 0, sizeof(v13));
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    v13.dynamicRendering = VK_TRUE;
    v13.shaderDemoteToHelperInvocation = VK_TRUE;

    VkPhysicalDeviceVulkan12Features v12;
    memset(&v12, 0, sizeof(v12));
    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.pNext = &v13;
    v12.bufferDeviceAddress = VK_TRUE;
    v12.descriptorIndexing = VK_TRUE;
    v12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    v12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    v12.descriptorBindingPartiallyBound = VK_TRUE;
    v12.runtimeDescriptorArray = VK_TRUE;

    const char *dev_exts[1] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

    VkDeviceCreateInfo dci;
    memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.pNext = &v12;
    dci.queueCreateInfoCount = q_count;
    dci.pQueueCreateInfos = qcis;
    dci.pEnabledFeatures = &enable_feats;
    if (!ctx->is_offscreen) {
        dci.enabledExtensionCount = 1u;
        dci.ppEnabledExtensionNames = dev_exts;
    }

    if (vkCreateDevice(ctx->phys_device, &dci, NULL, &ctx->device) != VK_SUCCESS) {
        return 0;
    }

    vkGetDeviceQueue(ctx->device, ctx->graphics_family, 0u, &ctx->graphics_queue);
    if (ctx->is_offscreen) {
        ctx->present_queue = ctx->graphics_queue;
    } else {
        vkGetDeviceQueue(ctx->device, ctx->present_family, 0u, &ctx->present_queue);
    }

    VkCommandPoolCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = ctx->graphics_family;
    if (vkCreateCommandPool(ctx->device, &cpci, NULL, &ctx->command_pool) != VK_SUCCESS) {
        return 0;
    }

    VkCommandBufferAllocateInfo cbai;
    memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = ctx->command_pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = ROME_MAX_FRAMES_IN_FLIGHT;
    if (vkAllocateCommandBuffers(ctx->device, &cbai, ctx->command_buffers) != VK_SUCCESS) {
        return 0;
    }

    VkSemaphoreCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fci;
    memset(&fci, 0, sizeof(fci));
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (!ctx->is_offscreen) {
            if (vkCreateSemaphore(ctx->device, &sci, NULL, &ctx->image_available[i]) != VK_SUCCESS) {
                return 0;
            }
        }
        if (vkCreateFence(ctx->device, &fci, NULL, &ctx->in_flight[i]) != VK_SUCCESS) {
            return 0;
        }
    }

    // Dedicated upload command buffer & fence (unsignaled until used).
    cbai.commandBufferCount = 1u;
    if (vkAllocateCommandBuffers(ctx->device, &cbai, &ctx->upload_cmd) != VK_SUCCESS) {
        return 0;
    }
    fci.flags = 0u;
    if (vkCreateFence(ctx->device, &fci, NULL, &ctx->upload_fence) != VK_SUCCESS) {
        return 0;
    }

    if (!rome_vk_create_bindless_resources(ctx)) {
        return 0;
    }
    return 1;
}

void rome_vk_destroy_depth_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (ctx->depth_views[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(ctx->device, ctx->depth_views[i], NULL);
            ctx->depth_views[i] = VK_NULL_HANDLE;
        }
        if (ctx->depth_images[i] != VK_NULL_HANDLE) {
            vkDestroyImage(ctx->device, ctx->depth_images[i], NULL);
            ctx->depth_images[i] = VK_NULL_HANDLE;
        }
        if (ctx->depth_mems[i] != VK_NULL_HANDLE) {
            vkFreeMemory(ctx->device, ctx->depth_mems[i], NULL);
            ctx->depth_mems[i] = VK_NULL_HANDLE;
        }
    }
    ctx->depth_format = VK_FORMAT_UNDEFINED;
}

int rome_vk_create_depth_resources(RomeGfxContext *ctx, uint32_t width, uint32_t height) {
    rome_vk_destroy_depth_resources(ctx);
    if (!ctx->enable_depth || width == 0u || height == 0u) {
        ctx->depth_format = VK_FORMAT_UNDEFINED;
        return 1;
    }

    VkFormat fmt = VK_FORMAT_D32_SFLOAT;
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(ctx->phys_device, fmt, &fp);
    if ((fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0u) {
        fmt = VK_FORMAT_D16_UNORM;
    }

    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        VkImageCreateInfo ici;
        memset(&ici, 0, sizeof(ici));
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = fmt;
        ici.extent.width = width;
        ici.extent.height = height;
        ici.extent.depth = 1u;
        ici.mipLevels = 1u;
        ici.arrayLayers = 1u;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        if (vkCreateImage(ctx->device, &ici, NULL, &ctx->depth_images[i]) != VK_SUCCESS) {
            rome_vk_destroy_depth_resources(ctx);
            return 0;
        }

        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(ctx->device, ctx->depth_images[i], &mr);
        int mt = rome_vk_find_memory_type(ctx->phys_device, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (mt < 0) {
            rome_vk_destroy_depth_resources(ctx);
            return 0;
        }

        VkMemoryAllocateInfo mai;
        memset(&mai, 0, sizeof(mai));
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = (uint32_t)mt;
        if (vkAllocateMemory(ctx->device, &mai, NULL, &ctx->depth_mems[i]) != VK_SUCCESS ||
            vkBindImageMemory(ctx->device, ctx->depth_images[i], ctx->depth_mems[i], 0u) != VK_SUCCESS) {
            rome_vk_destroy_depth_resources(ctx);
            return 0;
        }

        VkImageViewCreateInfo ivci;
        memset(&ivci, 0, sizeof(ivci));
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = ctx->depth_images[i];
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = fmt;
        ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        ivci.subresourceRange.levelCount = 1u;
        ivci.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(ctx->device, &ivci, NULL, &ctx->depth_views[i]) != VK_SUCCESS) {
            rome_vk_destroy_depth_resources(ctx);
            return 0;
        }
    }

    ctx->depth_format = fmt;
    return 1;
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
    *out_is_discrete =
        (ctx->phys_props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 1u : 0u;

    size_t len = strlen(ctx->phys_props.deviceName);
    if (out_name != NULL && out_name_cap > 0) {
        size_t copy_n = len < out_name_cap ? len : out_name_cap;
        memcpy(out_name, ctx->phys_props.deviceName, copy_n);
        return (uint64_t)copy_n;
    }
    return 0u;
}

uint64_t rome_gfx_probe_soa_ptr(const float *xs, const float *ys, uint64_t count) {
    if (xs == NULL || ys == NULL || count == 0) return 0u;
    uint64_t acc = 0x9E3779B97F4A7C15ULL;
    for (uint64_t i = 0; i < count; ++i) {
        uint32_t bx = 0u, by = 0u;
        memcpy(&bx, &xs[i], sizeof(uint32_t));
        memcpy(&by, &ys[i], sizeof(uint32_t));
        uint64_t pair = ((uint64_t)by << 32) | (uint64_t)bx;
        acc ^= pair + 0x9E3779B97F4A7C15ULL + (acc << 6) + (acc >> 2);
    }
    return acc;
}

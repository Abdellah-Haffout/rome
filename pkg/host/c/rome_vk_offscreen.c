#include "rome_gfx_internal.h"

#include <stdlib.h>
#include <string.h>

static VkFormat choose_offscreen_format(VkPhysicalDevice phys) {
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_R8G8B8A8_SRGB, &fp);
    VkFormatFeatureFlags need =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
    if ((fp.optimalTilingFeatures & need) == need) {
        return VK_FORMAT_R8G8B8A8_SRGB;
    }
    return VK_FORMAT_R8G8B8A8_UNORM;
}

void rome_vk_destroy_offscreen_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;

    rome_vk_destroy_depth_resources(ctx);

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
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (ctx->off_image_views[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(ctx->device, ctx->off_image_views[i], NULL);
            ctx->off_image_views[i] = VK_NULL_HANDLE;
        }
        if (ctx->off_images[i] != VK_NULL_HANDLE) {
            vkDestroyImage(ctx->device, ctx->off_images[i], NULL);
            ctx->off_images[i] = VK_NULL_HANDLE;
        }
        if (ctx->off_image_mems[i] != VK_NULL_HANDLE) {
            vkFreeMemory(ctx->device, ctx->off_image_mems[i], NULL);
            ctx->off_image_mems[i] = VK_NULL_HANDLE;
        }
    }
    ctx->readback_size = 0;
}

int rome_vk_create_offscreen_resources(RomeGfxContext *ctx, uint32_t width, uint32_t height) {
    ctx->off_width = width;
    ctx->off_height = height;
    ctx->off_format = choose_offscreen_format(ctx->phys_device);
    ctx->active_color_format = ctx->off_format;
    ctx->readback_size = (VkDeviceSize)width * (VkDeviceSize)height * 4u;

    // Allocate one independent offscreen color target per frame-in-flight (prevents WAW hazards!).
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        VkImageCreateInfo ici;
        memset(&ici, 0, sizeof(ici));
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = ctx->off_format;
        ici.extent.width = width;
        ici.extent.height = height;
        ici.extent.depth = 1u;
        ici.mipLevels = 1u;
        ici.arrayLayers = 1u;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        if (vkCreateImage(ctx->device, &ici, NULL, &ctx->off_images[i]) != VK_SUCCESS) {
            return 0;
        }

        VkMemoryRequirements imr;
        vkGetImageMemoryRequirements(ctx->device, ctx->off_images[i], &imr);
        int imt = rome_vk_find_memory_type(ctx->phys_device, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (imt < 0) return 0;

        VkMemoryAllocateInfo imai;
        memset(&imai, 0, sizeof(imai));
        imai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        imai.allocationSize = imr.size;
        imai.memoryTypeIndex = (uint32_t)imt;
        if (vkAllocateMemory(ctx->device, &imai, NULL, &ctx->off_image_mems[i]) != VK_SUCCESS ||
            vkBindImageMemory(ctx->device, ctx->off_images[i], ctx->off_image_mems[i], 0u) != VK_SUCCESS) {
            return 0;
        }

        VkImageViewCreateInfo ivci;
        memset(&ivci, 0, sizeof(ivci));
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = ctx->off_images[i];
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = ctx->off_format;
        ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.levelCount = 1u;
        ivci.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(ctx->device, &ivci, NULL, &ctx->off_image_views[i]) != VK_SUCCESS) {
            return 0;
        }
    }

    if (!rome_vk_create_depth_resources(ctx, width, height)) {
        return 0;
    }

    // Host-visible cached readback buffer (used ONLY when caller passes non-empty `out_rgba`;
    // `end_frame` waits on `in_flight[fi]` before `memcpy`, so single staging buffer is race-free).
    VkBufferCreateInfo bci;
    memset(&bci, 0, sizeof(bci));
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = ctx->readback_size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(ctx->device, &bci, NULL, &ctx->readback_buf) != VK_SUCCESS) {
        return 0;
    }

    VkMemoryRequirements bmr;
    vkGetBufferMemoryRequirements(ctx->device, ctx->readback_buf, &bmr);
    int bmt = rome_vk_find_memory_type(
        ctx->phys_device,
        bmr.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT
    );
    if (bmt < 0) {
        bmt = rome_vk_find_memory_type(
            ctx->phys_device,
            bmr.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
        );
    }
    if (bmt < 0) return 0;

    VkMemoryAllocateInfo bmai;
    memset(&bmai, 0, sizeof(bmai));
    bmai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    bmai.allocationSize = bmr.size;
    bmai.memoryTypeIndex = (uint32_t)bmt;
    if (vkAllocateMemory(ctx->device, &bmai, NULL, &ctx->readback_mem) != VK_SUCCESS ||
        vkBindBufferMemory(ctx->device, ctx->readback_buf, ctx->readback_mem, 0u) != VK_SUCCESS ||
        vkMapMemory(ctx->device, ctx->readback_mem, 0u, ctx->readback_size, 0u, &ctx->readback_mapped) != VK_SUCCESS) {
        return 0;
    }

    return 1;
}

uint64_t rome_gfx_open_offscreen(uint32_t width, uint32_t height, uint32_t enable_depth) {
    if (width == 0u || height == 0u || width > 8192u || height > 8192u) return 0u;

    RomeGfxContext *ctx = (RomeGfxContext *)calloc(1, sizeof(*ctx));
    if (!ctx) return 0u;
    ctx->is_offscreen = 1;
    ctx->glfw_ref_held = 0;
    ctx->enable_depth = enable_depth != 0u ? 1 : 0;

    // ZERO GLFW, ZERO X11/Wayland surface extensions!
    if (!rome_vk_create_instance(ctx, NULL, 0u) ||
        !rome_vk_pick_physical_device(ctx) ||
        !rome_vk_create_logical_device_and_sync(ctx) ||
        !rome_vk_create_offscreen_resources(ctx, width, height)) {
        rome_gfx_close((uint64_t)(uintptr_t)ctx);
        return 0u;
    }

    return (uint64_t)(uintptr_t)ctx;
}

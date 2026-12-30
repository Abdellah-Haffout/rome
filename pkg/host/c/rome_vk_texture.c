#include "rome_gfx_internal.h"

#include <stdlib.h>
#include <string.h>

// ============================================================================
// Permanent Global Bindless Set 0 + Generic Textures & Samplers
//   set = 0, binding = 0: texture2D[ROME_MAX_TEXTURES] (SAMPLED_IMAGE)
//   set = 0, binding = 1: sampler[ROME_MAX_SAMPLERS]     (SAMPLER)
// One shared VkPipelineLayout (128 B push constants) serves all game shaders.
// ============================================================================

VkFormat rome_vk_map_tex_format(uint32_t fmt_id) {
    switch (fmt_id) {
        case ROME_TEX_FMT_RGBA8_UNORM:  return VK_FORMAT_R8G8B8A8_UNORM;
        case ROME_TEX_FMT_RGBA8_SRGB:   return VK_FORMAT_R8G8B8A8_SRGB;
        case ROME_TEX_FMT_R8_UNORM:     return VK_FORMAT_R8_UNORM;
        case ROME_TEX_FMT_RG16_FLOAT:   return VK_FORMAT_R16G16_SFLOAT;
        case ROME_TEX_FMT_RGBA16_FLOAT: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case ROME_TEX_FMT_D32_SFLOAT:   return VK_FORMAT_D32_SFLOAT;
        default:                        return VK_FORMAT_R8G8B8A8_UNORM;
    }
}

static size_t tex_format_bytes_per_pixel(uint32_t fmt_id) {
    switch (fmt_id) {
        case ROME_TEX_FMT_R8_UNORM:     return 1u;
        case ROME_TEX_FMT_RG16_FLOAT:   return 4u;
        case ROME_TEX_FMT_RGBA16_FLOAT: return 8u;
        case ROME_TEX_FMT_D32_SFLOAT:   return 4u;
        default:                        return 4u;
    }
}

static VkImageAspectFlags tex_format_aspect(uint32_t fmt_id) {
    return (fmt_id == ROME_TEX_FMT_D32_SFLOAT)
        ? VK_IMAGE_ASPECT_DEPTH_BIT
        : VK_IMAGE_ASPECT_COLOR_BIT;
}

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
) {
    VkImageMemoryBarrier imb;
    memset(&imb, 0, sizeof(imb));
    imb.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    imb.oldLayout = old_layout;
    imb.newLayout = new_layout;
    imb.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imb.image = image;
    imb.subresourceRange.aspectMask = aspect;
    imb.subresourceRange.levelCount = 1u;
    imb.subresourceRange.layerCount = 1u;
    imb.srcAccessMask = src_access;
    imb.dstAccessMask = dst_access;
    vkCmdPipelineBarrier(cb, src_stage, dst_stage, 0u, 0u, NULL, 0u, NULL, 1u, &imb);
}

static void layout_src_sync(
    VkImageLayout layout,
    VkPipelineStageFlags *out_stage,
    VkAccessFlags *out_access
) {
    switch (layout) {
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            *out_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            *out_access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            *out_stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            *out_access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            *out_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
            *out_access = VK_ACCESS_SHADER_READ_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            *out_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
            *out_access = VK_ACCESS_TRANSFER_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            *out_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
            *out_access = VK_ACCESS_TRANSFER_READ_BIT;
            break;
        default:
            *out_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            *out_access = 0u;
            break;
    }
}

void rome_vk_transition_tex_slot(
    VkCommandBuffer cb,
    RomeTextureSlot *slot,
    uint32_t copy_idx,
    VkImageLayout new_layout,
    VkPipelineStageFlags dst_stage,
    VkAccessFlags dst_access
) {
    VkImageLayout old_layout = slot->layouts[copy_idx];
    VkPipelineStageFlags src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkAccessFlags src_access = 0u;
    layout_src_sync(old_layout, &src_stage, &src_access);
    rome_vk_transition_image(
        cb,
        slot->images[copy_idx],
        slot->aspect,
        old_layout,
        new_layout,
        src_stage,
        src_access,
        dst_stage,
        dst_access
    );
    slot->layouts[copy_idx] = new_layout;
}

int rome_vk_create_bindless_resources(RomeGfxContext *ctx) {
    VkDescriptorSetLayoutBinding bindings[2];
    memset(bindings, 0, sizeof(bindings));

    bindings[0].binding = 0u;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[0].descriptorCount = ROME_MAX_TEXTURES;
    bindings[0].stageFlags = ROME_GLOBAL_PUSH_STAGES;

    bindings[1].binding = 1u;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    bindings[1].descriptorCount = ROME_MAX_SAMPLERS;
    bindings[1].stageFlags = ROME_GLOBAL_PUSH_STAGES;

    VkDescriptorBindingFlags bflags[2] = {
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
    };
    VkDescriptorSetLayoutBindingFlagsCreateInfo bfl_info;
    memset(&bfl_info, 0, sizeof(bfl_info));
    bfl_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    bfl_info.bindingCount = 2u;
    bfl_info.pBindingFlags = bflags;

    VkDescriptorSetLayoutCreateInfo dslci;
    memset(&dslci, 0, sizeof(dslci));
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.pNext = &bfl_info;
    dslci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    dslci.bindingCount = 2u;
    dslci.pBindings = bindings;

    if (vkCreateDescriptorSetLayout(ctx->device, &dslci, NULL, &ctx->bindless_set_layout) != VK_SUCCESS) {
        return 0;
    }

    VkDescriptorPoolSize sizes[2];
    sizes[0].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    sizes[0].descriptorCount = ROME_MAX_TEXTURES * ROME_MAX_FRAMES_IN_FLIGHT;
    sizes[1].type = VK_DESCRIPTOR_TYPE_SAMPLER;
    sizes[1].descriptorCount = ROME_MAX_SAMPLERS * ROME_MAX_FRAMES_IN_FLIGHT;

    VkDescriptorPoolCreateInfo dpci;
    memset(&dpci, 0, sizeof(dpci));
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    dpci.maxSets = ROME_MAX_FRAMES_IN_FLIGHT;
    dpci.poolSizeCount = 2u;
    dpci.pPoolSizes = sizes;

    if (vkCreateDescriptorPool(ctx->device, &dpci, NULL, &ctx->bindless_pool) != VK_SUCCESS) {
        rome_vk_destroy_bindless_resources(ctx);
        return 0;
    }

    VkDescriptorSetLayout layouts[ROME_MAX_FRAMES_IN_FLIGHT];
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        layouts[i] = ctx->bindless_set_layout;
    }
    VkDescriptorSetAllocateInfo dsai;
    memset(&dsai, 0, sizeof(dsai));
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool = ctx->bindless_pool;
    dsai.descriptorSetCount = ROME_MAX_FRAMES_IN_FLIGHT;
    dsai.pSetLayouts = layouts;

    if (vkAllocateDescriptorSets(ctx->device, &dsai, ctx->bindless_sets) != VK_SUCCESS) {
        rome_vk_destroy_bindless_resources(ctx);
        return 0;
    }

    VkPushConstantRange pcr;
    pcr.stageFlags = ROME_GLOBAL_PUSH_STAGES;
    pcr.offset = 0u;
    pcr.size = ROME_MAX_PUSH_BYTES;

    VkPipelineLayoutCreateInfo plci;
    memset(&plci, 0, sizeof(plci));
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1u;
    plci.pSetLayouts = &ctx->bindless_set_layout;
    plci.pushConstantRangeCount = 1u;
    plci.pPushConstantRanges = &pcr;

    if (vkCreatePipelineLayout(ctx->device, &plci, NULL, &ctx->global_pipeline_layout) != VK_SUCCESS) {
        rome_vk_destroy_bindless_resources(ctx);
        return 0;
    }

    return 1;
}

void rome_vk_destroy_bindless_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    if (ctx->global_pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(ctx->device, ctx->global_pipeline_layout, NULL);
        ctx->global_pipeline_layout = VK_NULL_HANDLE;
    }
    if (ctx->bindless_pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(ctx->device, ctx->bindless_pool, NULL);
        ctx->bindless_pool = VK_NULL_HANDLE;
    }
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        ctx->bindless_sets[i] = VK_NULL_HANDLE;
    }
    if (ctx->bindless_set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(ctx->device, ctx->bindless_set_layout, NULL);
        ctx->bindless_set_layout = VK_NULL_HANDLE;
    }
}

static void free_texture_slot_immediate(RomeGfxContext *ctx, RomeTextureSlot *slot) {
    if (!slot->alive) return;
    uint32_t copies = (slot->usage_flags & ROME_TEX_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    for (uint32_t i = 0; i < copies; ++i) {
        if (slot->views[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(ctx->device, slot->views[i], NULL);
        }
        if (slot->images[i] != VK_NULL_HANDLE) {
            vkDestroyImage(ctx->device, slot->images[i], NULL);
        }
        if (slot->mems[i] != VK_NULL_HANDLE) {
            vkFreeMemory(ctx->device, slot->mems[i], NULL);
        }
    }
    memset(slot, 0, sizeof(*slot));
}

static void free_sampler_slot_immediate(RomeGfxContext *ctx, RomeSamplerSlot *slot) {
    if (!slot->alive) return;
    if (slot->sampler != VK_NULL_HANDLE) {
        vkDestroySampler(ctx->device, slot->sampler, NULL);
    }
    memset(slot, 0, sizeof(*slot));
}

void rome_vk_destroy_all_textures_and_samplers(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    for (uint32_t i = 0; i < ROME_MAX_TEXTURES; ++i) {
        free_texture_slot_immediate(ctx, &ctx->textures[i]);
    }
    for (uint32_t i = 0; i < ROME_MAX_SAMPLERS; ++i) {
        free_sampler_slot_immediate(ctx, &ctx->samplers[i]);
    }
}

static void write_bindless_image(RomeGfxContext *ctx, uint32_t slot_idx, const RomeTextureSlot *slot) {
    int per_frame = (slot->usage_flags & ROME_TEX_PER_FRAME) != 0u;
    VkDescriptorImageInfo infos[ROME_MAX_FRAMES_IN_FLIGHT];
    VkWriteDescriptorSet writes[ROME_MAX_FRAMES_IN_FLIGHT];
    memset(infos, 0, sizeof(infos));
    memset(writes, 0, sizeof(writes));

    for (uint32_t f = 0; f < ROME_MAX_FRAMES_IN_FLIGHT; ++f) {
        uint32_t c = per_frame ? f : 0u;
        infos[f].imageView = slot->views[c];
        infos[f].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        writes[f].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[f].dstSet = ctx->bindless_sets[f];
        writes[f].dstBinding = 0u;
        writes[f].dstArrayElement = slot_idx;
        writes[f].descriptorCount = 1u;
        writes[f].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[f].pImageInfo = &infos[f];
    }
    vkUpdateDescriptorSets(ctx->device, ROME_MAX_FRAMES_IN_FLIGHT, writes, 0u, NULL);
}

static void write_bindless_sampler(RomeGfxContext *ctx, uint32_t slot_idx, VkSampler sampler) {
    VkDescriptorImageInfo info;
    memset(&info, 0, sizeof(info));
    info.sampler = sampler;

    VkWriteDescriptorSet writes[ROME_MAX_FRAMES_IN_FLIGHT];
    memset(writes, 0, sizeof(writes));
    for (uint32_t f = 0; f < ROME_MAX_FRAMES_IN_FLIGHT; ++f) {
        writes[f].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[f].dstSet = ctx->bindless_sets[f];
        writes[f].dstBinding = 1u;
        writes[f].dstArrayElement = slot_idx;
        writes[f].descriptorCount = 1u;
        writes[f].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[f].pImageInfo = &info;
    }
    vkUpdateDescriptorSets(ctx->device, ROME_MAX_FRAMES_IN_FLIGHT, writes, 0u, NULL);
}

static uint32_t calc_mip_levels(uint32_t w, uint32_t h) {
    uint32_t m = (w > h) ? w : h;
    uint32_t levels = 1u;
    while (m > 1u) {
        m >>= 1u;
        levels++;
    }
    return levels;
}

static void transition_mip(
    VkCommandBuffer cb,
    VkImage image,
    VkImageAspectFlags aspect,
    uint32_t mip_level,
    VkImageLayout old_layout,
    VkImageLayout new_layout,
    VkPipelineStageFlags src_stage,
    VkAccessFlags src_access,
    VkPipelineStageFlags dst_stage,
    VkAccessFlags dst_access
) {
    VkImageMemoryBarrier imb;
    memset(&imb, 0, sizeof(imb));
    imb.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    imb.oldLayout = old_layout;
    imb.newLayout = new_layout;
    imb.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imb.image = image;
    imb.subresourceRange.aspectMask = aspect;
    imb.subresourceRange.baseMipLevel = mip_level;
    imb.subresourceRange.levelCount = 1u;
    imb.subresourceRange.layerCount = 1u;
    imb.srcAccessMask = src_access;
    imb.dstAccessMask = dst_access;
    vkCmdPipelineBarrier(cb, src_stage, dst_stage, 0u, 0u, NULL, 0u, NULL, 1u, &imb);
}

static int upload_texture_pixels(
    RomeGfxContext *ctx,
    RomeTextureSlot *slot,
    uint32_t copies,
    const uint8_t *pixels,
    size_t byte_len
) {
    VkBuffer staging_buf = VK_NULL_HANDLE;
    VkDeviceMemory staging_mem = VK_NULL_HANDLE;
    void *mapped = NULL;

    VkBufferCreateInfo bci;
    memset(&bci, 0, sizeof(bci));
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = (VkDeviceSize)byte_len;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateBuffer(ctx->device, &bci, NULL, &staging_buf) != VK_SUCCESS) {
        return 0;
    }
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(ctx->device, staging_buf, &mr);
    int mt = rome_vk_find_memory_type(
        ctx->phys_device,
        mr.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
    );
    if (mt < 0) {
        vkDestroyBuffer(ctx->device, staging_buf, NULL);
        return 0;
    }
    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = (uint32_t)mt;
    if (vkAllocateMemory(ctx->device, &mai, NULL, &staging_mem) != VK_SUCCESS ||
        vkBindBufferMemory(ctx->device, staging_buf, staging_mem, 0u) != VK_SUCCESS ||
        vkMapMemory(ctx->device, staging_mem, 0u, (VkDeviceSize)byte_len, 0u, &mapped) != VK_SUCCESS) {
        if (staging_buf != VK_NULL_HANDLE) vkDestroyBuffer(ctx->device, staging_buf, NULL);
        if (staging_mem != VK_NULL_HANDLE) vkFreeMemory(ctx->device, staging_mem, NULL);
        return 0;
    }
    memcpy(mapped, pixels, byte_len);
    vkUnmapMemory(ctx->device, staging_mem);

    VkCommandBuffer cb = ctx->upload_cmd;
    vkResetCommandBuffer(cb, 0u);
    VkCommandBufferBeginInfo bi;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    int ok = 0;
    uint32_t mips = slot->mip_levels > 0u ? slot->mip_levels : 1u;
    if (vkBeginCommandBuffer(cb, &bi) == VK_SUCCESS) {
        for (uint32_t c = 0; c < copies; ++c) {
            VkImage img = slot->images[c];
            transition_mip(
                cb, img, slot->aspect, 0u,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0u,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT
            );
            VkBufferImageCopy region;
            memset(&region, 0, sizeof(region));
            region.imageSubresource.aspectMask = slot->aspect;
            region.imageSubresource.layerCount = 1u;
            region.imageExtent.width = slot->width;
            region.imageExtent.height = slot->height;
            region.imageExtent.depth = 1u;
            vkCmdCopyBufferToImage(
                cb, staging_buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &region
            );

            if (mips > 1u) {
                int32_t mw = (int32_t)slot->width;
                int32_t mh = (int32_t)slot->height;
                for (uint32_t m = 1u; m < mips; ++m) {
                    int32_t nw = (mw > 1) ? (mw >> 1) : 1;
                    int32_t nh = (mh > 1) ? (mh >> 1) : 1;
                    transition_mip(
                        cb, img, slot->aspect, m - 1u,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT
                    );
                    transition_mip(
                        cb, img, slot->aspect, m,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0u,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT
                    );
                    VkImageBlit blit;
                    memset(&blit, 0, sizeof(blit));
                    blit.srcSubresource.aspectMask = slot->aspect;
                    blit.srcSubresource.mipLevel = m - 1u;
                    blit.srcSubresource.layerCount = 1u;
                    blit.srcOffsets[1].x = mw;
                    blit.srcOffsets[1].y = mh;
                    blit.srcOffsets[1].z = 1;
                    blit.dstSubresource.aspectMask = slot->aspect;
                    blit.dstSubresource.mipLevel = m;
                    blit.dstSubresource.layerCount = 1u;
                    blit.dstOffsets[1].x = nw;
                    blit.dstOffsets[1].y = nh;
                    blit.dstOffsets[1].z = 1;
                    vkCmdBlitImage(
                        cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        1u, &blit, VK_FILTER_LINEAR
                    );
                    if (slot->usage_flags & ROME_TEX_SAMPLED) {
                        transition_mip(
                            cb, img, slot->aspect, m - 1u,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                            VK_ACCESS_SHADER_READ_BIT
                        );
                    }
                    mw = nw;
                    mh = nh;
                }
                if (slot->usage_flags & ROME_TEX_SAMPLED) {
                    transition_mip(
                        cb, img, slot->aspect, mips - 1u,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                        VK_ACCESS_SHADER_READ_BIT
                    );
                    slot->layouts[c] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                } else {
                    slot->layouts[c] = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                }
            } else {
                slot->layouts[c] = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                if (slot->usage_flags & ROME_TEX_SAMPLED) {
                    rome_vk_transition_tex_slot(
                        cb, slot, c,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                        VK_ACCESS_SHADER_READ_BIT
                    );
                }
            }
        }
        if (vkEndCommandBuffer(cb) == VK_SUCCESS) {
            VkSubmitInfo sub;
            memset(&sub, 0, sizeof(sub));
            sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            sub.commandBufferCount = 1u;
            sub.pCommandBuffers = &cb;
            if (vkResetFences(ctx->device, 1u, &ctx->upload_fence) == VK_SUCCESS &&
                vkQueueSubmit(ctx->graphics_queue, 1u, &sub, ctx->upload_fence) == VK_SUCCESS &&
                vkWaitForFences(ctx->device, 1u, &ctx->upload_fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS) {
                ok = 1;
            }
        }
    }

    vkDestroyBuffer(ctx->device, staging_buf, NULL);
    vkFreeMemory(ctx->device, staging_mem, NULL);
    return ok;
}

uint32_t rome_gfx_create_texture(
    uint64_t handle,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    uint32_t usage_flags,
    const uint8_t *pixels,
    size_t byte_len
) {
    if (handle == 0 || width == 0u || height == 0u || format > ROME_TEX_FMT_D32_SFLOAT) return 0u;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->pass_in_progress && pixels != NULL && byte_len > 0) return 0u;

    int has_pixels = (pixels != NULL && byte_len > 0);
    if (has_pixels) {
        size_t need = (size_t)width * (size_t)height * tex_format_bytes_per_pixel(format);
        if (byte_len < need) return 0u;
    }

    uint32_t idx = ROME_MAX_TEXTURES;
    for (uint32_t i = 0; i < ROME_MAX_TEXTURES; ++i) {
        if (!ctx->textures[i].alive && !ctx->textures[i].retiring) {
            idx = i;
            break;
        }
    }
    if (idx >= ROME_MAX_TEXTURES) return 0u;

    VkImageUsageFlags vk_usage = 0u;
    if (usage_flags & ROME_TEX_SAMPLED)          vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (usage_flags & ROME_TEX_COLOR_ATTACHMENT) vk_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (usage_flags & ROME_TEX_DEPTH_ATTACHMENT) vk_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if ((usage_flags & ROME_TEX_TRANSFER_DST) || has_pixels) vk_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (usage_flags & ROME_TEX_TRANSFER_SRC)     vk_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vk_usage == 0u) vk_usage = VK_IMAGE_USAGE_SAMPLED_BIT;

    uint32_t effective_flags = usage_flags | (has_pixels ? ROME_TEX_TRANSFER_DST : 0u);
    uint32_t copies = (effective_flags & ROME_TEX_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    VkFormat vk_fmt = rome_vk_map_tex_format(format);
    VkImageAspectFlags aspect = tex_format_aspect(format);
    uint32_t mip_levels = 1u;
    if ((usage_flags & ROME_TEX_GEN_MIPS) && has_pixels && format != ROME_TEX_FMT_D32_SFLOAT) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(ctx->phys_device, vk_fmt, &fp);
        VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                    VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((fp.optimalTilingFeatures & need) == need) {
            mip_levels = calc_mip_levels(width, height);
            if (mip_levels > 1u) {
                vk_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            }
        }
    }

    RomeTextureSlot *slot = &ctx->textures[idx];
    memset(slot, 0, sizeof(*slot));
    slot->alive = 1;
    slot->width = width;
    slot->height = height;
    slot->mip_levels = mip_levels;
    slot->format_id = format;
    slot->usage_flags = effective_flags;
    slot->vk_format = vk_fmt;
    slot->aspect = aspect;

    for (uint32_t c = 0; c < copies; ++c) {
        VkImageCreateInfo ici;
        memset(&ici, 0, sizeof(ici));
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = vk_fmt;
        ici.extent.width = width;
        ici.extent.height = height;
        ici.extent.depth = 1u;
        ici.mipLevels = mip_levels;
        ici.arrayLayers = 1u;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = vk_usage;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        if (vkCreateImage(ctx->device, &ici, NULL, &slot->images[c]) != VK_SUCCESS) {
            free_texture_slot_immediate(ctx, slot);
            return 0u;
        }

        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(ctx->device, slot->images[c], &mr);
        int mt = rome_vk_find_memory_type(ctx->phys_device, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (mt < 0) {
            free_texture_slot_immediate(ctx, slot);
            return 0u;
        }
        VkMemoryAllocateInfo mai;
        memset(&mai, 0, sizeof(mai));
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = (uint32_t)mt;
        if (vkAllocateMemory(ctx->device, &mai, NULL, &slot->mems[c]) != VK_SUCCESS ||
            vkBindImageMemory(ctx->device, slot->images[c], slot->mems[c], 0u) != VK_SUCCESS) {
            free_texture_slot_immediate(ctx, slot);
            return 0u;
        }

        VkImageViewCreateInfo ivci;
        memset(&ivci, 0, sizeof(ivci));
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = slot->images[c];
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = vk_fmt;
        ivci.subresourceRange.aspectMask = aspect;
        ivci.subresourceRange.levelCount = mip_levels;
        ivci.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(ctx->device, &ivci, NULL, &slot->views[c]) != VK_SUCCESS) {
            free_texture_slot_immediate(ctx, slot);
            return 0u;
        }
        slot->layouts[c] = VK_IMAGE_LAYOUT_UNDEFINED;
    }

    if (has_pixels) {
        if (!upload_texture_pixels(ctx, slot, copies, pixels, byte_len)) {
            free_texture_slot_immediate(ctx, slot);
            return 0u;
        }
    }

    if (effective_flags & ROME_TEX_SAMPLED) {
        write_bindless_image(ctx, idx, slot);
    }
    return idx + 1u;
}

void rome_gfx_destroy_texture(uint64_t handle, uint32_t tex_id) {
    if (handle == 0 || tex_id == 0u || tex_id > ROME_MAX_TEXTURES) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    uint32_t idx = tex_id - 1u;
    RomeTextureSlot *slot = &ctx->textures[idx];
    if (!slot->alive || ctx->device == VK_NULL_HANDLE) return;

    uint32_t copies = (slot->usage_flags & ROME_TEX_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    for (uint32_t c = 0; c < copies; ++c) {
        if (slot->views[c] != VK_NULL_HANDLE) {
            rome_rhi_enqueue_deferred(ctx, ROME_DEF_IMAGE_VIEW, (uint64_t)(uintptr_t)slot->views[c], NULL);
            slot->views[c] = VK_NULL_HANDLE;
        }
        if (slot->images[c] != VK_NULL_HANDLE) {
            rome_rhi_enqueue_deferred(ctx, ROME_DEF_IMAGE, (uint64_t)(uintptr_t)slot->images[c], NULL);
            slot->images[c] = VK_NULL_HANDLE;
        }
        if (slot->mems[c] != VK_NULL_HANDLE) {
            rome_rhi_enqueue_deferred(ctx, ROME_DEF_MEMORY, (uint64_t)(uintptr_t)slot->mems[c], NULL);
            slot->mems[c] = VK_NULL_HANDLE;
        }
    }
    slot->alive = 0;
    slot->retiring = 1;
    // Delay descriptor slot reuse until every in-flight frame referencing this slot has retired.
    rome_rhi_enqueue_deferred(ctx, ROME_DEF_TEX_SLOT_RELEASE, (uint64_t)idx, NULL);
}

static VkSamplerAddressMode map_address_mode(uint32_t mode) {
    switch (mode) {
        case ROME_ADDR_CLAMP_EDGE:   return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case ROME_ADDR_CLAMP_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        default:                     return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}

uint32_t rome_gfx_create_sampler(
    uint64_t handle,
    uint32_t filter,
    uint32_t address_mode
) {
    if (handle == 0) return 0u;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;

    uint32_t idx = ROME_MAX_SAMPLERS;
    for (uint32_t i = 0; i < ROME_MAX_SAMPLERS; ++i) {
        if (!ctx->samplers[i].alive && !ctx->samplers[i].retiring) {
            idx = i;
            break;
        }
    }
    if (idx >= ROME_MAX_SAMPLERS) return 0u;

    VkFilter vk_f = (filter == ROME_FILTER_NEAREST) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    VkSamplerAddressMode am = map_address_mode(address_mode);

    VkSamplerCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = vk_f;
    sci.minFilter = vk_f;
    sci.mipmapMode = (filter == ROME_FILTER_NEAREST)
        ? VK_SAMPLER_MIPMAP_MODE_NEAREST
        : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sci.addressModeU = am;
    sci.addressModeV = am;
    sci.addressModeW = am;
    sci.minLod = 0.0f;
    sci.maxLod = (filter == ROME_FILTER_NEAREST) ? 0.0f : VK_LOD_CLAMP_NONE;
    if (filter == ROME_FILTER_LINEAR && ctx->supports_anisotropy) {
        sci.anisotropyEnable = VK_TRUE;
        sci.maxAnisotropy = ctx->max_anisotropy;
    }
    sci.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;

    VkSampler samp = VK_NULL_HANDLE;
    if (vkCreateSampler(ctx->device, &sci, NULL, &samp) != VK_SUCCESS) {
        return 0u;
    }

    ctx->samplers[idx].alive = 1;
    ctx->samplers[idx].retiring = 0;
    ctx->samplers[idx].sampler = samp;
    write_bindless_sampler(ctx, idx, samp);
    return idx + 1u;
}

void rome_gfx_destroy_sampler(uint64_t handle, uint32_t samp_id) {
    if (handle == 0 || samp_id == 0u || samp_id > ROME_MAX_SAMPLERS) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    uint32_t idx = samp_id - 1u;
    RomeSamplerSlot *slot = &ctx->samplers[idx];
    if (!slot->alive || ctx->device == VK_NULL_HANDLE) return;

    if (slot->sampler != VK_NULL_HANDLE) {
        rome_rhi_enqueue_deferred(ctx, ROME_DEF_SAMPLER, (uint64_t)(uintptr_t)slot->sampler, NULL);
        slot->sampler = VK_NULL_HANDLE;
    }
    slot->alive = 0;
    slot->retiring = 1;
    rome_rhi_enqueue_deferred(ctx, ROME_DEF_SAMP_SLOT_RELEASE, (uint64_t)idx, NULL);
}

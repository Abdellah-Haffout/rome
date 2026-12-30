#include "rome_gfx_internal.h"

#include <stdlib.h>
#include <string.h>

// ============================================================================
// Deferred Free Queue (Zero `vkDeviceWaitIdle` during gameplay streaming!)
// ============================================================================

static void destroy_deferred_item(RomeGfxContext *ctx, const RomeDeferredItem *item) {
    switch (item->kind) {
        case ROME_DEF_BUFFER:
            vkDestroyBuffer(ctx->device, (VkBuffer)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_MEMORY: {
            VkDeviceMemory mem = (VkDeviceMemory)(uintptr_t)item->vk_handle;
            if (item->mapped != NULL) {
                vkUnmapMemory(ctx->device, mem);
            }
            vkFreeMemory(ctx->device, mem, NULL);
            break;
        }
        case ROME_DEF_PIPELINE:
            vkDestroyPipeline(ctx->device, (VkPipeline)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_PIPE_LAYOUT:
            vkDestroyPipelineLayout(ctx->device, (VkPipelineLayout)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_IMAGE:
            vkDestroyImage(ctx->device, (VkImage)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_IMAGE_VIEW:
            vkDestroyImageView(ctx->device, (VkImageView)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_SAMPLER:
            vkDestroySampler(ctx->device, (VkSampler)(uintptr_t)item->vk_handle, NULL);
            break;
        case ROME_DEF_TEX_SLOT_RELEASE: {
            uint32_t idx = (uint32_t)item->vk_handle;
            if (idx < ROME_MAX_TEXTURES) {
                ctx->textures[idx].retiring = 0;
            }
            break;
        }
        case ROME_DEF_SAMP_SLOT_RELEASE: {
            uint32_t idx = (uint32_t)item->vk_handle;
            if (idx < ROME_MAX_SAMPLERS) {
                ctx->samplers[idx].retiring = 0;
            }
            break;
        }
        default:
            break;
    }
}

static uint64_t safe_retired_epoch(const RomeGfxContext *ctx) {
    uint64_t safe = ctx->frame_epoch;
    for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
        if (ctx->slot_busy[i]) {
            uint64_t prev = ctx->slot_epoch[i] > 0u ? (ctx->slot_epoch[i] - 1u) : 0u;
            if (prev < safe) safe = prev;
        }
    }
    return safe;
}

void rome_rhi_flush_deferred(RomeGfxContext *ctx, int force_all) {
    if (!ctx || ctx->device == VK_NULL_HANDLE || ctx->deferred_count == 0u) return;
    uint64_t safe = force_all ? UINT64_MAX : safe_retired_epoch(ctx);
    uint32_t write_i = 0u;
    for (uint32_t i = 0; i < ctx->deferred_count; ++i) {
        if (ctx->deferred[i].retire_epoch <= safe) {
            destroy_deferred_item(ctx, &ctx->deferred[i]);
        } else {
            ctx->deferred[write_i++] = ctx->deferred[i];
        }
    }
    ctx->deferred_count = write_i;
}

void rome_rhi_enqueue_deferred(RomeGfxContext *ctx, uint32_t kind, uint64_t vk_handle, void *mapped) {
    if (kind != ROME_DEF_TEX_SLOT_RELEASE && kind != ROME_DEF_SAMP_SLOT_RELEASE && vk_handle == 0u) return;
    if (ctx->deferred_count >= ROME_DEFERRED_FREE_CAP) {
        rome_rhi_flush_deferred(ctx, 0);
        if (ctx->deferred_count >= ROME_DEFERRED_FREE_CAP) {
            // Emergency drain: wait only on busy slot fences (still avoids global device idle).
            for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
                if (ctx->slot_busy[i]) {
                    vkWaitForFences(ctx->device, 1u, &ctx->in_flight[i], VK_TRUE, UINT64_MAX);
                    ctx->slot_busy[i] = 0;
                }
            }
            rome_rhi_flush_deferred(ctx, 1);
        }
    }
    uint64_t retire = ctx->frame_epoch + (ctx->frame_in_progress ? 1u : 0u);
    RomeDeferredItem *slot = &ctx->deferred[ctx->deferred_count++];
    slot->retire_epoch = retire;
    slot->kind = kind;
    slot->vk_handle = vk_handle;
    slot->mapped = mapped;
}

// ============================================================================
// Generic Buffers (Static + Per-Frame Persistent ReBAR Streaming)
// ============================================================================

static VkBufferUsageFlags map_buffer_usage(uint32_t flags) {
    VkBufferUsageFlags u = 0u;
    if (flags & ROME_BUF_VERTEX)  u |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (flags & ROME_BUF_INDEX)   u |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    if (flags & ROME_BUF_STORAGE) u |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (u == 0u) u = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    return u;
}

static void free_buffer_slot_immediate(RomeGfxContext *ctx, RomeBufferSlot *slot) {
    if (!slot->alive) return;
    uint32_t copies = (slot->usage_flags & ROME_BUF_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    for (uint32_t i = 0; i < copies; ++i) {
        if (slot->mapped[i] != NULL && slot->mems[i] != VK_NULL_HANDLE) {
            vkUnmapMemory(ctx->device, slot->mems[i]);
            slot->mapped[i] = NULL;
        }
        if (slot->bufs[i] != VK_NULL_HANDLE) {
            vkDestroyBuffer(ctx->device, slot->bufs[i], NULL);
            slot->bufs[i] = VK_NULL_HANDLE;
        }
        if (slot->mems[i] != VK_NULL_HANDLE) {
            vkFreeMemory(ctx->device, slot->mems[i], NULL);
            slot->mems[i] = VK_NULL_HANDLE;
        }
    }
    memset(slot, 0, sizeof(*slot));
}

static void defer_buffer_slot(RomeGfxContext *ctx, RomeBufferSlot *slot) {
    if (!slot->alive) return;
    uint32_t copies = (slot->usage_flags & ROME_BUF_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    for (uint32_t i = 0; i < copies; ++i) {
        if (slot->bufs[i] != VK_NULL_HANDLE) {
            rome_rhi_enqueue_deferred(ctx, ROME_DEF_BUFFER, (uint64_t)(uintptr_t)slot->bufs[i], NULL);
        }
        if (slot->mems[i] != VK_NULL_HANDLE) {
            rome_rhi_enqueue_deferred(ctx, ROME_DEF_MEMORY, (uint64_t)(uintptr_t)slot->mems[i], slot->mapped[i]);
        }
    }
    memset(slot, 0, sizeof(*slot));
}

uint32_t rome_gfx_create_buffer(uint64_t handle, uint64_t byte_size, uint32_t usage_flags) {
    if (handle == 0 || byte_size == 0u) return 0u;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;

    uint32_t idx = ROME_MAX_BUFFERS;
    for (uint32_t i = 0; i < ROME_MAX_BUFFERS; ++i) {
        if (!ctx->buffers[i].alive) {
            idx = i;
            break;
        }
    }
    if (idx >= ROME_MAX_BUFFERS) return 0u;

    RomeBufferSlot *slot = &ctx->buffers[idx];
    memset(slot, 0, sizeof(*slot));
    slot->alive = 1;
    slot->usage_flags = usage_flags;
    slot->byte_size = byte_size;

    uint32_t copies = (usage_flags & ROME_BUF_PER_FRAME) ? ROME_MAX_FRAMES_IN_FLIGHT : 1u;
    int is_static = ((usage_flags & ROME_BUF_STATIC) != 0u) && ((usage_flags & ROME_BUF_PER_FRAME) == 0u);
    int want_bda = (usage_flags & (ROME_BUF_STORAGE | ROME_BUF_DEVICE_ADDRESS)) != 0u;
    VkBufferUsageFlags vk_usage = map_buffer_usage(usage_flags);
    if (want_bda) {
        vk_usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }
    if (is_static) {
        vk_usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    }

    for (uint32_t i = 0; i < copies; ++i) {
        VkBufferCreateInfo bci;
        memset(&bci, 0, sizeof(bci));
        bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bci.size = (VkDeviceSize)byte_size;
        bci.usage = vk_usage;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        if (vkCreateBuffer(ctx->device, &bci, NULL, &slot->bufs[i]) != VK_SUCCESS) {
            free_buffer_slot_immediate(ctx, slot);
            return 0u;
        }

        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(ctx->device, slot->bufs[i], &mr);

        int mt = -1;
        if (is_static) {
            // Pure DEVICE_LOCAL VRAM: never consumes limited host-visible ReBAR aperture
            // and never silently falls back to system RAM over PCIe.
            mt = rome_vk_find_memory_type(
                ctx->phys_device,
                mr.memoryTypeBits,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
            );
        } else {
            // Prefer ReBAR (DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT) for zero-copy streaming.
            mt = rome_vk_find_memory_type(
                ctx->phys_device,
                mr.memoryTypeBits,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
            );
            if (mt >= 0) {
                slot->is_rebar = 1;
            } else {
                mt = rome_vk_find_memory_type(
                    ctx->phys_device,
                    mr.memoryTypeBits,
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                );
            }
        }
        if (mt < 0) {
            free_buffer_slot_immediate(ctx, slot);
            return 0u;
        }

        VkMemoryAllocateFlagsInfo afi;
        memset(&afi, 0, sizeof(afi));
        afi.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
        afi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;

        VkMemoryAllocateInfo mai;
        memset(&mai, 0, sizeof(mai));
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.pNext = want_bda ? &afi : NULL;
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = (uint32_t)mt;
        if (vkAllocateMemory(ctx->device, &mai, NULL, &slot->mems[i]) != VK_SUCCESS ||
            vkBindBufferMemory(ctx->device, slot->bufs[i], slot->mems[i], 0u) != VK_SUCCESS) {
            free_buffer_slot_immediate(ctx, slot);
            return 0u;
        }
        if (!is_static) {
            if (vkMapMemory(ctx->device, slot->mems[i], 0u, (VkDeviceSize)byte_size, 0u, &slot->mapped[i]) != VK_SUCCESS) {
                free_buffer_slot_immediate(ctx, slot);
                return 0u;
            }
        }
        if (want_bda) {
            VkBufferDeviceAddressInfo bdai;
            memset(&bdai, 0, sizeof(bdai));
            bdai.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
            bdai.buffer = slot->bufs[i];
            slot->addrs[i] = vkGetBufferDeviceAddress(ctx->device, &bdai);
            slot->has_bda = 1;
        }
    }

    return idx + 1u;
}

uint64_t rome_gfx_get_buffer_address(uint64_t handle, uint32_t buf_id) {
    if (handle == 0 || buf_id == 0u || buf_id > ROME_MAX_BUFFERS) return 0u;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    RomeBufferSlot *slot = &ctx->buffers[buf_id - 1u];
    if (!slot->alive || !slot->has_bda) return 0u;
    uint32_t copy_idx = (slot->usage_flags & ROME_BUF_PER_FRAME) ? ctx->current_frame : 0u;
    return (uint64_t)slot->addrs[copy_idx];
}

static int32_t upload_static_buffer_staged(
    RomeGfxContext *ctx,
    VkBuffer dst_buf,
    uint64_t offset,
    const void *data,
    uint64_t byte_len
) {
    if (ctx->pass_in_progress) return -4;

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
        return -5;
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
        return -5;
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
        return -5;
    }
    memcpy(mapped, data, (size_t)byte_len);
    vkUnmapMemory(ctx->device, staging_mem);

    VkCommandBuffer cb = ctx->upload_cmd;
    vkResetCommandBuffer(cb, 0u);
    VkCommandBufferBeginInfo bi;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    int32_t rc = -6;
    if (vkBeginCommandBuffer(cb, &bi) == VK_SUCCESS) {
        VkBufferCopy region;
        region.srcOffset = 0u;
        region.dstOffset = (VkDeviceSize)offset;
        region.size = (VkDeviceSize)byte_len;
        vkCmdCopyBuffer(cb, staging_buf, dst_buf, 1u, &region);
        if (vkEndCommandBuffer(cb) == VK_SUCCESS) {
            VkSubmitInfo sub;
            memset(&sub, 0, sizeof(sub));
            sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            sub.commandBufferCount = 1u;
            sub.pCommandBuffers = &cb;
            if (vkResetFences(ctx->device, 1u, &ctx->upload_fence) == VK_SUCCESS &&
                vkQueueSubmit(ctx->graphics_queue, 1u, &sub, ctx->upload_fence) == VK_SUCCESS &&
                vkWaitForFences(ctx->device, 1u, &ctx->upload_fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS) {
                rc = 0;
            }
        }
    }

    vkDestroyBuffer(ctx->device, staging_buf, NULL);
    vkFreeMemory(ctx->device, staging_mem, NULL);
    return rc;
}

int32_t rome_gfx_upload_buffer_raw(
    uint64_t handle,
    uint32_t buf_id,
    uint64_t offset,
    const void *data,
    uint64_t byte_len
) {
    if (handle == 0 || buf_id == 0u || buf_id > ROME_MAX_BUFFERS) return -1;
    if (byte_len == 0u) return 0;
    if (data == NULL) return -1;

    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    RomeBufferSlot *slot = &ctx->buffers[buf_id - 1u];
    if (!slot->alive) return -1;
    if (offset > slot->byte_size || byte_len > slot->byte_size - offset) return -2;

    uint32_t copy_idx = 0u;
    if (slot->usage_flags & ROME_BUF_PER_FRAME) {
        copy_idx = ctx->current_frame;
        if (!ctx->frame_in_progress) {
            if (vkWaitForFences(ctx->device, 1u, &ctx->in_flight[copy_idx], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
                return -3;
            }
            ctx->slot_busy[copy_idx] = 0;
        }
    } else if (slot->usage_flags & ROME_BUF_STATIC) {
        return upload_static_buffer_staged(ctx, slot->bufs[0], offset, data, byte_len);
    }
    if (slot->mapped[copy_idx] == NULL) return -1;
    memcpy((uint8_t *)slot->mapped[copy_idx] + offset, data, (size_t)byte_len);
    return 0;
}

void rome_gfx_destroy_buffer(uint64_t handle, uint32_t buf_id) {
    if (handle == 0 || buf_id == 0u || buf_id > ROME_MAX_BUFFERS) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    RomeBufferSlot *slot = &ctx->buffers[buf_id - 1u];
    if (!slot->alive || ctx->device == VK_NULL_HANDLE) return;
    defer_buffer_slot(ctx, slot);
}

// ============================================================================
// Generic Vulkan 1.3 Dynamic-Rendering Pipelines (Full Blood Control!)
// ============================================================================

static VkFormat map_attr_format(uint32_t fmt) {
    switch (fmt) {
        case ROME_FMT_F32:   return VK_FORMAT_R32_SFLOAT;
        case ROME_FMT_VEC2:  return VK_FORMAT_R32G32_SFLOAT;
        case ROME_FMT_VEC3:  return VK_FORMAT_R32G32B32_SFLOAT;
        case ROME_FMT_VEC4:  return VK_FORMAT_R32G32B32A32_SFLOAT;
        case ROME_FMT_U32:   return VK_FORMAT_R32_UINT;
        case ROME_FMT_RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
        default:             return VK_FORMAT_R32_SFLOAT;
    }
}

static VkPrimitiveTopology map_topology(uint32_t topo) {
    switch (topo) {
        case ROME_TOPO_LINES:      return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case ROME_TOPO_LINE_STRIP: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
        case ROME_TOPO_POINTS:     return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
        default:                   return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}

static VkCullModeFlags map_cull(uint32_t cull) {
    switch (cull) {
        case ROME_CULL_BACK:  return VK_CULL_MODE_BACK_BIT;
        case ROME_CULL_FRONT: return VK_CULL_MODE_FRONT_BIT;
        default:              return VK_CULL_MODE_NONE;
    }
}

static VkCompareOp map_depth_compare(uint32_t cmp) {
    switch (cmp) {
        case ROME_DEPTH_CMP_NEVER:            return VK_COMPARE_OP_NEVER;
        case ROME_DEPTH_CMP_LESS:             return VK_COMPARE_OP_LESS;
        case ROME_DEPTH_CMP_EQUAL:            return VK_COMPARE_OP_EQUAL;
        case ROME_DEPTH_CMP_LESS_OR_EQUAL:    return VK_COMPARE_OP_LESS_OR_EQUAL;
        case ROME_DEPTH_CMP_GREATER:          return VK_COMPARE_OP_GREATER;
        case ROME_DEPTH_CMP_NOT_EQUAL:        return VK_COMPARE_OP_NOT_EQUAL;
        case ROME_DEPTH_CMP_GREATER_OR_EQUAL: return VK_COMPARE_OP_GREATER_OR_EQUAL;
        case ROME_DEPTH_CMP_ALWAYS:           return VK_COMPARE_OP_ALWAYS;
        default:                              return VK_COMPARE_OP_GREATER_OR_EQUAL;
    }
}

static VkPolygonMode map_polygon_mode(const RomeGfxContext *ctx, uint32_t pm) {
    if (!ctx->supports_non_solid_fill) return VK_POLYGON_MODE_FILL;
    switch (pm) {
        case ROME_POLY_LINE:  return VK_POLYGON_MODE_LINE;
        case ROME_POLY_POINT: return VK_POLYGON_MODE_POINT;
        default:              return VK_POLYGON_MODE_FILL;
    }
}

static void free_pipeline_slot_immediate(RomeGfxContext *ctx, RomePipelineSlot *slot) {
    if (!slot->alive) return;
    if (slot->pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(ctx->device, slot->pipeline, NULL);
    }
    memset(slot, 0, sizeof(*slot));
}

static void defer_pipeline_slot(RomeGfxContext *ctx, RomePipelineSlot *slot) {
    if (!slot->alive) return;
    if (slot->pipeline != VK_NULL_HANDLE) {
        rome_rhi_enqueue_deferred(ctx, ROME_DEF_PIPELINE, (uint64_t)(uintptr_t)slot->pipeline, NULL);
    }
    memset(slot, 0, sizeof(*slot));
}

uint32_t rome_gfx_create_pipeline(
    uint64_t handle,
    const uint8_t *vert_spv,
    size_t vert_spv_len,
    const uint8_t *frag_spv,
    size_t frag_spv_len,
    const RomeVertexBinding *bindings,
    size_t binding_count,
    const RomeVertexAttr *attrs,
    size_t attr_count,
    const RomePipelineConfig *config
) {
    if (handle == 0 || !vert_spv || !frag_spv || !config) return 0u;
    if (vert_spv_len == 0 || (vert_spv_len & 3u) != 0 ||
        frag_spv_len == 0 || (frag_spv_len & 3u) != 0) {
        return 0u;
    }
    if (binding_count > ROME_MAX_VERTEX_BINDINGS || attr_count > ROME_MAX_VERTEX_ATTRS) {
        return 0u;
    }

    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->global_pipeline_layout == VK_NULL_HANDLE) return 0u;

    uint32_t rci_color_count = 0u;
    VkFormat rci_color_formats[ROME_MAX_COLOR_ATTACHMENTS];
    memset(rci_color_formats, 0, sizeof(rci_color_formats));
    if (config->color_count == 0xFFu) {
        rci_color_count = 0u;
    } else if (config->color_count == 0u) {
        rci_color_count = 1u;
        rci_color_formats[0] = ctx->active_color_format;
    } else if (config->color_count <= ROME_MAX_COLOR_ATTACHMENTS) {
        rci_color_count = config->color_count;
        for (uint32_t i = 0; i < rci_color_count; ++i) {
            uint32_t f = config->color_formats[i];
            if (f == ROME_PASS_FMT_SURFACE) {
                rci_color_formats[i] = ctx->active_color_format;
            } else if (f >= 1u && (f - 1u) < ROME_TEX_FMT_D32_SFLOAT) {
                rci_color_formats[i] = rome_vk_map_tex_format(f - 1u);
            } else {
                return 0u;
            }
        }
    } else {
        return 0u;
    }

    VkFormat rci_depth_format = VK_FORMAT_UNDEFINED;
    if (config->depth_format == ROME_PASS_FMT_SURFACE) {
        rci_depth_format = ctx->depth_format;
    } else if (config->depth_format == ROME_PASS_FMT_NONE) {
        rci_depth_format = VK_FORMAT_UNDEFINED;
    } else if ((config->depth_format - 1u) <= ROME_TEX_FMT_D32_SFLOAT) {
        rci_depth_format = rome_vk_map_tex_format(config->depth_format - 1u);
    } else {
        return 0u;
    }

    uint32_t idx = ROME_MAX_PIPELINES;
    for (uint32_t i = 0; i < ROME_MAX_PIPELINES; ++i) {
        if (!ctx->pipelines[i].alive) {
            idx = i;
            break;
        }
    }
    if (idx >= ROME_MAX_PIPELINES) return 0u;

    uint32_t *v_words = (uint32_t *)malloc(vert_spv_len);
    uint32_t *f_words = (uint32_t *)malloc(frag_spv_len);
    if (!v_words || !f_words) {
        free(v_words);
        free(f_words);
        return 0u;
    }
    memcpy(v_words, vert_spv, vert_spv_len);
    memcpy(f_words, frag_spv, frag_spv_len);

    VkShaderModule vert_mod = VK_NULL_HANDLE;
    VkShaderModule frag_mod = VK_NULL_HANDLE;

    VkShaderModuleCreateInfo smci;
    memset(&smci, 0, sizeof(smci));
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = vert_spv_len;
    smci.pCode = v_words;
    VkResult rv = vkCreateShaderModule(ctx->device, &smci, NULL, &vert_mod);

    smci.codeSize = frag_spv_len;
    smci.pCode = f_words;
    VkResult rf = (rv == VK_SUCCESS) ? vkCreateShaderModule(ctx->device, &smci, NULL, &frag_mod) : rv;

    free(v_words);
    free(f_words);
    if (rv != VK_SUCCESS || rf != VK_SUCCESS) {
        if (vert_mod != VK_NULL_HANDLE) vkDestroyShaderModule(ctx->device, vert_mod, NULL);
        if (frag_mod != VK_NULL_HANDLE) vkDestroyShaderModule(ctx->device, frag_mod, NULL);
        return 0u;
    }

    RomePipelineSlot *slot = &ctx->pipelines[idx];
    memset(slot, 0, sizeof(*slot));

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

    VkVertexInputBindingDescription vk_binds[ROME_MAX_VERTEX_BINDINGS];
    for (size_t i = 0; i < binding_count; ++i) {
        vk_binds[i].binding = bindings[i].binding;
        vk_binds[i].stride = bindings[i].stride;
        vk_binds[i].inputRate = (bindings[i].input_rate == ROME_RATE_INSTANCE)
            ? VK_VERTEX_INPUT_RATE_INSTANCE
            : VK_VERTEX_INPUT_RATE_VERTEX;
    }

    VkVertexInputAttributeDescription vk_attrs[ROME_MAX_VERTEX_ATTRS];
    for (size_t i = 0; i < attr_count; ++i) {
        vk_attrs[i].location = attrs[i].location;
        vk_attrs[i].binding = attrs[i].binding;
        vk_attrs[i].format = map_attr_format(attrs[i].format);
        vk_attrs[i].offset = attrs[i].offset;
    }

    VkPipelineVertexInputStateCreateInfo vi;
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = (uint32_t)binding_count;
    vi.pVertexBindingDescriptions = binding_count > 0 ? vk_binds : NULL;
    vi.vertexAttributeDescriptionCount = (uint32_t)attr_count;
    vi.pVertexAttributeDescriptions = attr_count > 0 ? vk_attrs : NULL;

    VkPipelineInputAssemblyStateCreateInfo ia;
    memset(&ia, 0, sizeof(ia));
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = map_topology(config->topology);

    VkPipelineViewportStateCreateInfo vp;
    memset(&vp, 0, sizeof(vp));
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1u;
    vp.scissorCount = 1u;

    VkPipelineRasterizationStateCreateInfo rs;
    memset(&rs, 0, sizeof(rs));
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = map_polygon_mode(ctx, config->polygon_mode);
    rs.cullMode = map_cull(config->cull_mode);
    rs.frontFace = (config->front_face == ROME_FRONT_FACE_CW)
        ? VK_FRONT_FACE_CLOCKWISE
        : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof(ms));
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds;
    memset(&ds, 0, sizeof(ds));
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    int use_depth = (rci_depth_format != VK_FORMAT_UNDEFINED) &&
                    (config->depth_test != 0u || config->depth_write != 0u);
    ds.depthTestEnable = (use_depth && config->depth_test != 0u) ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = (use_depth && config->depth_write != 0u) ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = map_depth_compare(config->depth_compare);

    VkPipelineColorBlendAttachmentState cbas[ROME_MAX_COLOR_ATTACHMENTS];
    memset(cbas, 0, sizeof(cbas));
    for (uint32_t i = 0; i < rci_color_count; ++i) {
        cbas[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                 VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (config->blend_mode == ROME_BLEND_ALPHA) {
            cbas[i].blendEnable = VK_TRUE;
            cbas[i].srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbas[i].dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbas[i].colorBlendOp = VK_BLEND_OP_ADD;
            cbas[i].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbas[i].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbas[i].alphaBlendOp = VK_BLEND_OP_ADD;
        } else if (config->blend_mode == ROME_BLEND_ADD) {
            cbas[i].blendEnable = VK_TRUE;
            cbas[i].srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbas[i].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cbas[i].colorBlendOp = VK_BLEND_OP_ADD;
            cbas[i].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbas[i].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbas[i].alphaBlendOp = VK_BLEND_OP_ADD;
        }
    }

    VkPipelineColorBlendStateCreateInfo cb;
    memset(&cb, 0, sizeof(cb));
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = rci_color_count;
    cb.pAttachments = rci_color_count > 0u ? cbas : NULL;

    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn;
    memset(&dyn, 0, sizeof(dyn));
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2u;
    dyn.pDynamicStates = dyn_states;

    VkPipelineRenderingCreateInfo rci;
    memset(&rci, 0, sizeof(rci));
    rci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rci.colorAttachmentCount = rci_color_count;
    rci.pColorAttachmentFormats = rci_color_count > 0u ? rci_color_formats : NULL;
    rci.depthAttachmentFormat = rci_depth_format;

    VkGraphicsPipelineCreateInfo gpci;
    memset(&gpci, 0, sizeof(gpci));
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext = &rci;
    gpci.stageCount = 2u;
    gpci.pStages = stages;
    gpci.pVertexInputState = &vi;
    gpci.pInputAssemblyState = &ia;
    gpci.pViewportState = &vp;
    gpci.pRasterizationState = &rs;
    gpci.pMultisampleState = &ms;
    gpci.pDepthStencilState = &ds;
    gpci.pColorBlendState = &cb;
    gpci.pDynamicState = &dyn;
    gpci.layout = ctx->global_pipeline_layout;
    gpci.renderPass = VK_NULL_HANDLE;

    VkResult pr = vkCreateGraphicsPipelines(ctx->device, VK_NULL_HANDLE, 1u, &gpci, NULL, &slot->pipeline);
    vkDestroyShaderModule(ctx->device, vert_mod, NULL);
    vkDestroyShaderModule(ctx->device, frag_mod, NULL);

    if (pr != VK_SUCCESS) {
        memset(slot, 0, sizeof(*slot));
        return 0u;
    }

    slot->alive = 1;
    return idx + 1u;
}

void rome_gfx_destroy_pipeline(uint64_t handle, uint32_t pipe_id) {
    if (handle == 0 || pipe_id == 0u || pipe_id > ROME_MAX_PIPELINES) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    RomePipelineSlot *slot = &ctx->pipelines[pipe_id - 1u];
    if (!slot->alive || ctx->device == VK_NULL_HANDLE) return;
    defer_pipeline_slot(ctx, slot);
}

void rome_rhi_destroy_all_resources(RomeGfxContext *ctx) {
    if (!ctx || ctx->device == VK_NULL_HANDLE) return;
    rome_rhi_flush_deferred(ctx, 1);
    for (uint32_t i = 0; i < ROME_MAX_PIPELINES; ++i) {
        free_pipeline_slot_immediate(ctx, &ctx->pipelines[i]);
    }
    for (uint32_t i = 0; i < ROME_MAX_BUFFERS; ++i) {
        free_buffer_slot_immediate(ctx, &ctx->buffers[i]);
    }
    rome_vk_destroy_all_textures_and_samplers(ctx);
}

// ============================================================================
// Unified Frame / Dynamic Rendering Multi-Pass / MRT / Viewport / Scissor
// ============================================================================

int32_t rome_gfx_begin_frame(uint64_t handle) {
    if (handle == 0) return -1;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (ctx->frame_in_progress) return -1;

    uint32_t fi = ctx->current_frame;
    if (!ctx->is_offscreen) {
        if (ctx->window == NULL) return -1;
        int fbw = 0, fbh = 0;
        glfwGetFramebufferSize(ctx->window, &fbw, &fbh);
        if (fbw <= 0 || fbh <= 0) return 1;
        if (ctx->framebuffer_resized || ctx->swapchain == VK_NULL_HANDLE) {
            if (!rome_vk_recreate_swapchain(ctx)) return 1;
        }
    } else if (ctx->off_images[fi] == VK_NULL_HANDLE) {
        return -1;
    }

    if (vkWaitForFences(ctx->device, 1u, &ctx->in_flight[fi], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        return -2;
    }
    ctx->slot_busy[fi] = 0;
    // Reclaim any resources whose GPU frame epoch has now safely completed.
    rome_rhi_flush_deferred(ctx, 0);

    if (!ctx->is_offscreen) {
        uint32_t image_index = 0u;
        VkResult acq = vkAcquireNextImageKHR(
            ctx->device,
            ctx->swapchain,
            UINT64_MAX,
            ctx->image_available[fi],
            VK_NULL_HANDLE,
            &image_index
        );
        if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
            rome_vk_recreate_swapchain(ctx);
            return 1;
        }
        if ((acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) || image_index >= ctx->image_count) {
            return -3;
        }
        ctx->acquired_image_index = image_index;
    }

    VkCommandBuffer cb = ctx->command_buffers[fi];
    if (vkResetCommandBuffer(cb, 0u) != VK_SUCCESS) {
        return -4;
    }

    VkCommandBufferBeginInfo bi;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) {
        return -4;
    }

    ctx->frame_in_progress = 1;
    ctx->pass_in_progress = 0;
    ctx->color_transitioned = 0;
    ctx->depth_transitioned = 0;
    ctx->bindless_bound = 0;
    ctx->pass_color_count = 0u;
    ctx->pass_depth_tex_id = 0u;
    ctx->bound_pipe_id = 0u;
    return 0;
}

static VkAttachmentLoadOp map_color_load_op(uint32_t flags) {
    if (flags & ROME_CLEAR_COLOR) return VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (flags & ROME_DONT_CARE_COLOR) return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    return VK_ATTACHMENT_LOAD_OP_LOAD;
}

static VkAttachmentLoadOp map_depth_load_op(uint32_t flags) {
    if (flags & ROME_CLEAR_DEPTH) return VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (flags & ROME_DONT_CARE_DEPTH) return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    return VK_ATTACHMENT_LOAD_OP_LOAD;
}

int32_t rome_gfx_begin_pass_desc(
    uint64_t handle,
    const RomePassDesc *desc
) {
    if (handle == 0 || desc == NULL) return -1;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->frame_in_progress || ctx->pass_in_progress) return -1;
    if (desc->color_count > ROME_MAX_COLOR_ATTACHMENTS) return -1;

    uint32_t fi = ctx->current_frame;
    uint32_t surf_w = ctx->is_offscreen ? ctx->off_width : ctx->swapchain_extent.width;
    uint32_t surf_h = ctx->is_offscreen ? ctx->off_height : ctx->swapchain_extent.height;
    int has_surface_depth = (desc->depth_target == 0u && desc->use_surface_depth != 0u && ctx->depth_images[fi] != VK_NULL_HANDLE);
    int has_depth = (desc->depth_target > 0u) || has_surface_depth;
    if (desc->color_count == 0u && !has_depth) return -1;

    // Validate all referenced textures before emitting barriers.
    for (uint32_t i = 0; i < desc->color_count; ++i) {
        uint32_t tid = desc->color_targets[i];
        if (tid > 0u) {
            if (tid > ROME_MAX_TEXTURES) return -1;
            const RomeTextureSlot *slot = &ctx->textures[tid - 1u];
            if (!slot->alive || !(slot->usage_flags & ROME_TEX_COLOR_ATTACHMENT) ||
                slot->aspect != VK_IMAGE_ASPECT_COLOR_BIT) {
                return -1;
            }
        }
    }
    if (desc->depth_target > 0u) {
        if (desc->depth_target > ROME_MAX_TEXTURES) return -1;
        const RomeTextureSlot *slot = &ctx->textures[desc->depth_target - 1u];
        if (!slot->alive || !(slot->usage_flags & ROME_TEX_DEPTH_ATTACHMENT) ||
            slot->aspect != VK_IMAGE_ASPECT_DEPTH_BIT) {
            return -1;
        }
    }

    VkCommandBuffer cb = ctx->command_buffers[fi];
    VkAttachmentLoadOp color_load = map_color_load_op(desc->load_flags);
    VkAttachmentLoadOp depth_load = map_depth_load_op(desc->load_flags);
    VkAccessFlags color_dst_access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    ctx->pass_color_count = 0u;
    ctx->pass_depth_tex_id = 0u;

    VkRenderingAttachmentInfo color_atts[ROME_MAX_COLOR_ATTACHMENTS];
    memset(color_atts, 0, sizeof(color_atts));
    uint32_t w = 0u;
    uint32_t h = 0u;

    for (uint32_t i = 0; i < desc->color_count; ++i) {
        uint32_t tid = desc->color_targets[i];
        VkImageView view = VK_NULL_HANDLE;
        if (tid == 0u) {
            VkImage surf_img = ctx->is_offscreen ? ctx->off_images[fi] : ctx->images[ctx->acquired_image_index];
            view = ctx->is_offscreen ? ctx->off_image_views[fi] : ctx->image_views[ctx->acquired_image_index];
            if (!ctx->color_transitioned) {
                rome_vk_transition_image(
                    cb,
                    surf_img,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    0u,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    color_dst_access
                );
                ctx->color_transitioned = 1;
            } else {
                rome_vk_transition_image(
                    cb,
                    surf_img,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    color_dst_access
                );
            }
            if (i == 0u) {
                w = surf_w;
                h = surf_h;
            }
        } else {
            RomeTextureSlot *slot = &ctx->textures[tid - 1u];
            uint32_t c = (slot->usage_flags & ROME_TEX_PER_FRAME) ? fi : 0u;
            rome_vk_transition_tex_slot(
                cb,
                slot,
                c,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                color_dst_access
            );
            view = slot->views[c];
            ctx->pass_color_tex_ids[ctx->pass_color_count++] = tid;
            if (i == 0u) {
                w = slot->width;
                h = slot->height;
            }
        }

        color_atts[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        color_atts[i].imageView = view;
        color_atts[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color_atts[i].loadOp = color_load;
        color_atts[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color_atts[i].clearValue.color.float32[0] = desc->clear_r;
        color_atts[i].clearValue.color.float32[1] = desc->clear_g;
        color_atts[i].clearValue.color.float32[2] = desc->clear_b;
        color_atts[i].clearValue.color.float32[3] = desc->clear_a;
    }

    VkRenderingAttachmentInfo depth_att;
    memset(&depth_att, 0, sizeof(depth_att));
    if (has_depth) {
        VkPipelineStageFlags d_stages =
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        VkAccessFlags d_access =
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkImageView depth_view = VK_NULL_HANDLE;
        if (desc->depth_target > 0u) {
            RomeTextureSlot *slot = &ctx->textures[desc->depth_target - 1u];
            uint32_t c = (slot->usage_flags & ROME_TEX_PER_FRAME) ? fi : 0u;
            rome_vk_transition_tex_slot(
                cb,
                slot,
                c,
                VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                d_stages,
                d_access
            );
            depth_view = slot->views[c];
            ctx->pass_depth_tex_id = desc->depth_target;
            if (desc->color_count == 0u) {
                w = slot->width;
                h = slot->height;
            }
        } else {
            VkImage depth_img = ctx->depth_images[fi];
            depth_view = ctx->depth_views[fi];
            if (!ctx->depth_transitioned) {
                rome_vk_transition_image(
                    cb,
                    depth_img,
                    VK_IMAGE_ASPECT_DEPTH_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    d_stages,
                    0u,
                    d_stages,
                    d_access
                );
                ctx->depth_transitioned = 1;
            } else {
                rome_vk_transition_image(
                    cb,
                    depth_img,
                    VK_IMAGE_ASPECT_DEPTH_BIT,
                    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    d_stages,
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    d_stages,
                    d_access
                );
            }
            if (desc->color_count == 0u) {
                w = surf_w;
                h = surf_h;
            }
        }
        depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depth_att.imageView = depth_view;
        depth_att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth_att.loadOp = depth_load;
        depth_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth_att.clearValue.depthStencil.depth = desc->clear_depth;
    }

    VkRenderingInfo ri;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.offset.x = 0;
    ri.renderArea.offset.y = 0;
    ri.renderArea.extent.width = w;
    ri.renderArea.extent.height = h;
    ri.layerCount = 1u;
    ri.colorAttachmentCount = desc->color_count;
    ri.pColorAttachments = desc->color_count > 0u ? color_atts : NULL;
    ri.pDepthAttachment = has_depth ? &depth_att : NULL;

    vkCmdBeginRendering(cb, &ri);

    // Default full-target positive viewport & scissor (overrideable via set_viewport/set_scissor).
    VkViewport vp;
    vp.x = 0.0f;
    vp.y = 0.0f;
    vp.width = (float)w;
    vp.height = (float)h;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0u, 1u, &vp);

    VkRect2D sc;
    sc.offset.x = 0;
    sc.offset.y = 0;
    sc.extent.width = w;
    sc.extent.height = h;
    vkCmdSetScissor(cb, 0u, 1u, &sc);

    ctx->pass_in_progress = 1;
    ctx->bindless_bound = 0;
    ctx->bound_pipe_id = 0u;
    return 0;
}

int32_t rome_gfx_begin_pass(
    uint64_t handle,
    float clear_r,
    float clear_g,
    float clear_b,
    float clear_a,
    float clear_depth,
    uint32_t clear_flags
) {
    RomePassDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.color_count = 1u;
    desc.color_targets[0] = 0u;
    desc.depth_target = 0u;
    desc.use_surface_depth = 1u;
    desc.clear_r = clear_r;
    desc.clear_g = clear_g;
    desc.clear_b = clear_b;
    desc.clear_a = clear_a;
    desc.clear_depth = clear_depth;
    desc.load_flags = clear_flags;
    return rome_gfx_begin_pass_desc(handle, &desc);
}

void rome_gfx_set_viewport(
    uint64_t handle,
    float x,
    float y,
    float width,
    float height,
    float min_depth,
    float max_depth
) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    VkViewport vp;
    vp.x = x;
    vp.y = y;
    vp.width = width;
    vp.height = height;
    vp.minDepth = min_depth;
    vp.maxDepth = max_depth;
    vkCmdSetViewport(ctx->command_buffers[ctx->current_frame], 0u, 1u, &vp);
}

void rome_gfx_set_scissor(
    uint64_t handle,
    int32_t x,
    int32_t y,
    uint32_t width,
    uint32_t height
) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    VkRect2D sc;
    sc.offset.x = x;
    sc.offset.y = y;
    sc.extent.width = width;
    sc.extent.height = height;
    vkCmdSetScissor(ctx->command_buffers[ctx->current_frame], 0u, 1u, &sc);
}

void rome_gfx_bind_pipeline(uint64_t handle, uint32_t pipe_id) {
    if (handle == 0 || pipe_id == 0u || pipe_id > ROME_MAX_PIPELINES) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    RomePipelineSlot *slot = &ctx->pipelines[pipe_id - 1u];
    if (!slot->alive || slot->pipeline == VK_NULL_HANDLE) return;

    VkCommandBuffer cb = ctx->command_buffers[ctx->current_frame];
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, slot->pipeline);
    if (!ctx->bindless_bound && ctx->global_pipeline_layout != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(
            cb,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            ctx->global_pipeline_layout,
            0u,
            1u,
            &ctx->bindless_sets[ctx->current_frame],
            0u,
            NULL
        );
        ctx->bindless_bound = 1;
    }
    ctx->bound_pipe_id = pipe_id;
}

void rome_gfx_push_constants_raw(
    uint64_t handle,
    uint32_t offset,
    const void *data,
    uint32_t byte_len
) {
    if (handle == 0 || data == NULL || byte_len == 0u) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress || ctx->global_pipeline_layout == VK_NULL_HANDLE) return;
    if (offset > ROME_MAX_PUSH_BYTES || byte_len > ROME_MAX_PUSH_BYTES - offset) return;

    vkCmdPushConstants(
        ctx->command_buffers[ctx->current_frame],
        ctx->global_pipeline_layout,
        ROME_GLOBAL_PUSH_STAGES,
        offset,
        byte_len,
        data
    );
}

void rome_gfx_bind_vertex_buffer(
    uint64_t handle,
    uint32_t slot_idx,
    uint32_t buf_id,
    uint64_t offset
) {
    if (handle == 0 || buf_id == 0u || buf_id > ROME_MAX_BUFFERS) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    RomeBufferSlot *slot = &ctx->buffers[buf_id - 1u];
    if (!slot->alive) return;

    uint32_t copy_idx = (slot->usage_flags & ROME_BUF_PER_FRAME) ? ctx->current_frame : 0u;
    VkDeviceSize off = (VkDeviceSize)offset;
    vkCmdBindVertexBuffers(ctx->command_buffers[ctx->current_frame], slot_idx, 1u, &slot->bufs[copy_idx], &off);
}

void rome_gfx_bind_index_buffer(
    uint64_t handle,
    uint32_t buf_id,
    uint64_t offset,
    uint32_t index_type
) {
    if (handle == 0 || buf_id == 0u || buf_id > ROME_MAX_BUFFERS) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    RomeBufferSlot *slot = &ctx->buffers[buf_id - 1u];
    if (!slot->alive) return;

    uint32_t copy_idx = (slot->usage_flags & ROME_BUF_PER_FRAME) ? ctx->current_frame : 0u;
    VkIndexType vk_it = (index_type == ROME_INDEX_U16) ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
    vkCmdBindIndexBuffer(ctx->command_buffers[ctx->current_frame], slot->bufs[copy_idx], (VkDeviceSize)offset, vk_it);
}

void rome_gfx_draw(
    uint64_t handle,
    uint32_t vertex_count,
    uint32_t instance_count,
    uint32_t first_vertex,
    uint32_t first_instance
) {
    if (handle == 0 || vertex_count == 0u || instance_count == 0u) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress || ctx->bound_pipe_id == 0u) return;
    vkCmdDraw(ctx->command_buffers[ctx->current_frame], vertex_count, instance_count, first_vertex, first_instance);
}

void rome_gfx_draw_indexed(
    uint64_t handle,
    uint32_t index_count,
    uint32_t instance_count,
    uint32_t first_index,
    int32_t vertex_offset,
    uint32_t first_instance
) {
    if (handle == 0 || index_count == 0u || instance_count == 0u) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress || ctx->bound_pipe_id == 0u) return;
    vkCmdDrawIndexed(
        ctx->command_buffers[ctx->current_frame],
        index_count,
        instance_count,
        first_index,
        vertex_offset,
        first_instance
    );
}

static void end_active_pass(RomeGfxContext *ctx, VkCommandBuffer cb) {
    vkCmdEndRendering(cb);
    uint32_t fi = ctx->current_frame;
    VkPipelineStageFlags shader_stages =
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
        VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    for (uint32_t i = 0; i < ctx->pass_color_count; ++i) {
        uint32_t tid = ctx->pass_color_tex_ids[i];
        if (tid > 0u && tid <= ROME_MAX_TEXTURES) {
            RomeTextureSlot *slot = &ctx->textures[tid - 1u];
            if (slot->alive && (slot->usage_flags & ROME_TEX_SAMPLED)) {
                uint32_t c = (slot->usage_flags & ROME_TEX_PER_FRAME) ? fi : 0u;
                rome_vk_transition_tex_slot(
                    cb,
                    slot,
                    c,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    shader_stages,
                    VK_ACCESS_SHADER_READ_BIT
                );
            }
        }
    }
    if (ctx->pass_depth_tex_id > 0u && ctx->pass_depth_tex_id <= ROME_MAX_TEXTURES) {
        RomeTextureSlot *slot = &ctx->textures[ctx->pass_depth_tex_id - 1u];
        if (slot->alive && (slot->usage_flags & ROME_TEX_SAMPLED)) {
            uint32_t c = (slot->usage_flags & ROME_TEX_PER_FRAME) ? fi : 0u;
            rome_vk_transition_tex_slot(
                cb,
                slot,
                c,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                shader_stages,
                VK_ACCESS_SHADER_READ_BIT
            );
        }
    }
    ctx->pass_color_count = 0u;
    ctx->pass_depth_tex_id = 0u;
    ctx->pass_in_progress = 0;
    ctx->bindless_bound = 0;
    ctx->bound_pipe_id = 0u;
}

void rome_gfx_end_pass(uint64_t handle) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->pass_in_progress) return;
    end_active_pass(ctx, ctx->command_buffers[ctx->current_frame]);
}

int32_t rome_gfx_end_frame(uint64_t handle, uint8_t *out_rgba, size_t out_rgba_len) {
    if (handle == 0) return -1;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;
    if (!ctx->frame_in_progress) return -1;

    uint32_t fi = ctx->current_frame;
    VkCommandBuffer cb = ctx->command_buffers[fi];
    if (ctx->pass_in_progress) {
        end_active_pass(ctx, cb);
    }

    int want_readback = ctx->is_offscreen &&
                        out_rgba != NULL &&
                        ctx->readback_size > 0u &&
                        (VkDeviceSize)out_rgba_len >= ctx->readback_size;

    uint64_t next_epoch = ctx->frame_epoch + 1u;

    if (ctx->is_offscreen) {
        VkImageLayout old_lay = ctx->color_transitioned
            ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
            : VK_IMAGE_LAYOUT_UNDEFINED;
        VkAccessFlags src_acc = ctx->color_transitioned ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : 0u;
        if (want_readback) {
            rome_vk_transition_image(
                cb,
                ctx->off_images[fi],
                VK_IMAGE_ASPECT_COLOR_BIT,
                old_lay,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                src_acc,
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_TRANSFER_READ_BIT
            );

            VkBufferImageCopy region;
            memset(&region, 0, sizeof(region));
            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.layerCount = 1u;
            region.imageExtent.width = ctx->off_width;
            region.imageExtent.height = ctx->off_height;
            region.imageExtent.depth = 1u;
            vkCmdCopyImageToBuffer(
                cb,
                ctx->off_images[fi],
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
            ctx->frame_in_progress = 0;
            return -5;
        }

        VkSubmitInfo sub;
        memset(&sub, 0, sizeof(sub));
        sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        sub.commandBufferCount = 1u;
        sub.pCommandBuffers = &cb;

        if (vkResetFences(ctx->device, 1u, &ctx->in_flight[fi]) != VK_SUCCESS ||
            vkQueueSubmit(ctx->graphics_queue, 1u, &sub, ctx->in_flight[fi]) != VK_SUCCESS) {
            ctx->frame_in_progress = 0;
            return -6;
        }
        ctx->frame_epoch = next_epoch;
        ctx->slot_epoch[fi] = next_epoch;
        ctx->slot_busy[fi] = 1;

        if (want_readback) {
            if (vkWaitForFences(ctx->device, 1u, &ctx->in_flight[fi], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
                ctx->frame_in_progress = 0;
                return -7;
            }
            ctx->slot_busy[fi] = 0;
            memcpy(out_rgba, ctx->readback_mapped, (size_t)ctx->readback_size);
            rome_rhi_flush_deferred(ctx, 0);
        }
    } else {
        uint32_t img_idx = ctx->acquired_image_index;
        VkImageLayout old_lay = ctx->color_transitioned
            ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
            : VK_IMAGE_LAYOUT_UNDEFINED;
        VkAccessFlags src_acc = ctx->color_transitioned ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : 0u;
        rome_vk_transition_image(
            cb,
            ctx->images[img_idx],
            VK_IMAGE_ASPECT_COLOR_BIT,
            old_lay,
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            src_acc,
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            0u
        );

        if (vkEndCommandBuffer(cb) != VK_SUCCESS) {
            ctx->frame_in_progress = 0;
            return -5;
        }

        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo sub;
        memset(&sub, 0, sizeof(sub));
        sub.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        sub.waitSemaphoreCount = 1u;
        sub.pWaitSemaphores = &ctx->image_available[fi];
        sub.pWaitDstStageMask = &wait_stage;
        sub.commandBufferCount = 1u;
        sub.pCommandBuffers = &cb;
        sub.signalSemaphoreCount = 1u;
        sub.pSignalSemaphores = &ctx->render_finished[img_idx];

        if (vkResetFences(ctx->device, 1u, &ctx->in_flight[fi]) != VK_SUCCESS ||
            vkQueueSubmit(ctx->graphics_queue, 1u, &sub, ctx->in_flight[fi]) != VK_SUCCESS) {
            ctx->frame_in_progress = 0;
            return -6;
        }
        ctx->frame_epoch = next_epoch;
        ctx->slot_epoch[fi] = next_epoch;
        ctx->slot_busy[fi] = 1;

        VkPresentInfoKHR pres;
        memset(&pres, 0, sizeof(pres));
        pres.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pres.waitSemaphoreCount = 1u;
        pres.pWaitSemaphores = &ctx->render_finished[img_idx];
        pres.swapchainCount = 1u;
        pres.pSwapchains = &ctx->swapchain;
        pres.pImageIndices = &img_idx;

        VkResult pr = vkQueuePresentKHR(ctx->present_queue, &pres);
        if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR || ctx->framebuffer_resized) {
            rome_vk_recreate_swapchain(ctx);
        } else if (pr != VK_SUCCESS) {
            ctx->frame_in_progress = 0;
            return -7;
        }
    }

    ctx->frame_in_progress = 0;
    ctx->current_frame = (fi + 1u) % ROME_MAX_FRAMES_IN_FLIGHT;
    return 0;
}

void rome_gfx_close(uint64_t handle) {
    if (handle == 0) return;
    RomeGfxContext *ctx = (RomeGfxContext *)(uintptr_t)handle;

    if (ctx->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(ctx->device);
        rome_rhi_destroy_all_resources(ctx);
        rome_vk_destroy_bindless_resources(ctx);

        if (ctx->is_offscreen) {
            rome_vk_destroy_offscreen_resources(ctx);
        } else {
            rome_vk_destroy_swapchain_resources(ctx);
        }

        if (ctx->upload_fence != VK_NULL_HANDLE) {
            vkDestroyFence(ctx->device, ctx->upload_fence, NULL);
        }
        for (uint32_t i = 0; i < ROME_MAX_FRAMES_IN_FLIGHT; ++i) {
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
        vkDestroyDevice(ctx->device, NULL);
    }

    if (ctx->surface != VK_NULL_HANDLE && ctx->instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(ctx->instance, ctx->surface, NULL);
    }
    if (ctx->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(ctx->instance, NULL);
    }
    if (ctx->window != NULL) {
        glfwDestroyWindow(ctx->window);
    }

    int held_glfw = ctx->glfw_ref_held;
    free(ctx);
    if (held_glfw) {
        rome_glfw_release_ref();
    }
}

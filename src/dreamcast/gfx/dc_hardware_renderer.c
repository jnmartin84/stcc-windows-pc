#include "game/hardware_renderer.h"
#include "game/images.h"
#include "game/game_error.h"
#include "game/file_bytes.h"
#include "dc_model_bank.h"
#include "dc_texture.h"
#include "vram_heap.h"
#include "game/platform.h"
#include "game/scene_lighting.h"
#include "dreamcast/platform/dc_pvr_config.h"

#include <dc/pvr.h>
#include <dc/fmath.h>
#include <dc/video.h>

#include <limits.h>
#include <math.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    OUTPUT_WIDTH = 640,
    OUTPUT_HEIGHT = 480,
    CLIPPED_VERTEX_CAPACITY = 16,
    SNAPSHOT_WIDTH = 320,
    SNAPSHOT_HEIGHT = 240,
    SNAPSHOT_TEXTURE_WIDTH = 512,
    SNAPSHOT_TEXTURE_HEIGHT = 256,
    SNAPSHOT_TEXTURE_BYTES = SNAPSHOT_TEXTURE_WIDTH * SNAPSHOT_TEXTURE_HEIGHT * 2,
    TRANSITION_MASK_WIDTH = 16,
    TRANSITION_MASK_HEIGHT = 512,
    TRANSITION_MASK_BYTES = TRANSITION_MASK_WIDTH * TRANSITION_MASK_HEIGHT * 2,
};

/* Vehicle and layered-prop packets share the same depth range.
 * Draw them 1/256 nearer in reciprocal Z so later punch-through course
 * lists cannot expose almost coplanar road triangles through wheel geometry.
 * A proportional bias remains stable as camera distance changes. */
#define MODEL_DEPTH_SCALE (1.0f + 1.0f / 256.0f)

/* The same draw description serves a bank image, sprite or cached sheet.
 * The record that owns it determines when the storage may be released. */
typedef struct PvrImage {
    pvr_ptr_t texels;
    uint32_t format;
    uint16_t width, height;
    float reciprocal_width, reciprocal_height;
    bool keyed;
} PvrImage;

typedef struct TextureCacheEntry {
    PvrImage image;
    const uint8_t *source;
    size_t source_bytes;
    int32_t pitch;
    uint16_t width, height, color_key;
    uint64_t used, scene;
} TextureCacheEntry;

enum HeaderStyle {
    HEADER_EMPTY,
    HEADER_OPAQUE,
    HEADER_CUTOUT,
    HEADER_SPRITE
};

typedef struct PersistentTexture {
    PvrImage image;
    uint32_t handle;
    bool owns_allocation;
    /* Each use has two depth modes. Reload a slot if its style changes. */
    uint8_t style[2];
    pvr_poly_hdr_t header[2];
} PersistentTexture;

typedef struct TextureRegion {
    pvr_ptr_t base;
    size_t bytes;
} TextureRegion;

/* The base color and opacity are constant across a face. Only geometry,
 * texture coordinates and fog vary at clipped vertices. */
typedef struct ClipVertex {
    float x, y, z, u, v, fog;
} ClipVertex;

typedef struct FaceColor {
    float red, green, blue;
    uint32_t alpha;
} FaceColor;

static const unsigned strip_order[4] = {1, 2, 0, 3};

static inline float reciprocal(float value) {
    float result = frsqrt(value * value);

    return value < 0.0f ? -result : result;
}

typedef struct FrameSnapshot {
    pvr_ptr_t texture;
    pvr_ptr_t mask_texture;
} FrameSnapshot;

static struct {
    StccFrameSurface surface;
    float fog_color[3], fog_start, fog_range_reciprocal;
    float x_scale, y_scale;
    float clip_bounds[4];
    bool partial_view;
    TextureCacheEntry *cache;
    PersistentTexture *persistent;
    TextureRegion model_region;
    FrameSnapshot snapshot;
    uint64_t usage;
    uint64_t scene_serial;
    unsigned cache_count;
    unsigned cache_capacity;
    bool pending_retirements;
    unsigned persistent_count;
    unsigned persistent_capacity;
    uint32_t texture_generation;
    unsigned first_free_slot;
    float layer;
    bool active;
    bool scene_open;
    bool scene_3d;
    bool world_started;
    pvr_dr_state_t direct_state;
    size_t frame_bytes;
    size_t list_bytes[STCC_DC_PVR_LIST_COUNT];
    bool frame_saturated;
    bool list_saturated[STCC_DC_PVR_LIST_COUNT];
    pvr_poly_hdr_t list_header[STCC_DC_PVR_LIST_COUNT];
    bool list_header_valid[STCC_DC_PVR_LIST_COUNT];
    char failure[192];
} renderer;

static int fail(const char *message) {
    snprintf(renderer.failure, sizeof renderer.failure, "%s", message);
    return 0;
}

static int power_of_two(uint32_t value) {
    return value && !(value & (value - 1u));
}

/* Handles name stable metadata slots, not VRAM addresses. A generation rejects
 * stale handles after a slot is reused. Drawing is a bounded array lookup;
 * free-slot searches and table growth happen only when assets are uploaded. */
static PersistentTexture *persistent_texture(uint32_t handle) {
    const unsigned slot = (handle & 65535u) - 1u;

    if (slot >= renderer.persistent_count)
        return NULL;
    if (renderer.persistent[slot].handle != handle || !renderer.persistent[slot].image.texels)
        return NULL;
    return &renderer.persistent[slot];
}

static PvrImage
describe_image(pvr_ptr_t texels, uint16_t width, uint16_t height, uint32_t format, bool keyed) {
    return (PvrImage){
        .texels = texels,
        .format = format,
        .width = width,
        .height = height,
        .reciprocal_width = frsqrt((float)width * width),
        .reciprocal_height = frsqrt((float)height * height),
        .keyed = keyed,
    };
}

static uint32_t register_persistent_texture(pvr_ptr_t texels,
                                            uint16_t width,
                                            uint16_t height,
                                            uint32_t pvr_format,
                                            int keyed,
                                            bool owns_allocation) {
    PersistentTexture *grown;
    unsigned slot, capacity;
    uint32_t handle;

    for (slot = renderer.first_free_slot; slot < renderer.persistent_count; ++slot)
        if (!renderer.persistent[slot].image.texels)
            break;
    if (slot >= 65535u)
        return 0;
    if (slot == renderer.persistent_capacity) {
        capacity = renderer.persistent_capacity ? renderer.persistent_capacity * 2u : 32u;
        /* The cached KOS polygon headers require 32-byte alignment, which
         * realloc does not promise when growing the handle table. */
        grown = memalign(32, capacity * sizeof *grown);
        if (!grown)
            return 0;
        if (renderer.persistent_count)
            memcpy(grown, renderer.persistent, renderer.persistent_count * sizeof *grown);
        free(renderer.persistent);
        renderer.persistent = grown;
        renderer.persistent_capacity = capacity;
    }
    handle = ((++renderer.texture_generation & 65535u) << 16) | (slot + 1u);
    renderer.persistent[slot] = (PersistentTexture){
        .image = describe_image(texels, width, height, pvr_format, keyed),
        .handle = handle,
        .owns_allocation = owns_allocation,
    };
    if (slot == renderer.persistent_count)
        ++renderer.persistent_count;
    renderer.first_free_slot = slot + 1;
    return handle;
}

static bool valid_surface(const StccFrameSurface *surface) {
    if (!surface || surface->bits != 16 || surface->width <= 0 || surface->height <= 0 ||
        surface->pitch <= 0)
        return false;

    uint64_t row = (uint64_t)surface->width * 2;
    uint64_t extent = (uint64_t)(surface->height - 1) * surface->pitch + row;
    return row <= (unsigned)surface->pitch && extent <= surface->bytes;
}

static void release_cache_entry(TextureCacheEntry *entry) {
    if (entry->image.texels)
        stcc_dc_vram_free(entry->image.texels);
    memset(entry, 0, sizeof *entry);
}

static bool cache_entry_in_scene(const TextureCacheEntry *entry) {
    return renderer.scene_open && entry->scene == renderer.scene_serial;
}

static size_t cache_texture_bytes(void) {
    size_t bytes = 0;
    unsigned i;

    for (i = 0; i < renderer.cache_count; ++i)
        if (renderer.cache[i].image.texels)
            bytes += (size_t)renderer.cache[i].image.width * renderer.cache[i].image.height * 2u;
    return bytes;
}

static size_t persistent_texture_bytes(void) {
    /* Individual allocations are always 16-bit RGB565 or ARGB1555.
     * All paletted images live in the one prepacked model region. */
    size_t bytes = renderer.model_region.bytes;
    for (unsigned i = 0; i < renderer.persistent_count; ++i) {
        const PersistentTexture *texture = &renderer.persistent[i];
        if (texture->owns_allocation)
            bytes += (size_t)texture->image.width * texture->image.height * 2u;
    }
    return bytes;
}

static size_t snapshot_texture_bytes(void) {
    return (renderer.snapshot.texture ? SNAPSHOT_TEXTURE_BYTES : 0u) +
           (renderer.snapshot.mask_texture ? TRANSITION_MASK_BYTES : 0u);
}

static void texture_allocation_failure(size_t requested) {
    snprintf(
        renderer.failure,
        sizeof renderer.failure,
        "PowerVR allocation failed: request=%zu available=%zu largest=%zu persistent=%zu cache=%zu "
        "snapshot=%zu",
        requested,
        stcc_dc_vram_available(),
        stcc_dc_vram_largest(),
        persistent_texture_bytes(),
        cache_texture_bytes(),
        snapshot_texture_bytes());
}

static int grow_cache(void) {
    unsigned previous = renderer.cache_capacity;
    unsigned capacity;
    TextureCacheEntry *cache;

    if (previous > UINT_MAX / 2u)
        return 0;
    capacity = previous ? previous * 2u : 32u;
    if ((size_t)capacity > SIZE_MAX / sizeof *cache)
        return 0;
    cache = (TextureCacheEntry *)realloc(renderer.cache, capacity * sizeof *cache);
    if (!cache)
        return 0;
    memset(cache + previous, 0, (capacity - previous) * sizeof *cache);
    renderer.cache = cache;
    renderer.cache_capacity = capacity;
    return 1;
}

static TextureCacheEntry *cache_slot(void) {
    TextureCacheEntry *oldest = NULL;
    unsigned i;

    for (i = 0; i < renderer.cache_count; ++i) {
        if (!renderer.cache[i].image.texels)
            return &renderer.cache[i];
        if (!cache_entry_in_scene(&renderer.cache[i]) &&
            (!oldest || renderer.cache[i].used < oldest->used))
            oldest = &renderer.cache[i];
    }
    if (oldest) {
        if (pvr_wait_render_done() < 0) {
            fail("PowerVR cached texture did not become idle");
            return NULL;
        }
        release_cache_entry(oldest);
        return oldest;
    }
    /* Every live record belongs to this in-flight scene. Keep one record per
     * deferred upload until PowerVR has consumed it; VRAM allocation remains
     * the real residency limit. The metadata array grows only to the peak
     * number of simultaneous uploads and stale slots are reused above. */
    if (renderer.cache_count == renderer.cache_capacity && !grow_cache()) {
        fail("PowerVR texture cache metadata allocation failed");
        return NULL;
    }
    return &renderer.cache[renderer.cache_count++];
}

/* Model images share a region. Preserve each texture's offset when the
 * heap moves the region, and invalidate headers which held its old address. */
static bool move_reference(pvr_ptr_t *address, TextureRegion old, pvr_ptr_t destination) {
    uintptr_t offset = (uintptr_t)*address - (uintptr_t)old.base;
    if (offset >= old.bytes)
        return false;
    *address = (pvr_ptr_t)((uintptr_t)destination + offset);
    return true;
}

/* Compaction moves downward within the 64-bit texture aperture. Use aligned
 * 32-bit accesses because the PVR does not support byte writes. */
static void relocate_texture_block(void *destination, void *source, size_t bytes) {
    volatile uint32_t *out = destination;
    const volatile uint32_t *in = source;
    for (size_t word = 0; word < bytes / sizeof *out; ++word)
        out[word] = in[word];

    TextureRegion old = {source, bytes};
    for (unsigned i = 0; i < renderer.persistent_count; ++i) {
        PersistentTexture *texture = &renderer.persistent[i];
        if (move_reference(&texture->image.texels, old, destination))
            memset(texture->style, 0, sizeof texture->style);
    }
    for (unsigned i = 0; i < renderer.cache_count; ++i)
        move_reference(&renderer.cache[i].image.texels, old, destination);

    move_reference(&renderer.model_region.base, old, destination);
    move_reference(&renderer.snapshot.texture, old, destination);
    move_reference(&renderer.snapshot.mask_texture, old, destination);
}

static int compact_texture_heap(void) {
    /* Submitted TA records contain physical addresses. Never relocate them
     * while a scene is being assembled or while the previous scene renders. */
    if (renderer.scene_open)
        return 0;
    if (pvr_wait_render_done() < 0)
        return fail("PowerVR texture compaction did not become idle");
    stcc_dc_vram_compact(relocate_texture_block);
    memset(renderer.list_header_valid, 0, sizeof renderer.list_header_valid);
    return 1;
}

static pvr_ptr_t allocate_texture(size_t bytes) {
    pvr_ptr_t result = stcc_dc_vram_alloc(bytes);
    if (result)
        return result;

    /* If free space is fragmented, try compaction before evicting any
     * cached images. No submitted command may reference relocated texels. */
    if (!renderer.scene_open && stcc_dc_vram_dirty() && bytes <= stcc_dc_vram_available()) {
        if (!compact_texture_heap())
            return NULL;
        result = stcc_dc_vram_alloc(bytes);
        if (result)
            return result;
    }

    /* Retire all eligible uploads together, then retry once. No repeated
     * failed KOS allocations and no per-frame eviction of live textures. */
    bool retired = false;
    for (unsigned i = 0; i < renderer.cache_count; ++i) {
        TextureCacheEntry *entry = &renderer.cache[i];

        if (!entry->image.texels || cache_entry_in_scene(entry))
            continue;
        if (!retired) {
            if (pvr_wait_render_done() < 0) {
                fail("PowerVR texture retirement did not become idle");
                return NULL;
            }
            retired = true;
        }
        release_cache_entry(entry);
    }
    if (retired)
        result = stcc_dc_vram_alloc(bytes);
    if (retired && !result && !renderer.scene_open && stcc_dc_vram_dirty() &&
        bytes <= stcc_dc_vram_available()) {
        if (!compact_texture_heap())
            return NULL;
        result = stcc_dc_vram_alloc(bytes);
    }
    if (!result)
        texture_allocation_failure(bytes);
    return result;
}

void *stcc_dc_allocate_dialog_texture(size_t bytes) {
    pvr_ptr_t texture = allocate_texture(bytes);
    if (texture)
        stcc_dc_vram_pin(texture);
    return texture;
}

/* Dreamcast uses RGB565 throughout. A color key selects ARGB1555 for
 * cutouts. Padding, row strides and transparency are handled at upload. */
static pvr_ptr_t upload_rgb565(const StccHardwareTexture *source,
                               unsigned width,
                               unsigned height,
                               bool keyed,
                               uint16_t color_key) {
    if (!source->pixels || source->width <= 0 || source->height <= 0 ||
        width < (unsigned)source->width || height < (unsigned)source->height ||
        source->pitch < source->width * 2 ||
        (uint64_t)(source->height - 1) * source->pitch + source->width * 2u > source->bytes) {
        fail("Invalid Dreamcast RGB565 image or pitch");
        return NULL;
    }

    const size_t bytes = (size_t)width * height * 2;
    pvr_ptr_t texels = allocate_texture(bytes);
    if (!texels)
        return NULL;

    const uint8_t *pixels = source->pixels;
    uint16_t *staging = NULL;
    if (keyed || width != (unsigned)source->width || height != (unsigned)source->height ||
        source->pitch != source->width * 2) {
        staging = memalign(32, bytes);
        if (!staging) {
            stcc_dc_vram_free(texels);
            fail("Cannot stage padded PowerVR image");
            return NULL;
        }

        memset(staging, 0, bytes);
        for (int y = 0; y < source->height; ++y) {
            const uint8_t *row = pixels + (size_t)y * source->pitch;
            uint16_t *out = staging + (size_t)y * width;
            if (!keyed) {
                memcpy(out, row, source->width * 2u);
                continue;
            }
            for (int x = 0; x < source->width; ++x) {
                uint16_t pixel = stcc_read_le16(row + x * 2);
                out[x] = pixel == color_key ? 0 : stcc_dc_opaque1555(pixel);
            }
        }
        pixels = (const uint8_t *)staging;
    }
    pvr_txr_load_ex(pixels, texels, width, height, PVR_TXRLOAD_16BPP);
    free(staging);
    return texels;
}

static uint32_t texture_format(bool keyed) {
    return (keyed ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED;
}

/* Menu meshes and scaled images can still point at a source sheet. A live
 * immutable sheet is identified by its address, shape, pitch and color key.
 * Clearing the source marks an in-flight upload for release after rendering. */
static const PvrImage *resolve_image(const StccHardwareTexture *source) {
    bool keyed = source->keyed;
    uint16_t color_key = source->color_key;
    if (source->handle) {
        PersistentTexture *texture = persistent_texture(source->handle);
        if (!texture) {
            fail("PowerVR texture handle is not resident");
            return NULL;
        }
        return &texture->image;
    }

    if (source->pixels) {
        for (unsigned i = 0; i < renderer.cache_count; ++i) {
            TextureCacheEntry *entry = &renderer.cache[i];
            if (entry->source == source->pixels && entry->source_bytes == source->bytes &&
                entry->width == source->width && entry->height == source->height &&
                entry->pitch == source->pitch && entry->image.keyed == keyed &&
                entry->color_key == color_key) {
                entry->used = ++renderer.usage;
                entry->scene = renderer.scene_serial;
                return &entry->image;
            }
        }
    }

    uint16_t width = stcc_dc_texture_size(source->width);
    uint16_t height = stcc_dc_texture_size(source->height);
    TextureCacheEntry *entry = cache_slot();
    if (!entry)
        return NULL;
    pvr_ptr_t texels = upload_rgb565(source, width, height, keyed, color_key);
    if (!texels)
        return NULL;
    *entry = (TextureCacheEntry){
        .image = describe_image(texels, width, height, texture_format(keyed), keyed),
        .source = source->pixels,
        .source_bytes = source->bytes,
        .width = source->width,
        .height = source->height,
        .pitch = source->pitch,
        .color_key = color_key,
        .used = ++renderer.usage,
        .scene = renderer.scene_serial,
    };
    return &entry->image;
}

static int ensure_scene(void) {
    if (renderer.scene_open)
        return 1;

    if (pvr_wait_ready() < 0)
        return fail("PowerVR did not become ready for a scene");

    pvr_scene_begin();
    if (pvr_list_begin(PVR_LIST_OP_POLY) < 0)
        return fail("PowerVR scene begin failed");
    renderer.scene_open = true;
    if (++renderer.scene_serial == 0)
        ++renderer.scene_serial;
    renderer.scene_3d = false;
    renderer.world_started = false;
    renderer.layer = 0.0f;
    renderer.frame_bytes = 0;
    renderer.frame_saturated = false;
    memset(renderer.list_bytes, 0, sizeof renderer.list_bytes);
    memset(renderer.list_saturated, 0, sizeof renderer.list_saturated);
    memset(renderer.list_header_valid, 0, sizeof renderer.list_header_valid);
    pvr_dr_init(&renderer.direct_state);
    return 1;
}

static float screen_depth(void) {
    if (renderer.scene_3d || !renderer.world_started)
        return 0.00000001f + renderer.layer * 0.0000000001f;
    return 1000.0f + renderer.layer * 0.0001f;
}

static int submission_fits(pvr_list_t list, size_t bytes) {
    size_t list_capacity = SIZE_MAX;
    const size_t frame_capacity =
        STCC_DC_FRAME_VERTEX_BYTES - STCC_DC_ENABLED_LIST_COUNT * STCC_DC_DMA_LIST_FINISH_BYTES;

    if ((list != PVR_LIST_OP_POLY && list != PVR_LIST_PT_POLY && list != PVR_LIST_TR_POLY) ||
        !bytes || (bytes & 31u)) {
        fail("PowerVR primitive submission is invalid");
        return -1;
    }
    if (renderer.frame_saturated || renderer.list_saturated[list])
        return 0;
    if (list == PVR_LIST_PT_POLY)
        list_capacity = STCC_DC_PUNCH_THROUGH_BUFFER_BYTES / 2u - STCC_DC_DMA_LIST_FINISH_BYTES;
    else if (list == PVR_LIST_TR_POLY)
        list_capacity = STCC_DC_TRANSLUCENT_BUFFER_BYTES / 2u - STCC_DC_DMA_LIST_FINISH_BYTES;
    if (renderer.list_bytes[list] > list_capacity ||
        bytes > list_capacity - renderer.list_bytes[list]) {
        renderer.list_saturated[list] = true;
        return 0;
    }
    if (renderer.frame_bytes > frame_capacity || bytes > frame_capacity - renderer.frame_bytes) {
        renderer.frame_saturated = true;
        return 0;
    }
    return 1;
}

static void write_header(pvr_poly_hdr_t *destination, const pvr_poly_hdr_t *source) {
    volatile uint32_t *out = (volatile uint32_t *)destination;
    const uint32_t *in = (const uint32_t *)source;

    /* Keep this as eight explicit stores. For the direct path destination is
     * a write-only store-queue mapping; a structure assignment may become a
     * generic memcpy that is both slower and invalid for a write-only target. */
    out[0] = in[0];
    out[1] = in[1];
    out[2] = in[2];
    out[3] = in[3];
    out[4] = in[4];
    out[5] = in[5];
    out[6] = in[6];
    out[7] = in[7];
}

static inline uint32_t color_byte(float value) {
    return value <= 0.0f ? 0u : value >= 255.0f ? 255u : (uint32_t)(int32_t)(value + 0.5f);
}

static inline uint32_t pack_rgb(float red, float green, float blue) {
    return (color_byte(red) << 16) | (color_byte(green) << 8) | color_byte(blue);
}

static inline FaceColor rgb565(uint16_t color) {
    return (FaceColor){((color >> 11) & 31u) * (255.0f / 31.0f),
                       ((color >> 5) & 63u) * (255.0f / 63.0f),
                       (color & 31u) * (255.0f / 31.0f),
                       0xff000000u};
}

typedef enum {
    BLEND_NONE,
    BLEND_ALPHA,
    BLEND_ADDITIVE
} TextureBlend;

typedef struct TextureStyle {
    bool filtered, depth_write, depth_test;
    TextureBlend blend;
} TextureStyle;

/* Header misses are infrequent. Keep the KOS polygon context off the
 * stack of every resident quad, including under link-time optimization. */
static __attribute__((noinline)) void compile_texture_header(pvr_poly_hdr_t *header,
                                                             pvr_list_t list,
                                                             const PvrImage *image,
                                                             TextureStyle style) {
    pvr_poly_cxt_t context;
    pvr_poly_cxt_txr(&context,
                     list,
                     image->format,
                     image->width,
                     image->height,
                     image->texels,
                     style.filtered ? PVR_FILTER_BILINEAR : PVR_FILTER_NEAREST);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.specular = PVR_SPECULAR_ENABLE;
    context.gen.fog_type = PVR_FOG_DISABLE;
    context.txr.env = PVR_TXRENV_MODULATEALPHA;
    context.txr.uv_clamp = PVR_UVCLAMP_UV;
    context.depth.comparison = style.depth_test ? PVR_DEPTHCMP_GEQUAL : PVR_DEPTHCMP_ALWAYS;
    context.depth.write = style.depth_write ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
    if (style.blend != BLEND_NONE) {
        context.blend.src = PVR_BLEND_SRCALPHA;
        context.blend.dst = style.blend == BLEND_ADDITIVE ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA;
    }
    pvr_poly_compile(header, &context);
}

/* Admit the entire primitive before obtaining the DMA tail or writing the
 * first store queue. A saturated list discards whole strips for this frame.
 * All inputs are packed in strip order with the end flag on the last vertex. */
static int emit_strip(pvr_list_t list,
                      const pvr_poly_hdr_t *header,
                      const pvr_vertex_t *vertices,
                      unsigned count) {
    if ((unsigned)list >= STCC_DC_PVR_LIST_COUNT || (count != 3 && count != 4))
        return fail("Invalid PowerVR triangle strip");

    bool needs_header = !renderer.list_header_valid[list] ||
                        memcmp(&renderer.list_header[list], header, sizeof *header);
    size_t bytes = (needs_header ? sizeof *header : 0) + count * sizeof *vertices;
    int fits = submission_fits(list, bytes);
    if (fits <= 0)
        return fits == 0;

    if (list == PVR_LIST_OP_POLY) {
        if (needs_header) {
            void *out = pvr_dr_target(renderer.direct_state);
            write_header(out, header);
            pvr_dr_commit(out);
        }

        /* Keep writes explicit on the write-only store queue. */
        for (unsigned i = 0; i < count; ++i) {
            pvr_vertex_t *out = pvr_dr_target(renderer.direct_state);
            const pvr_vertex_t *in = &vertices[i];
            out->flags = in->flags;
            out->x = in->x;
            out->y = in->y;
            out->z = in->z;
            out->u = in->u;
            out->v = in->v;
            out->argb = in->argb;
            out->oargb = in->oargb;
            pvr_dr_commit(out);
        }
    } else {
        uint8_t *out = pvr_vertbuf_tail(list);
        if (!out)
            return fail("PowerVR vertex buffer tail is unavailable");

        if (needs_header) {
            write_header((pvr_poly_hdr_t *)out, header);
            out += sizeof *header;
        }
        memcpy(out, vertices, count * sizeof *vertices);
        pvr_vertbuf_written(list, bytes);
    }

    renderer.list_bytes[list] += bytes;
    renderer.frame_bytes += bytes;
    if (needs_header) {
        renderer.list_header[list] = *header;
        renderer.list_header_valid[list] = true;
    }
    return 1;
}

static inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

/* In screen space the PVR interpolates reciprocal depth and UV times that
 * depth. Divide back to get the unweighted UV for each new corner. */
static ClipVertex interpolate_clipped(const ClipVertex *a, const ClipVertex *b, float t) {
    ClipVertex out;
    out.x = lerp(a->x, b->x, t);
    out.y = lerp(a->y, b->y, t);
    out.z = lerp(a->z, b->z, t);
    out.fog = lerp(a->fog, b->fog, t);
    if (out.z != 0.0f) {
        float inverse = reciprocal(out.z);
        out.u = lerp(a->u * a->z, b->u * b->z, t) * inverse;
        out.v = lerp(a->v * a->z, b->v * b->z, t) * inverse;
    } else {
        out.u = lerp(a->u, b->u, t);
        out.v = lerp(a->v, b->v, t);
    }
    return out;
}

static bool inside(const ClipVertex *vertex, unsigned edge, float boundary) {
    switch (edge) {
    case 0:
        return vertex->x >= boundary;
    case 1:
        return vertex->x <= boundary;
    case 2:
        return vertex->y >= boundary;
    default:
        return vertex->y <= boundary;
    }
}

static float
intersection_amount(const ClipVertex *a, const ClipVertex *b, unsigned edge, float boundary) {
    float first = edge < 2 ? a->x : a->y;
    float second = edge < 2 ? b->x : b->y;
    return second == first ? 0.0f : (boundary - first) * reciprocal(second - first);
}

static uint32_t clip_polygon(ClipVertex vertices[2][CLIPPED_VERTEX_CAPACITY],
                             uint32_t count,
                             const float bounds[4]) {
    unsigned edge;
    int source = 0;
    for (edge = 0; edge < 4 && count; ++edge) {
        ClipVertex *input = vertices[source];
        ClipVertex *output = vertices[source ^ 1];
        uint32_t output_count = 0;
        uint32_t i;
        for (i = 0; i < count; ++i) {
            const ClipVertex *a = &input[i];
            const ClipVertex *b = &input[i + 1 == count ? 0 : i + 1];
            bool a_inside = inside(a, edge, bounds[edge]);
            bool b_inside = inside(b, edge, bounds[edge]);
            if (a_inside && output_count < CLIPPED_VERTEX_CAPACITY)
                output[output_count++] = *a;
            if (a_inside != b_inside && output_count < CLIPPED_VERTEX_CAPACITY)
                output[output_count++] =
                    interpolate_clipped(a, b, intersection_amount(a, b, edge, bounds[edge]));
        }
        count = output_count;
        source ^= 1;
    }
    /* Four edges put a nonempty polygon back in the original buffer. */
    return count;
}

static uint32_t clip_polygon_if_needed(ClipVertex vertices[2][CLIPPED_VERTEX_CAPACITY],
                                       uint32_t count,
                                       const float bounds[4]) {
    unsigned outside_all = 15u;
    unsigned outside_any = 0u;
    uint32_t i;

    for (i = 0; i < count; ++i) {
        unsigned outside =
            (vertices[0][i].x < bounds[0] ? 1u : 0u) | (vertices[0][i].x > bounds[1] ? 2u : 0u) |
            (vertices[0][i].y < bounds[2] ? 4u : 0u) | (vertices[0][i].y > bounds[3] ? 8u : 0u);

        outside_any |= outside;
        outside_all &= outside;
    }
    if (!outside_any)
        return count;
    if (outside_all)
        return 0;
    return clip_polygon(vertices, count, bounds);
}

static inline void
pack_corner(pvr_vertex_t *vertex, const ClipVertex *corner, const FaceColor *color, bool last) {
    float fog = corner->fog;
    float light = 1.0f - fog;
    vertex->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    vertex->x = corner->x;
    vertex->y = corner->y;
    vertex->z = corner->z;
    vertex->u = corner->u;
    vertex->v = corner->v;
    vertex->argb =
        color->alpha | pack_rgb(color->red * light, color->green * light, color->blue * light);
    vertex->oargb = pack_rgb(
        renderer.fog_color[0] * fog, renderer.fog_color[1] * fog, renderer.fog_color[2] * fog);
}

static int emit_fan(pvr_list_t list,
                    const pvr_poly_hdr_t *header,
                    const ClipVertex *vertices,
                    unsigned count,
                    const FaceColor *color) {
    pvr_vertex_t strip[4];
    if (count == 4) {
        /* Preserve the 0-2 diagonal. */
        for (unsigned i = 0; i < 4; ++i)
            pack_corner(&strip[i], &vertices[strip_order[i]], color, i == 3);
        if (!emit_strip(list, header, strip, 4))
            return 0;
    } else {
        pack_corner(&strip[0], &vertices[0], color, false);
        pack_corner(&strip[1], &vertices[1], color, false);
        for (unsigned i = 2; i < count; ++i) {
            pack_corner(&strip[2], &vertices[i], color, true);
            if (!emit_strip(list, header, strip, 3))
                return 0;
            strip[1] = strip[2];
            strip[1].flags = PVR_CMD_VERTEX;
        }
    }
    renderer.layer += 1.0f;
    return 1;
}

static inline float fog_amount(int32_t camera_depth) {
    if (renderer.fog_range_reciprocal == 0.0f || camera_depth <= 0)
        return 0.0f;
    float distance = (float)camera_depth * (1.0f / 65536.0f);
    float fog = (distance - renderer.fog_start) * renderer.fog_range_reciprocal;
    return fminf(1.0f, fmaxf(0.0f, fog));
}

static inline ClipVertex
project_corner(const StccSceneVertex *vertex, bool depth_enabled, const PvrImage *image) {
    float depth =
        vertex->z > 0 ? STCC_NEAR_PLANE * frsqrt((float)vertex->z * vertex->z) : screen_depth();
    if (!depth_enabled && vertex->z > 0)
        depth *= MODEL_DEPTH_SCALE;

    return (ClipVertex){
        .x = vertex->x * renderer.x_scale,
        .y = vertex->y * renderer.y_scale,
        .z = depth,
        .u = image ? vertex->u * image->reciprocal_width : 0.0f,
        .v = image ? vertex->v * image->reciprocal_height : 0.0f,
        .fog = fog_amount(vertex->z),
    };
}

/* Both clipped models and indicators use this scratch space. Avoid
 * reserving it on the direct four-vertex path. */
static int draw_clipped(const StccSceneVertex vertices[4],
                        bool depth_enabled,
                        const PvrImage *image,
                        const FaceColor *color,
                        pvr_list_t list,
                        const pvr_poly_hdr_t *header) {
    ClipVertex clipped[2][CLIPPED_VERTEX_CAPACITY];
    for (unsigned i = 0; i < 4; ++i)
        clipped[0][i] = project_corner(&vertices[i], depth_enabled, image);

    unsigned count = clip_polygon_if_needed(clipped, 4, renderer.clip_bounds);
    if (count < 3)
        return 1;
    return emit_fan(list, header, clipped[0], count, color);
}

int stcc_hardware_renderer_draw_indicator(const StccSceneVertex vertices[4], uint16_t color) {
    if (!renderer.active || !renderer.scene_3d)
        return fail("Vehicle indicator requires an active scene");

    FaceColor tint = rgb565(color);
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_col(&context, PVR_LIST_OP_POLY);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.specular = PVR_SPECULAR_ENABLE;
    context.gen.fog_type = PVR_FOG_DISABLE;
    context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
    context.depth.write = PVR_DEPTHWRITE_ENABLE;
    pvr_poly_compile(&header, &context);
    return draw_clipped(vertices, false, NULL, &tint, PVR_LIST_OP_POLY, &header);
}

static const PvrImage *resolve_model_sheet(const StccModelTexture *texture) {
    unsigned pitch = texture->width * (texture->indexed ? 1u : 2u);
    const StccHardwareTexture source = {
        .pixels = texture->pixels,
        .bytes = (size_t)pitch * texture->height,
        .width = texture->width,
        .height = texture->height,
        .pitch = pitch,
        .keyed = texture->keyed,
    };
    return resolve_image(&source);
}

/* For a full-screen opaque quad the TA can clip at the screen edge.
 * A split view, mirror or reduced viewport needs its own clip rectangle. */
static bool crosses_view(const StccSceneVertex vertices[4]) {
    const float *bounds = renderer.clip_bounds;
    for (unsigned i = 0; i < 4; ++i) {
        float x = vertices[i].x * renderer.x_scale;
        float y = vertices[i].y * renderer.y_scale;
        if (x < bounds[0] || x > bounds[1] || y < bounds[2] || y > bounds[3])
            return true;
    }
    return false;
}

int stcc_hardware_renderer_draw_model_quad(const StccModelQuad *face) {
    const StccModelMaterial *material = face->material;
    const StccModelTexture *source = material->image;
    if (!renderer.active || !renderer.scene_3d || !source)
        return fail("PowerVR direct model quad is invalid");

    PersistentTexture *texture = NULL;
    if (source->handle) {
        texture = persistent_texture(source->handle);
        if (!texture)
            return fail("PowerVR direct model texture is not resident");
    }
    const PvrImage *image = texture ? &texture->image : resolve_model_sheet(source);
    if (!image)
        return 0;

    bool translucent = stcc_face_blends(material);
    bool keyed = image->keyed || source->keyed;
    pvr_list_t list = translucent ? PVR_LIST_TR_POLY : keyed ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
    const StccFaceLight *light = face->light;
    FaceColor color = {
        light ? fminf(255.0f, light->rgb[0] * 2.0f) : 255.0f,
        light ? fminf(255.0f, light->rgb[1] * 2.0f) : 255.0f,
        light ? fminf(255.0f, light->rgb[2] * 2.0f) : 255.0f,
        translucent ? 0x80000000u : 0xff000000u,
    };

    /* Opaque props write depth so later punch-through course polygons
     * cannot cover them. Store reusable headers on resident textures. */
    unsigned slot = face->depth_enabled;
    bool cache = texture && !translucent;
    enum HeaderStyle style = keyed ? HEADER_CUTOUT : HEADER_OPAQUE;
    pvr_poly_hdr_t transient;
    pvr_poly_hdr_t *header = cache ? &texture->header[slot] : &transient;
    if (!cache || texture->style[slot] != style) {
        TextureStyle model = {.filtered = true,
                              .depth_write = !translucent && !keyed,
                              .depth_test = face->depth_enabled,
                              .blend = translucent ? BLEND_ALPHA : BLEND_NONE};
        compile_texture_header(header, list, image, model);
        if (cache)
            texture->style[slot] = style;
    }

    if (!cache || (renderer.partial_view && crosses_view(face->vertices)))
        return draw_clipped(face->vertices, face->depth_enabled, image, &color, list, header);

    pvr_vertex_t quad[4];
    for (unsigned i = 0; i < 4; ++i) {
        const StccSceneVertex *source_vertex = &face->vertices[strip_order[i]];
        ClipVertex corner = project_corner(source_vertex, face->depth_enabled, image);
        pack_corner(&quad[i], &corner, &color, i == 3);
    }

    if (!emit_strip(list, header, quad, 4))
        return 0;

    renderer.layer += 1.0f;
    return 1;
}

uint32_t stcc_dc_upload_image(const StccHardwareTexture *source) {
    uint16_t width = stcc_dc_texture_size(source->width);
    uint16_t height = stcc_dc_texture_size(source->height);
    bool keyed = source->keyed;
    pvr_ptr_t texels = upload_rgb565(source, width, height, keyed, 0);
    if (!texels)
        return 0;

    uint32_t handle =
        register_persistent_texture(texels, width, height, texture_format(keyed), keyed, true);
    if (!handle) {
        stcc_dc_vram_free(texels);
        return fail("Persistent PowerVR texture registration failed");
    }
    return handle;
}

uint32_t stcc_hardware_renderer_upload_rgb565(
    const uint8_t *pixels, size_t bytes, int32_t width, int32_t height, int keyed) {
    if (width <= 0 || width > 1024)
        return fail("Invalid PowerVR texture width");
    const StccHardwareTexture image = {
        .pixels = pixels,
        .bytes = bytes,
        .width = width,
        .height = height,
        .pitch = width * 2,
        .keyed = keyed,
    };
    return stcc_dc_upload_image(&image);
}

uint32_t stcc_dc_upload_sprite(const void *pixels, size_t bytes, unsigned width, unsigned height) {
    if (!pixels || width < 8 || height < 8 || width > 1024 || height > 1024 ||
        !power_of_two(width) || !power_of_two(height) || bytes != (size_t)width * height * 2u)
        return fail("Invalid twiddled ARGB1555 sprite");

    pvr_ptr_t texels = allocate_texture(bytes);
    if (!texels)
        return 0;
    pvr_txr_load(pixels, texels, bytes);
    uint32_t handle = register_persistent_texture(
        texels, width, height, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED, true, true);
    if (!handle) {
        stcc_dc_vram_free(texels);
        return fail("PowerVR sprite registration failed");
    }
    return handle;
}

/* A submitted list can still reference the current texture addresses and
 * palette until the render completes. This is a resource boundary only. */
static void finish_texture_users(void) {
    if (renderer.scene_open && !stcc_hardware_renderer_present_scene())
        stcc_fatal(stcc_hardware_renderer_error());
    if (pvr_wait_render_done() < 0)
        stcc_fatal("PowerVR textures did not become idle");
}

void stcc_dc_set_model_palette(const uint8_t *colors, unsigned count) {
    finish_texture_users();
    pvr_set_pal_format(PVR_PAL_ARGB1555);
    for (unsigned index = 0; index < count; ++index)
        pvr_set_pal_entry(index, stcc_read_le16(colors + index * 2));
}

void stcc_dc_reserve_model_region(size_t bytes) {
    if (renderer.model_region.base || !bytes || (bytes & 31u))
        stcc_fatal("Invalid PowerVR model region request");

    pvr_ptr_t base = allocate_texture(bytes);
    if (!base)
        stcc_fatal(stcc_hardware_renderer_error());
    renderer.model_region = (TextureRegion){base, bytes};
}

uint32_t
stcc_dc_upload_model_texture(const void *pixels, const StccPackedTexture *texture, size_t offset) {
    /* Dimensions, format, palette selector and byte count were checked at
     * catalog load. The offset is relative to the movable region. */
    TextureRegion *region = &renderer.model_region;
    if (!region->base || (offset & 31u) || offset > region->bytes ||
        texture->bytes > region->bytes - offset)
        stcc_fatal("Prepared texture exceeds its PowerVR model region");

    uint32_t format;
    switch (texture->format) {
    case STCC_DC_ARGB1555:
        format = PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED;
        break;
    case STCC_DC_PAL4:
        format = PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_4BPP_PAL(texture->palette);
        break;
    case STCC_DC_PAL8:
        format = PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(texture->palette);
        break;
    default:
        stcc_fatal("Unknown model texture format");
    }

    pvr_ptr_t texels = (pvr_ptr_t)((uintptr_t)region->base + offset);
    pvr_txr_load(pixels, texels, texture->bytes);
    uint32_t handle = register_persistent_texture(
        texels, texture->width, texture->height, format, texture->keyed, false);
    if (!handle)
        stcc_fatal("PowerVR model texture registration failed");
    return handle;
}

static void forget_texture(unsigned slot) {
    renderer.persistent[slot] = (PersistentTexture){0};
    if (slot < renderer.first_free_slot)
        renderer.first_free_slot = slot;
}

void stcc_hardware_renderer_release_texture(uint32_t handle) {
    PersistentTexture *texture = persistent_texture(handle);
    if (!texture)
        return;

    /* Remove the handle before waiting. Submitted commands already contain
     * physical addresses, so the storage itself must live through that wait. */
    pvr_ptr_t owned = texture->owns_allocation ? texture->image.texels : NULL;
    forget_texture((unsigned)(texture - renderer.persistent));
    if (owned) {
        finish_texture_users();
        stcc_dc_vram_free(owned);
    }
}

void stcc_dc_release_model_region(void) {
    if (!renderer.model_region.base)
        return;
    finish_texture_users();

    /* Sprites and alternate views own their allocations independently.
     * Every non-owning record points into this one scene allocation. */
    for (unsigned i = 0; i < renderer.persistent_count; ++i) {
        PersistentTexture *texture = &renderer.persistent[i];
        if (texture->image.texels && !texture->owns_allocation)
            forget_texture(i);
    }
    stcc_dc_vram_free(renderer.model_region.base);
    renderer.model_region = (TextureRegion){0};
}

static uint16_t average_snapshot_pixels(const volatile uint16_t *source, size_t pitch) {
    uint32_t red = ((source[0] >> 11) & 31u) + ((source[1] >> 11) & 31u) +
                   ((source[pitch] >> 11) & 31u) + ((source[pitch + 1] >> 11) & 31u);
    uint32_t green = ((source[0] >> 5) & 63u) + ((source[1] >> 5) & 63u) +
                     ((source[pitch] >> 5) & 63u) + ((source[pitch + 1] >> 5) & 63u);
    uint32_t blue =
        (source[0] & 31u) + (source[1] & 31u) + (source[pitch] & 31u) + (source[pitch + 1] & 31u);

    return (uint16_t)((((red + 2u) >> 2) << 11) | (((green + 2u) >> 2) << 5) | ((blue + 2u) >> 2));
}

/* Screen-space passes share the same strip order as a 0-2 quad split.
 * The credits run at output resolution, independent of the race viewport. */
static int emit_screen_rect(pvr_list_t list,
                            const pvr_poly_hdr_t *header,
                            float x0,
                            float y0,
                            float x1,
                            float y1,
                            float z,
                            StccTexRect uv,
                            uint32_t color) {
    const pvr_vertex_t strip[4] = {
        {PVR_CMD_VERTEX, x1, y0, z, uv.right, uv.top, color, 0},
        {PVR_CMD_VERTEX, x1, y1, z, uv.right, uv.bottom, color, 0},
        {PVR_CMD_VERTEX, x0, y0, z, uv.left, uv.top, color, 0},
        {PVR_CMD_VERTEX_EOL, x0, y1, z, uv.left, uv.bottom, color, 0},
    };
    return emit_strip(list, header, strip, 4);
}

static int draw_credits_layer(bool mask) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_list_t list = mask ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
    unsigned width = mask ? TRANSITION_MASK_WIDTH : SNAPSHOT_TEXTURE_WIDTH;
    unsigned height = mask ? TRANSITION_MASK_HEIGHT : SNAPSHOT_TEXTURE_HEIGHT;
    unsigned format = mask ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565;
    pvr_ptr_t texture = mask ? renderer.snapshot.mask_texture : renderer.snapshot.texture;

    pvr_poly_cxt_txr(&context,
                     list,
                     format | PVR_TXRFMT_NONTWIDDLED,
                     width,
                     height,
                     texture,
                     mask ? PVR_FILTER_NEAREST : PVR_FILTER_BILINEAR);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.fog_type = PVR_FOG_DISABLE;
    context.txr.env = PVR_TXRENV_REPLACE;
    context.txr.uv_clamp = mask ? PVR_UVCLAMP_V : PVR_UVCLAMP_UV;
    context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
    context.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&header, &context);

    const StccTexRect uv = mask ? (StccTexRect){0,
                                                0,
                                                (float)OUTPUT_WIDTH / TRANSITION_MASK_WIDTH,
                                                (float)OUTPUT_HEIGHT / TRANSITION_MASK_HEIGHT}
                                : (StccTexRect){0,
                                                0,
                                                (float)SNAPSHOT_WIDTH / SNAPSHOT_TEXTURE_WIDTH,
                                                (float)SNAPSHOT_HEIGHT / SNAPSHOT_TEXTURE_HEIGHT};
    return emit_screen_rect(list,
                            &header,
                            0,
                            0,
                            OUTPUT_WIDTH,
                            OUTPUT_HEIGHT,
                            mask ? 0.00002f : 0.00001f,
                            uv,
                            0xffffffffu);
}

void stcc_hardware_renderer_frame_begin(void) {
    if (renderer.scene_open)
        (void)stcc_hardware_renderer_present_scene();
    pvr_set_zclip(0.0f);
    renderer.failure[0] = 0;
}

static int can_capture_frame(void) {
    return stcc_hardware_renderer_ready() && vid_mode && vid_mode->width == OUTPUT_WIDTH &&
           vid_mode->height == OUTPUT_HEIGHT && vid_mode->pm == PM_RGB565;
}

int stcc_hardware_renderer_frame_snapshot_capture(const StccFrameSurface *frame) {
    if (!can_capture_frame() || frame->bits != 16)
        return fail("PowerVR frame snapshots require native RGB565 presentation");
    if (renderer.scene_open)
        return fail("PowerVR frame snapshot capture occurred inside an open scene");

    /* Acquire both textures before opening any fade scene. Compaction can
     * still relocate the first allocation while making room for the second. */
    if (!renderer.snapshot.texture) {
        renderer.snapshot.texture = allocate_texture(SNAPSHOT_TEXTURE_BYTES);
        if (!renderer.snapshot.texture)
            return 0;
    }
    if (!renderer.snapshot.mask_texture) {
        renderer.snapshot.mask_texture = allocate_texture(TRANSITION_MASK_BYTES);
        if (!renderer.snapshot.mask_texture)
            return 0;
    }
    if (pvr_wait_render_done() < 0)
        return fail("PowerVR frame snapshot did not finish rendering");

    /* vram_s starts at the last rendered RGB565 frame. Downsample one row
     * at a time and repeat the bottom and right edges for bilinear taps.
     * The extra 16 pixels keep the store-queue transfer 32-byte aligned. */
    _Alignas(32) uint16_t row[SNAPSHOT_WIDTH + 16];
    volatile const uint16_t *front = vram_s;
    uint16_t *target = renderer.snapshot.texture;
    for (unsigned y = 0; y < SNAPSHOT_HEIGHT; ++y) {
        for (unsigned x = 0; x < SNAPSHOT_WIDTH; ++x)
            row[x] = average_snapshot_pixels(front + x * 2, OUTPUT_WIDTH);
        for (unsigned x = SNAPSHOT_WIDTH; x < SNAPSHOT_WIDTH + 16; ++x)
            row[x] = row[SNAPSHOT_WIDTH - 1];

        pvr_txr_load(row, target, sizeof row);
        front += OUTPUT_WIDTH * 2;
        target += SNAPSHOT_TEXTURE_WIDTH;
    }
    pvr_txr_load(row, target, sizeof row);
    return 1;
}

int stcc_hardware_renderer_frame_snapshot_transition(const StccFrameSurface *frame,
                                                     const uint16_t *masks) {
    if (!can_capture_frame() || frame->height != OUTPUT_HEIGHT || !masks)
        return fail("Invalid PowerVR credits transition");
    if (!renderer.snapshot.texture || !renderer.snapshot.mask_texture)
        return fail("PowerVR credits transition requires a captured frame");

    /* A fade uses one changing mask. Finish the preceding draw before
     * replacing it. The repeated strip samples only the 480 visible rows. */
    if (pvr_wait_render_done() < 0)
        return fail("PowerVR credits mask did not become idle");

    enum {
        BATCH_ROWS = 16
    };

    _Static_assert(OUTPUT_HEIGHT % BATCH_ROWS == 0, "Partial credits mask transfer");
    _Alignas(32) uint16_t strip[BATCH_ROWS][TRANSITION_MASK_WIDTH];
    uint16_t *target = renderer.snapshot.mask_texture;
    for (unsigned y = 0; y < OUTPUT_HEIGHT; y += BATCH_ROWS) {
        for (unsigned i = 0; i < BATCH_ROWS; ++i)
            for (unsigned x = 0; x < TRANSITION_MASK_WIDTH; ++x)
                strip[i][x] = masks[y + i] & (1u << x) ? UINT16_MAX : 0;

        pvr_txr_load(strip, target, sizeof strip);
        target += BATCH_ROWS * TRANSITION_MASK_WIDTH;
    }
    return ensure_scene() && draw_credits_layer(false) && draw_credits_layer(true);
}

void stcc_hardware_renderer_frame_snapshot_close(void) {
    if (!renderer.snapshot.texture && !renderer.snapshot.mask_texture)
        return;

    finish_texture_users();
    stcc_dc_vram_free(renderer.snapshot.texture);
    stcc_dc_vram_free(renderer.snapshot.mask_texture);
    renderer.snapshot = (FrameSnapshot){0};
}

int stcc_hardware_renderer_begin(const StccFrameSurface *surface) {
    if (renderer.active)
        return fail("PowerVR draw section is already active");
    if (!valid_surface(surface))
        return fail("PowerVR draw surface is invalid");
    if (!ensure_scene())
        return 0;
    renderer.surface = *surface;
    float width = surface->width, height = surface->height;
    renderer.x_scale = surface->width == OUTPUT_WIDTH ? 1.0f : OUTPUT_WIDTH * frsqrt(width * width);
    renderer.y_scale =
        surface->height == OUTPUT_HEIGHT ? 1.0f : OUTPUT_HEIGHT * frsqrt(height * height);
    renderer.clip_bounds[0] = 0;
    renderer.clip_bounds[1] = OUTPUT_WIDTH;
    renderer.clip_bounds[2] = 0;
    renderer.clip_bounds[3] = OUTPUT_HEIGHT;
    renderer.active = true;
    renderer.scene_3d = false;
    return 1;
}

int stcc_hardware_renderer_begin_scene(const StccFrameSurface *surface,
                                       const StccViewport *viewport,
                                       const StccSceneEnvironment *environment) {
    if (!stcc_hardware_renderer_begin(surface))
        return 0;
    float range = environment->fog_end - environment->fog_start;
    renderer.fog_range_reciprocal =
        environment->enabled && range > 0.0f ? frsqrt(range * range) : 0.0f;
    renderer.fog_start = environment->fog_start;
    for (unsigned i = 0; i < 3; ++i)
        renderer.fog_color[i] = environment->fog_color[i] * 255.0f;

    renderer.partial_view = viewport->left != 0 || viewport->top != 0 ||
                            viewport->right + 1 != surface->width ||
                            viewport->bottom + 1 != surface->height;
    renderer.clip_bounds[0] = viewport->left * renderer.x_scale;
    renderer.clip_bounds[1] = (viewport->right + 1) * renderer.x_scale;
    renderer.clip_bounds[2] = viewport->top * renderer.y_scale;
    renderer.clip_bounds[3] = (viewport->bottom + 1) * renderer.y_scale;
    renderer.scene_3d = true;
    renderer.world_started = true;
    return 1;
}

/* Sprites, skies, solid fills and screen masks are axis-aligned. Use
 * the same strip order, submission limits and screen depth for all four. */
static int emit_rect(
    pvr_list_t list, const pvr_poly_hdr_t *header, StccRect dst, StccTexRect uv, uint32_t color) {
    float x0 = dst.x * renderer.x_scale;
    float x1 = (dst.x + dst.width) * renderer.x_scale;
    float y0 = dst.y * renderer.y_scale;
    float y1 = (dst.y + dst.height) * renderer.y_scale;
    if (!emit_screen_rect(list, header, x0, y0, x1, y1, screen_depth(), uv, color))
        return 0;
    renderer.layer += 1.0f;
    return 1;
}

int stcc_draw_region(const StccHardwareTexture *texture, StccTexRect source, StccRect dst) {
    if (!renderer.active || !stcc_rect_fits(dst, renderer.surface.width, renderer.surface.height) ||
        !stcc_region_fits(source, texture))
        return fail("PowerVR image rectangle exceeds the source or destination");

    const PvrImage *image = resolve_image(texture);
    if (!image)
        return 0;

    /* Use the dimensions of the padded PVR texture for normalized UVs. */
    StccTexRect uv = {source.left * image->reciprocal_width,
                      source.top * image->reciprocal_height,
                      source.right * image->reciprocal_width,
                      source.bottom * image->reciprocal_height};
    pvr_list_t list = image->keyed || texture->keyed ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
    TextureStyle style = {
        .depth_write = texture->keyed || !image->keyed,
        .depth_test = texture->keyed || renderer.world_started,
    };
    pvr_poly_hdr_t header;
    compile_texture_header(&header, list, image, style);
    return emit_rect(list, &header, dst, uv, 0xffffffffu);
}

int stcc_draw_sprite(const StccSpriteTexture *sprite, StccRect src, int x, int y) {
    PersistentTexture *entry = persistent_texture(sprite->handle);
    if (!renderer.active || !entry || sprite->width != entry->image.width ||
        sprite->height != entry->image.height ||
        !stcc_rect_fits(src, sprite->width, sprite->height))
        return fail("PowerVR prepared sprite input is invalid");

    if (x < 0) {
        src.x -= x;
        src.width += x;
        x = 0;
    }
    if (y < 0) {
        src.y -= y;
        src.height += y;
        y = 0;
    }
    if (src.width > renderer.surface.width - x)
        src.width = renderer.surface.width - x;
    if (src.height > renderer.surface.height - y)
        src.height = renderer.surface.height - y;
    if (src.width <= 0 || src.height <= 0)
        return 1;

    unsigned slot = renderer.world_started;
    pvr_poly_hdr_t *header = &entry->header[slot];
    if (entry->style[slot] != HEADER_SPRITE) {
        TextureStyle style = {.depth_test = renderer.world_started};
        compile_texture_header(header, PVR_LIST_PT_POLY, &entry->image, style);
        entry->style[slot] = HEADER_SPRITE;
    }

    float u = entry->image.reciprocal_width;
    float v = entry->image.reciprocal_height;
    StccTexRect uv = {src.x * u, src.y * v, (src.x + src.width) * u, (src.y + src.height) * v};
    StccRect dst = {x, y, src.width, src.height};
    return emit_rect(PVR_LIST_PT_POLY, header, dst, uv, 0xffffffffu);
}

static int fill(StccRect rect, uint16_t color, pvr_list_t list) {
    if (!renderer.active)
        return fail("PowerVR fill requires an active frame");

    pvr_poly_cxt_t context;
    pvr_poly_cxt_col(&context, list);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.fog_type = PVR_FOG_DISABLE;
    context.depth.comparison = PVR_DEPTHCMP_GEQUAL;
    context.depth.write = list == PVR_LIST_TR_POLY ? PVR_DEPTHWRITE_DISABLE : PVR_DEPTHWRITE_ENABLE;
    if (list == PVR_LIST_TR_POLY) {
        context.blend.src = PVR_BLEND_DESTCOLOR;
        context.blend.dst = PVR_BLEND_ZERO;
    }
    pvr_poly_hdr_t header;
    pvr_poly_compile(&header, &context);

    FaceColor tint = rgb565(color);
    uint32_t argb = tint.alpha | pack_rgb(tint.red, tint.green, tint.blue);
    return emit_rect(list, &header, rect, (StccTexRect){0}, argb);
}

int stcc_fill_rect(StccRect rect, uint16_t color) {
    return fill(rect, color, renderer.scene_3d ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY);
}

int stcc_dc_fill_mask_rect(StccRect rect) {
    return fill(rect, 0, PVR_LIST_PT_POLY);
}

int stcc_hardware_renderer_mask(uint16_t bits) {
    StccRect full_screen = {0, 0, renderer.surface.width, renderer.surface.height};
    return fill(full_screen, bits, PVR_LIST_TR_POLY);
}

int stcc_hardware_renderer_end(void) {
    if (!renderer.active)
        return fail("PowerVR draw section is not active");
    renderer.active = false;
    renderer.scene_3d = false;
    return 1;
}

const char *stcc_hardware_renderer_error(void) {
    return renderer.failure[0] ? renderer.failure : NULL;
}

int stcc_hardware_renderer_present_scene(void) {

    /* A menu refresh can present the already displayed frame. */
    if (!renderer.scene_open)
        return 1;
    renderer.active = false;
    pvr_dr_finish();
    if (pvr_list_finish() < 0 || pvr_scene_finish() < 0) {
        renderer.scene_open = false;
        return fail("PowerVR scene finish failed");
    }
    renderer.scene_open = false;
    renderer.scene_3d = false;
    renderer.world_started = false;
    if (renderer.pending_retirements) {
        if (pvr_wait_render_done() < 0)
            return fail("PowerVR retired uploads did not become idle");
        for (unsigned i = 0; i < renderer.cache_count; ++i) {
            TextureCacheEntry *entry = &renderer.cache[i];
            if (entry->image.texels && !entry->source)
                release_cache_entry(entry);
        }
        renderer.pending_retirements = false;
    }
    return 1;
}

void stcc_hardware_renderer_retire_pixels(const uint8_t *pixels, size_t bytes) {
    uintptr_t begin = (uintptr_t)pixels;
    uintptr_t end = begin + bytes;
    unsigned i;
    int waited = 0;

    if (!pixels || end < begin)
        return;
    for (i = 0; i < renderer.cache_count; ++i) {
        TextureCacheEntry *entry = &renderer.cache[i];
        uintptr_t owner = (uintptr_t)entry->source;
        if (entry->image.texels && owner < end && owner + entry->source_bytes > begin) {
            if (cache_entry_in_scene(entry)) {
                renderer.pending_retirements = true;
                entry->source = NULL;
                entry->source_bytes = 0;
                continue;
            }
            if (!waited) {
                if (pvr_wait_render_done() < 0)
                    stcc_fatal("PowerVR image retirement did not become idle");
                waited = 1;
            }
            release_cache_entry(entry);
        }
    }
}

void stcc_hardware_renderer_close(void) {
    if (renderer.scene_open)
        (void)stcc_hardware_renderer_present_scene();
    (void)pvr_wait_render_done();

    /* The display releases the entire arena next. Only its tables live
     * outside VRAM. Walking and shifting the heap once per image is wasted. */
    free(renderer.cache);
    free(renderer.persistent);
    memset(&renderer, 0, sizeof renderer);
}

#include "vram_heap.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct VramBlock {
    size_t offset, bytes;
    bool pinned;
} VramBlock;

static struct {
    uint8_t *base;
    size_t bytes, used, count, capacity;
    VramBlock *blocks;
    bool dirty;
} heap;

bool stcc_dc_vram_init(void *base, size_t bytes) {
    if (heap.base || !base || ((uintptr_t)base & 31u) || !bytes || (bytes & 31u))
        return false;
    heap.base = base;
    heap.bytes = bytes;
    return true;
}

void stcc_dc_vram_close(void) {
    free(heap.blocks);
    memset(&heap, 0, sizeof heap);
}

void *stcc_dc_vram_alloc(size_t bytes) {
    size_t offset = 0, index;

    if (!heap.base || !bytes || bytes > SIZE_MAX - 31u)
        return NULL;
    bytes = (bytes + 31u) & ~(size_t)31u;
    for (index = 0; index < heap.count; ++index) {
        if (heap.blocks[index].offset - offset >= bytes)
            break;
        offset = heap.blocks[index].offset + heap.blocks[index].bytes;
    }
    if (bytes > heap.bytes - offset)
        return NULL;
    if (heap.count == heap.capacity) {
        size_t capacity = heap.capacity ? heap.capacity * 2u : 32u;
        VramBlock *blocks = realloc(heap.blocks, capacity * sizeof *blocks);

        if (!blocks)
            return NULL;
        heap.blocks = blocks;
        heap.capacity = capacity;
    }
    memmove(
        heap.blocks + index + 1u, heap.blocks + index, (heap.count - index) * sizeof *heap.blocks);
    heap.blocks[index] = (VramBlock){offset, bytes, false};
    ++heap.count;
    heap.used += bytes;
    return heap.base + offset;
}

void stcc_dc_vram_free(void *allocation) {
    size_t index;

    if (!allocation)
        return;
    for (index = 0; index < heap.count; ++index) {
        if (heap.base + heap.blocks[index].offset != allocation)
            continue;
        heap.used -= heap.blocks[index].bytes;
        memmove(heap.blocks + index,
                heap.blocks + index + 1u,
                (heap.count - index - 1u) * sizeof *heap.blocks);
        --heap.count;
        heap.dirty = heap.count && (heap.dirty || index < heap.count);
        return;
    }
}

void stcc_dc_vram_pin(void *allocation) {
    size_t index;

    for (index = 0; index < heap.count; ++index)
        if (heap.base + heap.blocks[index].offset == allocation) {
            heap.blocks[index].pinned = true;
            return;
        }
}

size_t stcc_dc_vram_available(void) {
    return heap.bytes - heap.used;
}

size_t stcc_dc_vram_largest(void) {
    size_t index, offset = 0, largest = 0;

    for (index = 0; index < heap.count; ++index) {
        size_t gap = heap.blocks[index].offset - offset;

        if (gap > largest)
            largest = gap;
        offset = heap.blocks[index].offset + heap.blocks[index].bytes;
    }
    return heap.bytes - offset > largest ? heap.bytes - offset : largest;
}

bool stcc_dc_vram_dirty(void) {
    return heap.dirty;
}

void stcc_dc_vram_compact(StccVramMove move) {
    size_t index, offset = 0;

    for (index = 0; index < heap.count; ++index) {
        VramBlock *block = &heap.blocks[index];

        if (!block->pinned && block->offset != offset) {
            move(heap.base + offset, heap.base + block->offset, block->bytes);
            block->offset = offset;
        }
        offset = block->offset + block->bytes;
    }
    heap.dirty = false;
}

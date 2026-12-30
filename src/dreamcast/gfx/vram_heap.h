#ifndef STCC_DC_VRAM_HEAP_H
#define STCC_DC_VRAM_HEAP_H

#include <stdbool.h>
#include <stddef.h>

/* Metadata stays in main RAM. All offsets and sizes are 32-byte aligned.
 * The caller must finish GPU reads before freeing or moving allocations. */
typedef void (*StccVramMove)(void *destination, void *source, size_t bytes);

bool stcc_dc_vram_init(void *base, size_t bytes);
void stcc_dc_vram_close(void);
void *stcc_dc_vram_alloc(size_t bytes);
void stcc_dc_vram_free(void *allocation);
void stcc_dc_vram_pin(void *allocation);
size_t stcc_dc_vram_available(void);
size_t stcc_dc_vram_largest(void);
bool stcc_dc_vram_dirty(void);
void stcc_dc_vram_compact(StccVramMove move);

/* A modal dialog owns a fixed texture address until it closes. */
void *stcc_dc_allocate_dialog_texture(size_t bytes);

#endif

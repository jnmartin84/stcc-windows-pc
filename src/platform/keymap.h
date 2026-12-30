#ifndef STCC_KEYMAP_H
#define STCC_KEYMAP_H

#include <stdint.h>

/* STCC.DAT key IDs combine the left and right modifiers and use the
 * US/ANSI punctuation layout. An unsupported SDL key maps to zero. */
uint32_t stcc_key_from_sdl(int32_t sdl_keycode);

#endif

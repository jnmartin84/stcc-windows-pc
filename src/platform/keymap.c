#include "keymap.h"
#include <SDL_keycode.h>

uint32_t stcc_key_from_sdl(int32_t key) {
    if (key >= SDLK_a && key <= SDLK_z)
        return (uint32_t)(key - SDLK_a + 'A');
    if (key >= SDLK_0 && key <= SDLK_9)
        return (uint32_t)key;
    if (key >= SDLK_F1 && key <= SDLK_F12)
        return 0x70u + (uint32_t)(key - SDLK_F1);
    /* SDL's F13 range is separated from F1–F12 by other scancodes. */
    if (key >= SDLK_F13 && key <= SDLK_F24)
        return 0x7cu + (uint32_t)(key - SDLK_F13);
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9)
        return 0x61u + (uint32_t)(key - SDLK_KP_1);
    switch (key) {
    case SDLK_BACKSPACE:
        return 0x08;
    case SDLK_TAB:
        return 0x09;
    case SDLK_CLEAR:
        return 0x0c;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_RETURN2:
        return 0x0d;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:
        return 0x10; /* VK_SHIFT */
    case SDLK_LCTRL:
    case SDLK_RCTRL:
        return 0x11; /* VK_CONTROL */
    case SDLK_LALT:
    case SDLK_RALT:
        return 0x12; /* VK_MENU */
    case SDLK_PAUSE:
        return 0x13;
    case SDLK_CAPSLOCK:
        return 0x14;
    case SDLK_ESCAPE:
        return 0x1b;
    case SDLK_SPACE:
        return 0x20;
    case SDLK_PAGEUP:
        return 0x21;
    case SDLK_PAGEDOWN:
        return 0x22;
    case SDLK_END:
        return 0x23;
    case SDLK_HOME:
        return 0x24;
    case SDLK_LEFT:
        return 0x25;
    case SDLK_UP:
        return 0x26;
    case SDLK_RIGHT:
        return 0x27;
    case SDLK_DOWN:
        return 0x28;
    case SDLK_PRINTSCREEN:
        return 0x2c;
    case SDLK_INSERT:
        return 0x2d;
    case SDLK_DELETE:
        return 0x2e;
    case SDLK_HELP:
        return 0x2f;
    case SDLK_LGUI:
        return 0x5b; /* VK_LWIN */
    case SDLK_RGUI:
        return 0x5c; /* VK_RWIN */
    case SDLK_APPLICATION:
        return 0x5d; /* VK_APPS */
    case SDLK_KP_0:
        return 0x60;
    case SDLK_KP_MULTIPLY:
        return 0x6a;
    case SDLK_KP_PLUS:
        return 0x6b;
    case SDLK_SEPARATOR:
        return 0x6c;
    case SDLK_KP_MINUS:
        return 0x6d;
    case SDLK_KP_PERIOD:
        return 0x6e;
    case SDLK_KP_DIVIDE:
        return 0x6f;
    case SDLK_NUMLOCKCLEAR:
        return 0x90;
    case SDLK_SCROLLLOCK:
        return 0x91;
    /* Explicit unshifted US/ANSI OEM mapping. Shifted characters and other
     * layout-dependent/exotic keycodes stay unsupported. */
    case SDLK_SEMICOLON:
        return 0xba; /* VK_OEM_1 */
    case SDLK_EQUALS:
        return 0xbb; /* VK_OEM_PLUS */
    case SDLK_COMMA:
        return 0xbc; /* VK_OEM_COMMA */
    case SDLK_MINUS:
        return 0xbd; /* VK_OEM_MINUS */
    case SDLK_PERIOD:
        return 0xbe; /* VK_OEM_PERIOD */
    case SDLK_SLASH:
        return 0xbf; /* VK_OEM_2 */
    case SDLK_BACKQUOTE:
        return 0xc0; /* VK_OEM_3 */
    case SDLK_LEFTBRACKET:
        return 0xdb; /* VK_OEM_4 */
    case SDLK_BACKSLASH:
        return 0xdc; /* VK_OEM_5 */
    case SDLK_RIGHTBRACKET:
        return 0xdd; /* VK_OEM_6 */
    case SDLK_QUOTE:
        return 0xde; /* VK_OEM_7 */
    default:
        return 0;
    }
}

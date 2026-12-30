#ifndef STCC_RENDERER_GL_H
#define STCC_RENDERER_GL_H

#include "frame_surface.h"

/* The composed frame remains in GL storage until the next draw into this buffer. */
unsigned stcc_gl_frame_texture(const StccFrameSurface *frame);

#endif

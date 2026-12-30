#ifndef STCC_GAME_INSTALLATION_H
#define STCC_GAME_INSTALLATION_H

#include <stdbool.h>
#include <stdio.h>

extern bool stcc_japanese;
const char *stcc_load_installation(void);

/* Look in a full installation first, then on disc. Caller closes the stream. */
FILE *stcc_open_installed_asset(const char *name);

#endif

#ifndef STCC_GAME_GAME_H
#define STCC_GAME_GAME_H
#include <stdint.h>
#include <stdbool.h>
void stcc_host_pump(void);
void stcc_request_quit(void);
uint64_t stcc_host_ticks(void);
int stcc_game_run(uint64_t duration_ms, bool fullscreen, const char *options);
void stcc_game_close(void);
_Noreturn void stcc_host_exit(int code);
#endif

#ifndef STCC_GAME_REPLAY_FILES_H
#define STCC_GAME_REPLAY_FILES_H

#include "replay_settings.h"
#include "configuration_file.h"

enum {
    STCC_REPLAY_INFO_BYTES = 388
};

/* Start a preview with a zeroed file. The manager owns the backing until
 * playback accepts it. On success the session takes that allocation. */
typedef struct StccReplayFile {
    StccReplayInfo info;
    uint8_t *backing;
} StccReplayFile;

void stcc_reset_replay_files(void);
void stcc_profile_replay(StccProfile *file, StccReplayInfo *info);
/* Return a diagnostic on failure, NULL on success. */
const char *stcc_read_replay(const char *path, StccReplayFile *file);
const char *stcc_accept_replay(StccReplayFile *file);
bool stcc_manage_replays(void);
void stcc_save_replay(void);

#endif

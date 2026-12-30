#ifndef STCC_GAME_SAVE_BROWSER_H
#define STCC_GAME_SAVE_BROWSER_H

#include "save_record.h"

void stcc_show_message(const char *title, const char *message);
bool stcc_confirm(const char *title, const char *message);

/* A reserved slot owns its path and the new stream. Close the stream
 * after writing and free the path even when the write fails. */
typedef struct StccSaveSlot {
    char *path;
    FILE *reserved;
} StccSaveSlot;

char *stcc_prepare_save_directory(StccSaveKind kind);
StccSaveSlot stcc_create_numbered_save(StccSaveKind kind, const char *directory);
char *stcc_import_numbered_save(StccSaveKind kind, const char *directory);

/* The caller owns the selected local filename. Import accepts files from
 * elsewhere. Export asks before replacing the user's selected destination. */
char *stcc_choose_local_save(StccSaveKind kind, const char *directory);
bool stcc_copy_save(StccSaveKind kind, const char *source, const char *destination);
void stcc_export_save(StccSaveKind kind, const char *source);

#endif

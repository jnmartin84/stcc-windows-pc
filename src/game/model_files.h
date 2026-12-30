#ifndef STCC_MODEL_FILES_H
#define STCC_MODEL_FILES_H
#include "file_path.h"
#include "model_convert.h"

/* One owned set of BIN contents can feed every frame of a lead car. */
typedef struct {
    StccFileData geometry, palette, textures;
    const StccModelLoadConfig *config;
    StccTextureDecode format;
    bool overlay;
} StccModelFiles;

/* Free the set after use, including a failed read. The config is borrowed. */
const char *stcc_read_model_files(StccModelFiles *files,
                                  const StccModelLoadConfig *config,
                                  StccTextureDecode format,
                                  bool overlay);
const char *stcc_decode_variant(StccModelResource *model, StccModelFiles *files, unsigned variant);
void stcc_free_model_files(StccModelFiles *files);
#endif

#ifndef STCC_GAME_SCENE_PLAYBACK_H
#define STCC_GAME_SCENE_PLAYBACK_H
#include "vehicle_pose.h"
#include "track_geometry.h"

void stcc_release_recording(void);
void stcc_load_garage_recording(void);
void stcc_load_attract_playback(unsigned mode);
void stcc_sample_recording(StccVehiclePose *car, unsigned track, unsigned tick);

void stcc_load_pit(const char *filename);
const StccPathPoint *stcc_pit_path(void);
void stcc_sample_pit(StccVehiclePose *car, unsigned frame);

#endif

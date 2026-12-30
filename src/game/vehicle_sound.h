#ifndef STCC_GAME_VEHICLE_SOUND_H
#define STCC_GAME_VEHICLE_SOUND_H

#include "vehicle_parameters.h"

void stcc_setup_vehicle_sound(StccVehicleParameters *parameters);
void stcc_update_tire_sounds(const struct StccVehicleBody *body, StccVehicleParameters *parameters);
void stcc_stop_tire_sounds(void);
void stcc_update_track_sound(uint32_t section);
void stcc_vehicle_engine_sound(StccVehicleParameters *parameters,
                               uint32_t rate,
                               uint32_t throttle,
                               uint32_t load);

#endif

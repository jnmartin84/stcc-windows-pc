#ifndef STCC_GAME_VEHICLE_CONTACTS_H
#define STCC_GAME_VEHICLE_CONTACTS_H

#include <stdint.h>

typedef struct StccVehicleImpact {
    uint32_t linear[3], angular[3];
} StccVehicleImpact;

void stcc_reset_vehicle_contacts(void);
void stcc_clear_race_contacts(void);
void stcc_initialize_race_contacts(void);
void stcc_update_race_contacts(void);
void stcc_setup_opponent_contacts(unsigned entity);
void stcc_disable_vehicle_contacts(uint32_t entity);
uint32_t stcc_vehicle_contact_count(uint32_t entity);
StccVehicleImpact *stcc_vehicle_impact(unsigned entity);

#endif

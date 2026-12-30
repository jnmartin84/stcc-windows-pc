#ifndef STCC_GAME_INPUT_PACKET_H
#define STCC_GAME_INPUT_PACKET_H
#include <stdint.h>
#include "controller_input.h"
/* Each eight-byte replay packet stores active-low buttons in bytes 2 and 3. */
typedef struct StccInputPacket {
    uint8_t bytes[8];
} StccInputPacket;

StccInputPacket stcc_encode_input(const StccControlSample *input);
StccControlSample stcc_decode_input(const StccInputPacket *packet);

#endif

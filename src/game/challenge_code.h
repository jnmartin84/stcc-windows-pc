#ifndef STCC_GAME_CHALLENGE_CODE_H
#define STCC_GAME_CHALLENGE_CODE_H

#include "race_records.h"

void stcc_encode_challenge(const StccRankRecord *record, unsigned mode, uint8_t text[17]);
void stcc_save_challenge(unsigned calendar_mode, const uint8_t text[17], bool date_override);

#endif

#ifndef STCC_GAME_RACE_STEP_H
#define STCC_GAME_RACE_STEP_H

/* Each single-view mode schedules its next step for the following update.
 * Paired and rival races step both drivers directly. */
typedef void (*StccRaceStep)(void);
extern StccRaceStep stcc_race_step;

void stcc_start_on_grid(StccRaceStep drive);
void stcc_start_rolling(StccRaceStep drive);
void stcc_start_qualifying(void);
void stcc_start_trial(void);
void stcc_start_single_race(void);
void stcc_start_challenge(void);

#endif

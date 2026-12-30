#include "session_control.h"
#include "course_configuration.h"
#include "player_motion.h"
#include "sound_events.h"
#include "player_input.h"
#include <string.h>

StccSessionControl stcc_session;
StccRunState stcc_run;

void stcc_session_reset(void) {
    memset(stcc_player_inputs, 0, sizeof stcc_player_inputs);
    memset(&stcc_session, 0, sizeof stcc_session);
    memset(&stcc_run, 0, sizeof stcc_run);

    stcc_player_motion = (StccPlayerMotionState){0};
    stcc_sound.tires = (StccTireLoops){0};
    stcc_schedule = (StccCourseSchedule){0};
}

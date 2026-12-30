#include "vehicle_sound.h"
#include "fixed_point.h"
#include "session_control.h"
#include "sound_events.h"
#include "track_guide.h"
#include "vehicle_body.h"
#include "game_error.h"
#include "platform/effects_audio.h"
#include "math3d.h"

void stcc_setup_vehicle_sound(StccVehicleParameters *parameters) {
    StccVehicleSound *sound = &parameters->sound;
    stcc_sound.tires = (StccTireLoops){0};
    if (stcc_session.paired_active) {
        if (parameters->entity >= 2)
            stcc_fatal("Paired sound requires one of two local players");
        bool second = parameters->entity == 1;
        sound->pitch_event = second ? STCC_SFX_P2_ENGINE_PITCH : STCC_SFX_P1_ENGINE_PITCH;
        sound->exhaust_event = second ? STCC_SFX_P2_EXHAUST : STCC_SFX_P1_EXHAUST;
        sound->drivetrain_event = 0;
        sound->skid_event = second ? STCC_SFX_P2_SKID_LOOP : STCC_SFX_P1_SKID_LOOP;
    } else {
        sound->pitch_event = STCC_SFX_ENGINE_PITCH;
        sound->exhaust_event = STCC_SFX_EXHAUST;
        sound->drivetrain_event = STCC_SFX_DRIVETRAIN;
        sound->skid_event = STCC_SFX_SKID_LOOP;
    }

    if (parameters->sound_enabled)
        stcc_start_vehicle_sounds(stcc_session.paired_active);
}

void stcc_stop_tire_sounds(void) {
    if (stcc_session.paired_active) {
        stcc_voice_stop(stcc_event_voice(STCC_SFX_P1_SKID_LOOP));
        stcc_voice_stop(stcc_event_voice(STCC_SFX_P2_SKID_LOOP));
    } else {
        stcc_voice_stop(stcc_event_voice(STCC_SFX_ROAD_NOISE));
        stcc_voice_stop(stcc_event_voice(STCC_SFX_SKID_LOOP));
    }
}

static uint32_t control_value(uint32_t fixed) {
    int32_t value = stcc_i32(stcc_sar32(fixed, 16));
    return value > 127 ? 127 : value <= 0 ? 1 : (uint32_t)value;
}

void stcc_vehicle_engine_sound(StccVehicleParameters *parameters,
                               uint32_t rate,
                               uint32_t throttle,
                               uint32_t load) {
    StccVehicleSound *sound = &parameters->sound;
    StccDriverState status = stcc_session.player_status[parameters->entity];
    if (status == STCC_DRIVER_INACTIVE)
        return;

    uint32_t speed = (uint32_t)(stcc_i32(rate) / 15000);
    uint32_t pitch = control_value(stcc_q16_mul(stcc_q16_mul(0xcb3333, speed), speed));
    uint32_t level = 127;
    uint32_t engine_load = 127;
    if (!parameters->drive.cooldown) {
        uint32_t gain = stcc_q16_mul(0x8000, throttle) + 0x7fffu;
        if (stcc_i32(gain) > 0x10000)
            gain = 0x10000;
        level = control_value(stcc_q16_mul(0x7f0000, gain));
        engine_load = control_value(stcc_q16_mul(load, 0x5ab6db));
    }

    /* Repeat targets advance by one, even at 127. Paired play has two
     * controls per engine and sends level before pitch. */
    if (pitch == sound->pitch)
        ++pitch;
    if (engine_load == sound->load)
        ++engine_load;

    if (!sound->drivetrain_event) {
        stcc_control_sound(sound->exhaust_event, level);
        stcc_control_sound(sound->pitch_event, pitch);
    } else {
        stcc_control_sound(sound->pitch_event, pitch);
        stcc_control_sound(sound->exhaust_event, level);
        stcc_control_sound(sound->drivetrain_event, engine_load);
    }

    sound->pitch = pitch;
    sound->load = engine_load;
}

/* The sector search wraps, but the volume falloff uses the absolute
 * difference of section numbers even across the finish line. */
static unsigned
audience_distance(const StccTrackAudienceSector *audience, unsigned section, int direction) {
    int sector = (int)(section / STCC_AUDIENCE_STRIDE);
    for (unsigned i = 0; i < 15; ++i) {
        if (audience[sector].flags)
            return stcc_abs32((unsigned)sector * STCC_AUDIENCE_STRIDE - section);
        sector += direction;
        if (sector == STCC_TRACK_AUDIENCE_SECTORS)
            sector = 0;
        else if (sector < 0)
            sector = STCC_TRACK_AUDIENCE_SECTORS - 1;
    }
    return 128u * STCC_AUDIENCE_STRIDE - section;
}

void stcc_update_track_sound(uint32_t section) {
    const StccTrackAudienceSector *audience = stcc_track_audience();
    if (!audience || section >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Audience sound has no course sector");

    unsigned ahead = audience_distance(audience, section, 1);
    unsigned behind = audience_distance(audience, section, -1);
    unsigned distance = ahead < behind ? ahead : behind;
    uint32_t level = 127u - stcc_q16_mul(distance, 0x26666);
    stcc_control_sound(STCC_SFX_CROWD_VOLUME, stcc_i32(level) < 0 ? 0 : level);
}

static unsigned tire_material(const StccWheelSurfaces *surfaces, uint32_t speed) {
    static const uint8_t materials[] = {2, 0, 0, 1, 1, 2, 0, 0};
    uint32_t magnitude = stcc_limit_magnitude(speed, 0x10000);
    if (stcc_i32(stcc_abs32(magnitude)) < 0x17b4)
        return 0;

    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        unsigned material = surfaces->wheel[wheel] & STCC_MATERIAL_MASK;
        if (materials[material])
            return materials[material];
    }
    return 0;
}

static uint32_t skid_volume(uint32_t wear) {
    return stcc_sar32(stcc_q16_mul(stcc_i32(wear) > 0x10000 ? 0x10000 : wear, 0x200000), 16);
}

/* The material also affects rolling resistance on the following update,
 * including for muted drivers. Keep the sampling cadence independent of sound. */
static void update_material(const StccVehicleBody *body, StccVehicleParameters *parameters) {
    if (!(stcc_run.update_count & 1u))
        return;

    StccTireLoops *loops = &stcc_sound.tires;
    if (stcc_session.player_status[parameters->entity] != STCC_DRIVER_RACING) {
        if (parameters->material && !stcc_session.paired_active)
            stcc_control_sound(STCC_SFX_ROAD_NOISE, 0);
        parameters->material = 0;
        return;
    }

    unsigned material = tire_material(&body->surfaces, body->motion.player.forward_speed);
    if (!material) {
        if (parameters->material && !stcc_session.paired_active) {
            stcc_voice_stop(stcc_event_voice(STCC_SFX_ROAD_NOISE));
            loops->road_noise = false;
        }
    } else if (!stcc_session.paired_active && parameters->control_enabled) {
        if (material != parameters->material) {
            /* The original stops this impact voice before starting road noise. */
            stcc_voice_stop(stcc_event_voice(STCC_SFX_FIRST_WALL_IMPACT));
            stcc_voice_play(stcc_event_voice(STCC_SFX_ROAD_NOISE), true);
        }
        loops->road_noise = true;
    }
    parameters->material = material;
}

void stcc_update_tire_sounds(const StccVehicleBody *body, StccVehicleParameters *parameters) {
    update_material(body, parameters);

    StccVehicleSound *sound = &parameters->sound;
    StccTireLoops *loops = &stcc_sound.tires;
    const bool paired = stcc_session.paired_active;
    const unsigned player =
        paired ? stcc_local_player_index(parameters->entity) : parameters->entity;
    const uint32_t slip = parameters->maximum_slip;

    if (stcc_session.player_status[player] != STCC_DRIVER_RACING ||
        (parameters->material && sound->skid_active) || stcc_session.motion_override) {
        stcc_voice_stop(stcc_event_voice(sound->skid_event));
        sound->skid_active = false;
        sound->skid_level = 0;
        if (paired)
            loops->paired_skid[player] = false;
        loops->skid = false;
        return;
    }

    if (stcc_i32(slip) < 0xa3d) {
        if (parameters->control_enabled) {
            stcc_voice_stop(stcc_event_voice(sound->skid_event));
            loops->skid = false;
        }
        if (sound->skid_active) {
            sound->skid_active = false;
            sound->skid_level = 0;
        }
        return;
    }

    unsigned level = skid_volume(slip);
    if (!sound->skid_active && !loops->road_noise) {
        if (paired) {
            if (!loops->paired_skid[player]) {
                loops->paired_skid[player] = true;
                stcc_voice_play(stcc_event_voice(sound->skid_event), true);
            }
        } else if (parameters->control_enabled && !loops->skid) {
            stcc_control_sound(STCC_SFX_SKID_START, level);
            stcc_voice_play(stcc_event_voice(STCC_SFX_SKID_START), false);
            stcc_voice_play(stcc_event_voice(sound->skid_event), true);
            loops->skid = true;
        }
    }

    if (level != sound->skid_level && parameters->control_enabled) {
        stcc_control_sound(sound->skid_event, level);
        sound->skid_level = level;
        sound->skid_active = true;
    }
}

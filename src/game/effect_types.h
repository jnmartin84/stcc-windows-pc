#ifndef STCC_GAME_EFFECT_TYPES_H
#define STCC_GAME_EFFECT_TYPES_H

#include "articulated.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* Each effect occupies one shared race slot and borrows its scene resources. */
typedef struct VehicleEffect {
    uint32_t position[3], velocity[3], rotation[3];
    unsigned vehicle, frame;
    int ticks, started;
} VehicleEffect;

typedef struct SurfaceEffect {
    uint32_t matrix[12];
    unsigned vehicle;
    int ticks, started;
    struct StccModelResource *resource;
    size_t header;
} SurfaceEffect;

typedef struct LeadCarMotion {
    uint32_t acceleration[3], angular_velocity[3];
    uint32_t section, phase, lateral;
    unsigned segment;
    int ticks;
    bool finished;
} LeadCarMotion;

typedef struct RecoveryCar {
    int ticks;
    uint32_t speed, phase;

    enum {
        RECOVERY_BEGIN,
        RECOVERY_ALIGN,
        RECOVERY_FOLLOW,
        RECOVERY_FINISHED
    } state;
} RecoveryCar;

typedef struct RecoveryProp {
    struct StccModelResource *model;
    StccWheelGrip grip;
    unsigned actor, ticks;
    bool returning;

    enum {
        PROP_ATTACH,
        PROP_VISIBLE,
        PROP_FINISHED
    } stage;
} RecoveryProp;

typedef struct Countdown {
    void (*step)(struct Countdown *);
    uint32_t ticks, sound, player;
} Countdown;

typedef struct Starter {
    void (*step)(struct Starter *);
    uint32_t position[3], yaw, variant, increment, frame, delay;
} Starter;

typedef enum EffectKind {
    EFFECT_PARTICLE,
    EFFECT_SURFACE,
    EFFECT_LEAD_CAR,
    EFFECT_RECOVERY,
    EFFECT_RECOVERY_PROP,
    EFFECT_COUNTDOWN,
    EFFECT_STARTER
} EffectKind;

typedef union EffectData {
    VehicleEffect particle;
    SurfaceEffect surface;
    LeadCarMotion lead;
    RecoveryCar recovery;
    RecoveryProp prop;
    Countdown countdown;
    Starter starter;
} EffectData;

EffectData *stcc_effect_add(EffectKind kind);
int stcc_particle_update(VehicleEffect *effect);
void stcc_particle_draw(VehicleEffect *effect);
int stcc_surface_update(SurfaceEffect *effect);
void stcc_surface_draw(SurfaceEffect *effect);
int stcc_lead_update(LeadCarMotion *lead);
int stcc_recovery_update(RecoveryCar *car);
int stcc_recovery_prop_update(RecoveryProp *prop);

#endif

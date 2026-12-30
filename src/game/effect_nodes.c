#include "effect_nodes.h"
#include "effect_types.h"
#include <string.h>

/* All seven kinds compete for the same 38 slots. The active list is in
 * insertion order. A released slot is the first reused on the next spawn. */
typedef struct EffectNode {
    struct EffectNode *next;
    EffectKind kind;
    EffectData data;
} EffectNode;

static EffectNode pool[38];
static EffectNode *first, *last, *free_nodes;

static void release(EffectNode *node) {
    node->next = free_nodes;
    free_nodes = node;
}

void stcc_effects_clear(void) {
    first = NULL;
    last = free_nodes = NULL;
}

void stcc_effects_reset(void) {
    stcc_effects_clear();
    for (size_t i = sizeof pool / sizeof pool[0]; i > 0; --i) {
        pool[i - 1].next = free_nodes;
        free_nodes = &pool[i - 1];
    }
}

EffectData *stcc_effect_add(EffectKind kind) {
    EffectNode *node = free_nodes;
    if (!node)
        return NULL;

    free_nodes = node->next;
    node->kind = kind;
    node->next = NULL;
    memset(&node->data, 0, sizeof node->data);
    if (last)
        last->next = node;
    else
        first = node;
    last = node;
    return &node->data;
}

void stcc_effects_forget_model(const struct StccModelResource *resource) {
    for (EffectNode *node = first; node; node = node->next) {
        EffectData *data = &node->data;
        if (node->kind == EFFECT_SURFACE && data->surface.resource == resource)
            data->surface.resource = NULL;
        if (node->kind == EFFECT_RECOVERY_PROP && data->prop.model == resource)
            data->prop.model = NULL;
    }
}

static int update(EffectNode *node) {
    EffectData *data = &node->data;
    switch (node->kind) {
    case EFFECT_PARTICLE:
        return stcc_particle_update(&data->particle);
    case EFFECT_SURFACE:
        return stcc_surface_update(&data->surface);
    case EFFECT_LEAD_CAR:
        return stcc_lead_update(&data->lead);
    case EFFECT_RECOVERY:
        return stcc_recovery_update(&data->recovery);
    case EFFECT_RECOVERY_PROP:
        return stcc_recovery_prop_update(&data->prop);
    case EFFECT_COUNTDOWN:
        if (!data->countdown.step)
            return 0;
        data->countdown.step(&data->countdown);
        return 1;
    case EFFECT_STARTER:
        if (!data->starter.step)
            return 0;
        data->starter.step(&data->starter);
        return 1;
    }
    return 0;
}

void stcc_effects_update(void) {
    EffectNode *previous = NULL;
    EffectNode *node = first;
    while (node) {
        /* An update may append more effects, including after the old tail.
         * A finished effect keeps its slot until the following pass. */
        int alive = update(node);
        EffectNode *next = node->next;
        if (alive) {
            previous = node;
        } else {
            if (previous)
                previous->next = next;
            else
                first = next;
            if (!next)
                last = previous;
            release(node);
        }
        node = next;
    }
}

/* The first view updates and draws. Only these two effects have a second
 * view pass, which must leave their animation and lifetimes unchanged. */
void stcc_effects_draw(void) {
    for (EffectNode *node = first; node; node = node->next) {
        if (node->kind == EFFECT_PARTICLE)
            stcc_particle_draw(&node->data.particle);
        else if (node->kind == EFFECT_SURFACE)
            stcc_surface_draw(&node->data.surface);
    }
}

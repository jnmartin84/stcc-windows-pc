#ifndef STCC_GAME_EFFECT_NODES_H
#define STCC_GAME_EFFECT_NODES_H

struct StccModelResource;

void stcc_effects_clear(void);
void stcc_effects_reset(void);
void stcc_effects_update(void);
void stcc_effects_draw(void);
void stcc_effects_forget_model(const struct StccModelResource *resource);

#endif

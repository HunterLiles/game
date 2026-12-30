#pragma once
#include "ecs.h"
#include "player.h"

typedef struct {
  World effects;
} Spells;

void update_status(Spells *spells, Area *area, const SpellConfig *spell,
                   float dt);
void update_spells(Spells *spells, Player *player, Layout *layout,
                   const GameConfig *game, const Ray *click, float dt);
Vector4 spell_light(const Spells *spells, const Player *player,
                    const Area *area, bool *ice);
void draw_spells(const Spells *spells, const Player *player, Model model,
                 const Area *area);

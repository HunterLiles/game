#pragma once
#include "world.h"
typedef enum {
  ABILITY_NONE,
  FIREBALL,
  SHIELD,
  ICE_SPIKE,
  ABILITY_COUNT
} Ability;
typedef enum { HEALTH_POTION, MANA_POTION, POTION_COUNT } Potion;
enum {
  STRENGTH,
  ENDURANCE,
  DEXTERITY,
  INTELLIGENCE,
  WISDOM,
  CHARISMA,
  ATTRIBUTE_COUNT
};
typedef struct {
  Character rig;
  Ability casting;
  Vector3 cast_target, knockback;
  PlayerStats stats;
  int level;
  int attributes[ATTRIBUTE_COUNT];
  double endurance_progress;
  DamageNumber numbers[DAMAGE_SLOTS];
  float jump_remaining, animation_clock, passage, flash;
  float potion_remaining[POTION_COUNT];
  bool exhausted, shield_spent;
} Player;
typedef struct {
  Vector3 direction;
  Ray shield_aim;
  bool health_potion, mana_potion;
  bool jump, roll, sprint, crouch, shield;
} PlayerInput;

Player create_player(const GameConfig *game, const Prop *start);
#define PLAYER_HIT_RADIUS .29f
#define SHIELD_CUTOFF .72f
Vector3 shield_forward(const Player *player);
void hit_player(Player *player, float damage, Vector3 direction);
void update_followers(Layout *layout, const Player *target,
                      const GameConfig *game, float dt);
void update_enemies(Area *area, Player *player, const GameConfig *game,
                    float dt);
void update_player(Player *player, Layout *layout, const GameConfig *game,
                   PlayerInput input, float dt);
bool update_cast(Player *player, const SpellConfig *spell,
                 const Vector3 *target, float dt);
void equip_player(Player *player, Equipment gear);

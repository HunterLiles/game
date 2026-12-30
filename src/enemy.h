#pragma once
#include "animation.h"
#include "level.h"
typedef enum {
  DAMAGE_PHYSICAL,
  DAMAGE_FIRE,
  DAMAGE_ICE,
  DAMAGE_BLOCKED
} DamageType;
enum { DAMAGE_SLOTS = 4 };
typedef struct {
  float amount, life;
  DamageType type;
} DamageNumber;

static inline void push_damage_number(DamageNumber *numbers, float amount,
                                      DamageType type) {
  for (int i = DAMAGE_SLOTS - 1; i > 0; i--)
    numbers[i] = numbers[i - 1];
  numbers[0] = (DamageNumber){amount, 1, type};
}

static inline void age_numbers(DamageNumber *numbers, float dt) {
  for (int i = 0; i < DAMAGE_SLOTS && numbers[i].life > 0; i++)
    numbers[i].life -= dt / .45f;
}

typedef struct {
  DamageNumber numbers[DAMAGE_SLOTS];
  Character rig;
  Vector3 velocity;
  float health, maximum, flash;
  Loadout loadout;
  bool levitating, pursuing, can_cast, release, can_strike;
  int swing;
  Matrix weapon;
  float cooldown, cast_time;
  float lost;
  float chill, chill_remaining, slow_remaining;
  float heat, heat_remaining, burn_remaining, burn_clock;
} Enemy;
bool has_mace(Loadout gear);
bool has_shield(Loadout gear);
Enemy spawn_enemy(Prop p, float health);
void damage_enemy(Enemy *enemy, float damage, DamageType type);
bool hit_enemy(Enemy *enemy, Vector3 direction, float damage, DamageType type);

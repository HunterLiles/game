#pragma once
#include <stdbool.h>

typedef struct {
  int width, height, fps;
  bool msaa, metrics;
  char vertex[512], fragment[512], skybox[512], outline[512], grass_vertex[512];
  char depth[512], inventory[512], hotbar[512], shield_shader[512];
  int levels;
  float resolution_percent;
  float snap, outline_percent;
} EngineConfig;

typedef struct {
  float health, mana, stamina;
} PlayerStats;

typedef struct {
  float damage, mana_cost, cast_seconds, speed, radius, range;
  float blast_radius, splash_fraction, heat_seconds, burn_seconds, burn_damage;
  int ignite_hits;
} SpellConfig;

typedef struct {
  bool hat, trimmed_robe, staff;
} Equipment;

typedef struct {
  Equipment equipped;
  char scene[512];
  PlayerStats initial_stats, regeneration;
  float potion_health, potion_mana, potion_cooldown;
  struct {
    float points_per_level, sprint_per_second, jump, roll;
  } endurance;
  float sprint_resume;
  float sprint_stamina_per_second;
  SpellConfig spell, mage_spell;
  float shield_mana_per_second, chilled_speed;
  float mage_cooldown, sword_damage, mace_damage;
  int animation_fps;
  float start_hour, day_seconds;
  float skeleton_health, skeleton_radius, mage_speed, skeleton_timeout;
  int grass_density;
  float grass_height, wind_strength;
  float speed, sprint_multiplier, crouch_multiplier;
  float jump_height, jump_duration;
  float roll_distance, roll_duration, roll_stamina;
  struct {
    float yaw, elevation, height, offset, tree_fade_radius;
    float min_height, max_height, zoom_step;
  } camera;
} GameConfig;

bool load_config(EngineConfig *engine, GameConfig *game);

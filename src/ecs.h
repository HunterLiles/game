#pragma once
#include "world.h"
#include <stdint.h>

// Entity IDs are local to one world and valid until destruction.
typedef int Entity;
enum { ENTITY_CAPACITY = 1024, NO_ENTITY = -1 };
enum Component {
  POSITION = 1,
  VELOCITY = 2,
  GRAVITY = 4,
  DECAY = 8,
  PROJECTILE = 16,
  BURST = 32,
  EMBER = 64,
  LIGHT = 128,
  BONE_FRAGMENT = 256,
  SPECTRAL = 512,
  FROST = 1024
};

typedef struct {
  float remaining, trail_distance;
} Projectile;

typedef struct {
  int part;
  float yaw, spin;
} Fragment;

typedef struct {
  uint32_t mask[ENTITY_CAPACITY];
  Vector3 position[ENTITY_CAPACITY], velocity[ENTITY_CAPACITY];
  float radius[ENTITY_CAPACITY], life[ENTITY_CAPACITY], decay[ENTITY_CAPACITY];
  Fragment fragments[ENTITY_CAPACITY];
  Projectile projectile[ENTITY_CAPACITY];
  int cursor;
} World;

Entity spawn(World *world, uint32_t components, Vector3 position, float radius);
void destroy_entity(World *world, Entity id);
void update_effects(World *world, const Area *area, float dt);

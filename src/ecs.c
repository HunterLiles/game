#include "ecs.h"
#include "raymath.h"

Entity spawn(World *world, uint32_t components, Vector3 position,
             float radius) {
  for (int n = 0; n < ENTITY_CAPACITY; ++n) {
    Entity id = world->cursor;
    world->cursor = (id + 1) % ENTITY_CAPACITY;
    if (world->mask[id])
      continue;
    world->mask[id] = POSITION | components;
    world->position[id] = position;
    world->velocity[id] = (Vector3){0};
    world->radius[id] = radius;
    world->life[id] = 1;
    world->decay[id] = 0;
    world->projectile[id] = (Projectile){0};
    return id;
  }
  return NO_ENTITY;
}

void destroy_entity(World *world, Entity id) { world->mask[id] = 0; }

void update_effects(World *world, const Area *area, float dt) {
  for (Entity id = 0; id < ENTITY_CAPACITY; ++id) {
    uint32_t mask = world->mask[id];
    // Projectiles use swept movement in the collision system.
    if ((mask & VELOCITY) && !(mask & PROJECTILE)) {
      if (mask & GRAVITY)
        world->velocity[id].y -= 9.81f * dt;
      Vector3 *p = &world->position[id];
      *p = Vector3Add(*p, Vector3Scale(world->velocity[id], dt));
      float floor = ground_height(area, *p) + world->radius[id];
      if (p->y <= floor) {
        p->y = floor;
        Vector3 *v = &world->velocity[id];
        if ((mask & BONE_FRAGMENT) && v->y < -2.4f) {
          *v = Vector3Multiply(*v, (Vector3){.52f, -.32f, .52f});
        } else {
          world->mask[id] &= ~(GRAVITY | VELOCITY);
        }
        if (mask & EMBER)
          world->decay[id] = 3;
      }
    }
    if (mask & DECAY) {
      world->life[id] -= world->decay[id] * dt;
      if ((world->mask[id] & (EMBER | GRAVITY)) == (EMBER | GRAVITY))
        world->life[id] = fmaxf(.18f, world->life[id]);
      if (world->life[id] <= 0)
        destroy_entity(world, id);
    }
  }
}

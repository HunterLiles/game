#include "spells.h"
#include "bones.h"
#include "raymath.h"
#include <stddef.h>

// Intersect a finite cylinder with the swept projectile, including its flat
// caps. Use the closest distance along the whole step so fast shots cannot skip
// a trunk.
static float hit_prop(Ray ray, float limit, float radius, const Prop *prop,
                      float width, float bottom, float top) {
  Vector3 p = Vector3Subtract(ray.position, prop->position);
  Vector3 d = ray.direction;
  float r = width * prop->size + radius;
  float lo = bottom * prop->size - radius, hi = top * prop->size + radius;
  float enter = 0, exit = limit;
  if (fabsf(d.y) < 0.00001f) {
    if (p.y < lo || p.y > hi)
      return limit;
  } else {
    float a = (lo - p.y) / d.y, b = (hi - p.y) / d.y;
    enter = fmaxf(enter, fminf(a, b));
    exit = fminf(exit, fmaxf(a, b));
  }
  if (enter > exit)
    return limit;

  float a = d.x * d.x + d.z * d.z;
  float b = p.x * d.x + p.z * d.z;
  float c = p.x * p.x + p.z * p.z - r * r;
  if (a < 0.000001f)
    return c <= 0 ? enter : limit;
  float discriminant = b * b - a * c;
  if (discriminant < 0)
    return limit;
  float root = sqrtf(discriminant);
  enter = fmaxf(enter, (-b - root) / a);
  exit = fminf(exit, (-b + root) / a);
  return enter <= exit ? enter : limit;
}

static float trace_environment(Area *a, Ray ray, float distance, float radius) {
  if (a->cave && a->cave->walk)
    distance = trace_cavern(a, ray, distance, radius);
  else if (ray.direction.y < 0)
    distance = Clamp((radius - ray.position.y) / ray.direction.y, 0, distance);
  if (a->cave && !a->cave->walk && radius > 0)
    distance = trace_interior(a->cave, ray, distance, radius);
  bool aiming = radius == 0;
  for (int i = 0; i < a->chunks; i++) {
    Chunk c = a->chunk[i];
    if (Vector3Distance(ray.position, c.center) >
        distance + c.radius + c.height + radius)
      continue;
    for (int j = c.first; j < c.first + c.count; j++) {
      Prop obstacle = a->instances[j].prop;
      if (a->cave)
        obstacle.position = Vector3Transform(obstacle.position, a->transform);
      const Prop *tree = &obstacle;
      if (tree->kind == ROCK) {
        if (!aiming || tree->interactable)
          distance =
              hit_prop(ray, distance, radius, tree, .93f, 0, tree->height);
        continue;
      }
      if (tree->kind != TREE)
        continue;
      if (aiming && !tree->interactable)
        continue;
      distance =
          hit_prop(ray, distance, radius, tree, 0.23f, 0, 6.4f * tree->height);
      if (!aiming && tree->variant != DEAD_TREE) {
        distance = hit_prop(ray, distance, radius, tree, 1.05f,
                            2.26f * tree->height, 3.5f * tree->height);
        distance = hit_prop(ray, distance, radius, tree, 0.76f,
                            3.5f * tree->height, 5.4f * tree->height);
      }
    }
  }
  return distance;
}

static float trace(Area *a, Ray ray, float distance, const SpellConfig *spell,
                   Player *victim, Enemy **direct) {
  float radius = spell ? spell->radius : 0;
  distance = trace_environment(a, ray, distance, radius);
  if (victim) {
    Prop body = {.position = victim->rig.position, .size = 1};
    float hit = hit_prop(ray, distance, radius, &body, PLAYER_HIT_RADIUS, 0,
                         1.50f - .25f * victim->rig.crouch);
    if (hit < distance)
      hit_player(victim, spell->damage, ray.direction);
    return hit;
  }
  for (int i = 0; i < a->count; i++) {
    Enemy *e = &a->enemies[i];
    if (e->health <= 0)
      continue;
    Prop body = {.position = e->rig.position, .size = 1};
    float hit = hit_prop(ray, distance, radius, &body, .25f, 0, 1.48f);
    if (hit < distance) {
      if (direct)
        *direct = e;
      distance = hit;
    }
  }
  return distance;
}

static Vector3 along(Ray ray, float distance) {
  return Vector3Add(ray.position, Vector3Scale(ray.direction, distance));
}

static float random_unit(void) { return GetRandomValue(0, 1000) * 0.001f; }

static void scatter(Spells *spells, Vector3 origin, bool explosion,
                    uint32_t style) {
  int count = explosion ? 28 : 1;
  for (int i = 0; i < count; ++i) {
    float angle = 2 * PI * random_unit();
    float speed = (0.3f + random_unit()) * (explosion ? 3.2f : 0.95f);
    float up = (explosion ? 4.5f : 1.4f) * random_unit();
    World *world = &spells->effects;
    float size = (.022f + random_unit() * .028f) * (explosion ? 1.5f : 1);
    Entity id =
        spawn(world, VELOCITY | GRAVITY | EMBER | DECAY | style, origin, size);
    if (id == NO_ENTITY)
      return;
    world->velocity[id] =
        (Vector3){cosf(angle) * speed, up, sinf(angle) * speed};
    world->decay[id] = .85f;
  }
}

static void apply_hit(World *world, Enemy *e, const SpellConfig *spell,
                      Matrix rotation, Vector3 direction, float scale,
                      bool ice) {
  bool splash = scale < 1;
  if (hit_enemy(e, Vector3Transform(direction, rotation), spell->damage * scale,
                ice ? DAMAGE_ICE : DAMAGE_FIRE)) {
    scatter_bones(world, e->rig.position, direction);
    return;
  }
  if (splash)
    e->velocity = Vector3Scale(e->velocity, scale);
  float *duration = ice ? &e->slow_remaining : &e->burn_remaining;
  if (*duration > 0) {
    *duration += .5f * spell->burn_seconds;
    return;
  }
  float *buildup = ice ? &e->chill : &e->heat;
  float *window = ice ? &e->chill_remaining : &e->heat_remaining;
  *buildup += splash ? .5f : 1;
  *window = spell->heat_seconds;
  if (*buildup >= spell->ignite_hits) {
    *buildup = *window = 0;
    *duration = spell->burn_seconds;
    if (!ice)
      e->burn_clock = 0;
  }
}

static void blast(World *world, Area *area, const SpellConfig *spell,
                  Vector3 center, Enemy *direct, Vector3 incoming, bool ice) {
  Matrix rotation = area->inverse;
  rotation.m12 = rotation.m14 = 0;
  if (ice) {
    if (direct)
      apply_hit(world, direct, spell, rotation, incoming, 1, true);
    return;
  }
  for (int i = 0; i < area->count; i++) {
    Enemy *e = area->enemies + i;
    if (e->health <= 0)
      continue;
    float scale = 1;
    Vector3 direction = incoming;
    if (e != direct) {
      // Measure to the closest point on the torso, including on slopes.
      Vector3 offset = Vector3Subtract(e->rig.position, center);
      offset.y += Clamp(-offset.y, .2f, 1.3f);
      float distance = Vector3Length(offset);
      if (distance >= spell->blast_radius)
        continue;
      direction = Vector3Normalize(offset);
      if (trace_environment(area, (Ray){center, direction}, distance, .001f) <
          distance)
        continue;
      scale = spell->splash_fraction * (1 - distance / spell->blast_radius);
    }
    apply_hit(world, e, spell, rotation, direction, scale, false);
  }
}

static void update_elements(World *world, Enemy *e, const SpellConfig *spell,
                            float dt) {
  e->slow_remaining = fmaxf(0, e->slow_remaining - dt);
  if (e->slow_remaining < .00001f)
    e->slow_remaining = 0;
  e->chill_remaining = fmaxf(0, e->chill_remaining - dt);
  if (e->chill_remaining < .00001f)
    e->chill = 0;
  if (e->heat_remaining > 0) {
    e->heat_remaining = fmaxf(0, e->heat_remaining - dt);
    if (e->heat_remaining < .00001f)
      e->heat = 0;
  }
  if (e->burn_remaining <= 0 || e->health <= 0)
    return;
  // Keep the tick cadence independent of extensions to the expiry time.
  float interval = spell->burn_seconds / 3;
  e->burn_clock += fminf(dt, e->burn_remaining);
  e->burn_remaining = fmaxf(0, e->burn_remaining - dt);
  if (e->burn_remaining < .00001f)
    e->burn_remaining = 0;
  int ticks = floorf(e->burn_clock / interval + .0001f);
  if (!ticks)
    return;
  e->burn_clock = fmaxf(0, e->burn_clock - ticks * interval);
  damage_enemy(e, ticks * spell->burn_damage / 3, DAMAGE_FIRE);
  if (e->health == 0) {
    e->burn_remaining = 0;
    if (world)
      scatter_bones(world, e->rig.position, (Vector3){0});
  }
}

static void explode(Spells *spells, Entity id, Area *area,
                    const SpellConfig *spell, Enemy *direct, Vector3 incoming) {
  World *world = &spells->effects;
  uint32_t style = world->mask[id] & (SPECTRAL | FROST);
  if (!(style & SPECTRAL))
    blast(world, area, spell, world->position[id], direct, incoming,
          style & FROST);
  world->mask[id] = POSITION | LIGHT | BURST | DECAY | style;
  world->decay[id] = 1 / .34f;
  scatter(spells, world->position[id], true, style);
}

static void launch(Spells *spells, Layout *layout, const SpellConfig *spell,
                   const Character *caster, Vector3 target, Player *victim,
                   uint32_t style) {
  Vector3 tip = cast_origin(caster);
  Vector3 chest =
      Vector3Add(caster->position, (Vector3){0, 1 - .25f * caster->crouch, 0});
  Ray reach = {chest, Vector3Normalize(Vector3Subtract(tip, chest))};
  float length = Vector3Distance(chest, tip);
  World *world = &spells->effects;
  Entity id =
      spawn(world, PROJECTILE | VELOCITY | LIGHT | style, tip, spell->radius);
  if (id == NO_ENTITY)
    return;
  Enemy *direct = NULL;
  float clear = trace(layout->active, reach, length, spell, victim, &direct);
  world->position[id] = along(reach, clear);
  Vector3 direction = Vector3Normalize(Vector3Subtract(target, tip));
  world->velocity[id] = Vector3Scale(direction, spell->speed);
  world->projectile[id].remaining = spell->range;
  if (clear < length)
    explode(spells, id, layout->active, spell, direct, reach.direction);
}

static void advance(Spells *spells, Entity id, Layout *layout,
                    const SpellConfig *spell, Player *victim, float dt) {
  World *world = &spells->effects;
  Projectile *ball = &world->projectile[id];
  Ray ray = {world->position[id], Vector3Normalize(world->velocity[id])};
  float step = Vector3Length(world->velocity[id]) * dt;
  Enemy *direct = NULL;
  float travel = trace(layout->active, ray, fminf(step, ball->remaining), spell,
                       victim, &direct);
  while (ball->trail_distance < travel) {
    scatter(spells, along(ray, ball->trail_distance), false,
            world->mask[id] & (SPECTRAL | FROST));
    ball->trail_distance += .24f;
  }
  ball->trail_distance -= travel;
  world->position[id] = along(ray, travel);
  ball->remaining -= travel;
  if (travel < step || ball->remaining <= 0)
    explode(spells, id, layout->active, spell, direct, ray.direction);
}

// Resolve burns before attacks. Catch up on time spent in another area.
void update_status(Spells *spells, Area *area, const SpellConfig *spell,
                   float dt) {
  for (int i = 0; i < area->count; i++)
    update_elements(spells ? &spells->effects : NULL, area->enemies + i, spell,
                    dt);
}

void update_spells(Spells *spells, Player *player, Layout *layout,
                   const GameConfig *game, const Ray *click, float dt) {
  const SpellConfig *spell = &game->spell;
  update_effects(&spells->effects, layout->active, dt);

  for (Entity id = 0; id < ENTITY_CAPACITY; ++id)
    if (spells->effects.mask[id] & PROJECTILE) {
      bool hostile = spells->effects.mask[id] & SPECTRAL;
      advance(spells, id, layout, hostile ? &game->mage_spell : spell,
              hostile ? player : NULL, dt);
    }

  Vector3 target = {0};
  if (click && player->rig.cast_phase == 0)
    target =
        along(*click, trace(layout->active, *click, 150, NULL, NULL, NULL));
  if (update_cast(player, spell, click ? &target : NULL, dt))
    launch(spells, layout, spell, &player->rig, player->cast_target, NULL,
           player->casting == ICE_SPIKE ? FROST : 0);
  for (int i = 0; i < layout->active->count; i++) {
    Enemy *e = layout->active->enemies + i;
    if (!e->release || e->health <= 0)
      continue;
    e->release = false;
    Vector3 aim = Vector3Add(player->rig.position, (Vector3){0, .83f, 0});
    launch(spells, layout, &game->mage_spell, &e->rig, aim, player, SPECTRAL);
  }
}

Vector4 spell_light(const Spells *spells, const Player *player,
                    const Area *area, bool *ice) {
  *ice = false;
  if (player->rig.cast_phase > 0 && player->rig.cast_phase < RELEASE_PHASE) {
    *ice = player->casting == ICE_SPIKE;
    Vector3 tip = cast_origin(&player->rig);
    return (Vector4){tip.x, tip.y, tip.z,
                     .7f * player->rig.cast_phase / RELEASE_PHASE};
  }
  const World *world = &spells->effects;
  Vector4 light = {0};
  float closest = INFINITY;
  for (Entity id = 0; id < ENTITY_CAPACITY; ++id) {
    if (!(world->mask[id] & LIGHT))
      continue;
    Vector3 p = world->position[id];
    float distance = Vector3DistanceSqr(p, player->rig.position);
    if (distance < closest) {
      closest = distance;
      *ice = world->mask[id] & FROST;
      float strength = world->mask[id] & BURST ? 2 * world->life[id] : .85f;
      if (world->mask[id] & SPECTRAL)
        strength = -strength;
      light = (Vector4){p.x, p.y, p.z, strength};
    }
  }
  for (int i = 0; i < area->count; i++) {
    const Enemy *e = area->enemies + i;
    bool casting = e->rig.cast_phase > 0 && e->rig.cast_phase < RELEASE_PHASE;
    if (e->health <= 0 || (!casting && e->burn_remaining <= 0))
      continue;
    Vector3 p = casting ? cast_origin(&e->rig)
                        : Vector3Add(e->rig.position, (Vector3){0, .73f, 0});
    float d = Vector3DistanceSqr(p, player->rig.position);
    if (d < closest) {
      closest = d;
      *ice = false;
      float strength = casting ? -e->rig.cast_phase / RELEASE_PHASE
                               : .5f + .08f * sinf(e->rig.elapsed * 9);
      light = (Vector4){p.x, p.y, p.z, strength};
    }
  }
  return light;
}

static Color spell_color(float heat, uint32_t style) {
  if (style & FROST)
    return heat > .7f    ? (Color){210, 251, 255, 255}
           : heat > .35f ? (Color){95, 207, 255, 255}
                         : (Color){41, 110, 243, 255};
  if (style & SPECTRAL)
    return heat > .7f    ? (Color){205, 255, 247, 255}
           : heat > .35f ? (Color){65, 252, 213, 255}
                         : (Color){83, 121, 239, 255};
  if (heat > 0.78f)
    return (Color){255, 246, 155, 255};
  if (heat > 0.55f)
    return (Color){255, 166, 31, 255};
  if (heat > 0.30f)
    return (Color){250, 67, 12, 255};
  return (Color){178, 32, 15, 255};
}

// Use the same stepped clock as the skeleton pose. Keep flames attached
// while the skeleton walks or is thrown back by an impact.
static void draw_burning(const Enemy *e) {
  for (int i = 0; i < 7; i++) {
    float phase = e->rig.elapsed * 9 + i * 2.4f;
    float height = .2f + .09f * sinf(phase);
    Vector3 base = Vector3Add(e->rig.position,
                              (Vector3){.23f * cosf(i * 2.4f), .35f + .13f * i,
                                        .23f * sinf(i * 2.4f)});
    Vector3 tip = Vector3Add(
        base, (Vector3){.06f * cosf(phase), height, .06f * sinf(phase)});
    DrawCylinderEx(base, tip, .09f, .01f, 5, spell_color(.48f, 0));
    DrawCylinderEx(base, Vector3Lerp(base, tip, .65f), .095f, .01f, 5,
                   spell_color(.75f, 0));
    if (i % 2 == 0)
      DrawSphereEx(Vector3Add(tip, (Vector3){0, .14f + .1f * sinf(phase), 0}),
                   .032f, 2, 4, spell_color(.9f, 0));
  }
}

static void ice_spike(Vector3 p, Vector3 direction, float size) {
  Vector3 axis = Vector3Scale(Vector3Normalize(direction), size);
  Vector3 base = Vector3Subtract(p, Vector3Scale(axis, .6f));
  Vector3 tip = Vector3Add(p, Vector3Scale(axis, 2.3f));
  DrawCylinderEx(base, tip, size, .001f, 5, spell_color(.55f, FROST));
  DrawCylinderEx(base, Vector3Subtract(p, Vector3Scale(axis, 1.65f)), size,
                 .001f, 5, spell_color(.25f, FROST));
  DrawCylinderEx(Vector3Lerp(base, tip, .45f), tip, size * .56f, .001f, 5,
                 spell_color(1, FROST));
}

void draw_spells(const Spells *spells, const Player *player, Model model,
                 const Area *area) {
  if (player->rig.cast_phase > 0 && player->rig.cast_phase < RELEASE_PHASE) {
    float charge = player->rig.cast_phase / RELEASE_PHASE;
    Vector3 tip = cast_origin(&player->rig);
    if (player->casting == ICE_SPIKE)
      ice_spike(tip, Vector3Subtract(player->cast_target, tip), .14f * charge);
    else
      DrawModel(model, tip, .14f * charge, spell_color(charge, 0));
  }
  for (int i = 0; i < area->count; i++) {
    const Enemy *e = area->enemies + i;
    if (e->health > 0 && e->burn_remaining > 0 &&
        (!area->cave || (player->passage >= 1 &&
                         Vector3Distance(player->rig.position,
                                         e->rig.position) < CAVE_VISIBILITY)))
      draw_burning(e);
    float charge = e->rig.cast_phase / RELEASE_PHASE;
    if (e->health > 0 && charge > 0 && charge < 1)
      DrawSphereEx(cast_origin(&e->rig), .06f + .1f * charge, 5, 7,
                   spell_color(charge, SPECTRAL));
  }
  const World *world = &spells->effects;
  for (Entity id = 0; id < ENTITY_CAPACITY; ++id) {
    uint32_t mask = world->mask[id];
    if (!mask)
      continue;
    Vector3 p = world->position[id];
    float life = world->life[id];
    if ((mask & SPECTRAL) && (mask & PROJECTILE)) {
      DrawSphereEx(p, world->radius[id], 5, 7, spell_color(1, SPECTRAL));
    } else if ((mask & PROJECTILE) && (mask & FROST)) {
      ice_spike(p, world->velocity[id], world->radius[id]);
    } else if (mask & PROJECTILE) {
      Vector3 dir = Vector3Normalize(world->velocity[id]);
      model.transform = QuaternionToMatrix(
          QuaternionFromVector3ToVector3((Vector3){0, 0, -1}, dir));
      DrawModel(model, p, world->radius[id], WHITE);
    } else if ((mask & BURST) && !(mask & FROST)) {
      float extent = 1 - life;
      float size = .48f * sinf(PI * sqrtf(extent));
      for (int j = 0; j < 8; ++j) {
        float angle = 2 * PI * j / 8;
        Vector3 offset = {cosf(angle), .45f * (j % 3), sinf(angle)};
        Vector3 center = Vector3Add(p, Vector3Scale(offset, extent * .74f));
        DrawSphereEx(center, size, 4, 6,
                     spell_color(life - .09f * (j % 3), mask));
      }
    } else if (mask & EMBER) {
      DrawSphereEx(p, world->radius[id] * sqrtf(life), 2, 4,
                   spell_color(life, mask));
    }
  }
}

#include "player.h"
#include "raylib.h"
#include "raymath.h"
#include "spells.h"
#include <stdlib.h>

bool has_mace(Loadout gear) { return gear == MACE || gear == MACE_SHIELD; }
bool has_shield(Loadout gear) {
  return gear == SWORD_SHIELD || gear == MACE_SHIELD;
}

static int impact_frame(const Enemy *e) { return has_mace(e->loadout) ? 4 : 3; }

static void pose_arm(Pose *pose, int side, float lift, float bend,
                     float spread) {
  Matrix shoulder = MatrixMultiply(MatrixRotateZ(spread), MatrixRotateX(lift));
  shoulder =
      MatrixMultiply(shoulder, MatrixTranslate(side ? .181f : -.181f, .37f, 0));
  pose->body[UPPER_ARM][side] = MatrixMultiply(shoulder, pose->body[TORSO][0]);
  Matrix elbow =
      MatrixMultiply(MatrixRotateX(bend), MatrixTranslate(0, -.24f, 0));
  pose->body[FOREARM][side] =
      MatrixMultiply(elbow, pose->body[UPPER_ARM][side]);
}

static void sample_skeleton(Enemy *e, float elapsed) {
  Character *rig = &e->rig;
  rig->elapsed = elapsed;
  sample_pose(rig);
  // Lift the entire pose, leaving navigation, gravity and attack checks
  // grounded.
  if (e->levitating)
    rig->pose.hover_height = .23f + .055f * sinf(elapsed * 2.5f);
  if (has_shield(e->loadout))
    pose_arm(&rig->pose, 0, .36f, .98f, -.38f);
  if (e->swing) {
    // Raise the weapon, commit to the downward stroke, then follow through.
    int phase = e->swing - impact_frame(e);
    float lift = phase < 0    ? (e->swing == 1 ? 1.2f : 2.1f)
                 : phase == 0 ? 1.35f
                              : .56f;
    float bend = phase < 0 ? .95f : .18f;
    float pitch = phase < 0    ? .32f + .19f * (e->swing - 1)
                  : phase == 0 ? -1.83f
                               : -2.38f;
    pose_arm(&rig->pose, 1, lift, bend, phase < 0 ? .65f : -.16f);
    e->weapon = MatrixRotateX(pitch - lift - bend);
  } else
    e->weapon = MatrixMultiply(MatrixRotateZ(-.47f), MatrixRotateX(-2.5f));
  // A slow sideways glance and a slight head tilt keep the feet planted.
  float glance = .28f * sinf(elapsed * 1.44f);
  Matrix turn = MatrixMultiply(MatrixRotateZ(.10f * sinf(elapsed * 2.3f)),
                               MatrixRotateY(glance));
  Matrix *head = &rig->pose.body[HEAD][0];
  *head = MatrixMultiply(
      MatrixMultiply(MatrixRotateX(rig->carries_book ? .34f : .55f), turn),
      *head);
}

Enemy spawn_enemy(Prop p, float health) {
  static const Loadout gear[] = {UNARMED, SWORD, SWORD_SHIELD, MACE,
                                 MACE_SHIELD};
  Enemy e = {.rig = {.position = p.position, .facing = p.rotation * DEG2RAD},
             .maximum = health,
             .health = health,
             .loadout =
                 p.variant == RANDOM_GEAR
                     ? gear[GetRandomValue(0, sizeof gear / sizeof *gear - 1)]
                     : p.variant};
  e.rig.carries_book = e.loadout == MAGE;
  e.levitating = e.loadout == MAGE && GetRandomValue(0, 1);
  sample_skeleton(&e, 0);
  return e;
}
void damage_enemy(Enemy *e, float damage, DamageType type) {
  float before = e->health;
  e->health = fmaxf(0, before - damage);
  if (before == e->health)
    return;
  push_damage_number(e->numbers, before - e->health, type);
}

bool hit_enemy(Enemy *e, Vector3 direction, float damage, DamageType type) {
  if (e->health <= 0)
    return false;
  damage_enemy(e, damage, type);
  e->pursuing = e->health > 0;
  e->lost = 0;
  e->flash = 1;
  e->swing = 0;
  e->velocity = Vector3Scale(direction, 5);
  e->velocity.y = 2.1f;
  return e->health == 0;
}
static void advance(Area *area, Enemy *e, Vector3 target, Character *player,
                    const GameConfig *game, float dt) {
  e->flash = fmaxf(0, e->flash - dt / .50f);
  Matrix transform = area->transform;
  Matrix inverse = area->inverse;
  Vector3 position = Vector3Transform(e->rig.position, inverse);
  Vector3 velocity = e->velocity;
  velocity.y -= 12 * dt;
  float y = fmaxf(0, position.y - e->rig.ground + velocity.y * dt);
  if (y == 0)
    velocity.y = 0;
  position.y = 0;
  Vector3 body = Vector3Transform(target, inverse);
  body.y = 0;
  Vector3 step = player ? pursuit_step(area, e, position, body, game, dt)
                        : approach_step(area, e, position, body, game, dt, 0);
  // Preserve the initial impulse of a hit, including its airborne arc.
  if (y > 0)
    step = (Vector3){0};
  Vector3 motion =
      Vector3Add(step, (Vector3){velocity.x * dt, 0, velocity.z * dt});
  Vector3 before = position;
  if (Vector3LengthSqr(motion) > 0)
    position = move_local(area, position, motion);
  if (area->cave)
    position.z = fminf(.45f, position.z);
  velocity.x *= expf(-6 * dt);
  velocity.z *= expf(-6 * dt);
  if (player && fabsf(player->position.y - e->rig.ground - y) < 1.4f) {
    Vector3 delta = Vector3Subtract(position, body);
    float distance = Vector3Length(delta);
    if (distance < .6f) {
      Vector3 normal = distance > .0001f ? Vector3Scale(delta, 1 / distance)
                                         : (Vector3){1, 0, 0};
      float overlap = .6f - distance;
      velocity = Vector3Add(velocity, Vector3Scale(normal, overlap * 9));
      position =
          move_local(area, position, Vector3Scale(normal, overlap * .55f));
      if (area->cave)
        position.z = fminf(.45f, position.z);
      Vector3 correction = Vector3Subtract(
          Vector3Subtract(position, Vector3Scale(normal, .6f)), body);
      body = move_local(area, body, correction);
      float elevation = player->position.y - player->ground;
      player->ground = floor_height(area->cave, body.x, body.z);
      body.y = elevation + player->ground;
      player->position = Vector3Transform(body, transform);
    }
  }
  float distance = Vector3Distance(before, position);
  Character *rig = &e->rig;
  bool walking = Vector3LengthSqr(step) > 0 && distance > .0001f;
  if (e->pursuing && !e->swing) {
    Vector3 look = walking ? step : Vector3Subtract(body, position);
    Matrix rotation = transform;
    rotation.m12 = rotation.m14 = 0;
    look = Vector3Transform(look, rotation);
    if (Vector3LengthSqr(look) > .0001f) {
      float turn = atan2f(-look.x, -look.z) - rig->facing;
      rig->facing += atan2f(sinf(turn), cosf(turn)) * (1 - expf(-14 * dt));
    }
  }
  bool stepping = walking && !e->levitating;
  float blend = 1 - expf(-16 * dt);
  rig->walk_weight = Lerp(rig->walk_weight, stepping ? 1 : 0, blend);
  rig->sprint = e->loadout == MAGE ? 0 : rig->walk_weight;
  if (stepping) {
    // Keep a running stride below half the pose rate so the legs don't
    // appear to cycle backwards at 4 FPS.
    float cycles =
        fminf(distance / stride_length(rig), .4f * game->animation_fps * dt);
    rig->step_phase = fmodf(rig->step_phase + cycles * 2 * PI, 2 * PI);
  }
  rig->ground = floor_height(area->cave, position.x, position.z);
  position.y = rig->ground + y;
  e->velocity = velocity;
  e->rig.position = Vector3Transform(position, transform);
}

// Time the windup in seconds, then release on the first throw pose.
static void mage_cast(Enemy *e, const GameConfig *g, float dt, bool tick) {
  e->release = false;
  e->cooldown = fmaxf(0, e->cooldown - dt);
  if (!e->can_cast || e->rig.position.y > e->rig.ground) {
    e->rig.cast_phase = e->cast_time = 0;
    return;
  }
  if (e->cooldown > 0 && !e->cast_time)
    return;
  e->cast_time += dt;
  if (!tick)
    return;
  float phase = e->cast_time / g->mage_spell.cast_seconds;
  if (e->rig.cast_phase < RELEASE_PHASE && phase >= RELEASE_PHASE) {
    e->release = true;
    e->rig.cast_phase = RELEASE_PHASE;
    e->cooldown =
        fmaxf(0, g->mage_spell.cast_seconds - e->cast_time) + g->mage_cooldown;
  } else if (phase >= 1) {
    e->cast_time = e->rig.cast_phase = 0;
  } else
    e->rig.cast_phase = phase;
}

static float melee(Enemy *e, const Character *player, const GameConfig *g,
                   float dt, bool tick) {
  e->cooldown = fmaxf(0, e->cooldown - dt);
  if (!tick || e->rig.position.y > e->rig.ground)
    return 0;
  Vector3 delta = Vector3Subtract(player->position, e->rig.position);
  delta.y = 0;
  Vector3 forward = {-sinf(e->rig.facing), 0, -cosf(e->rig.facing)};
  float alignment = Vector3DotProduct(forward, Vector3Normalize(delta));
  if (!e->swing) {
    if (!e->can_strike || e->cooldown > 0 || alignment < .9f)
      return 0;
    e->swing = 1;
  } else if (++e->swing == impact_frame(e)) {
    // A swing can miss if the player dodged or moved behind cover.
    if (e->can_strike && alignment > .65f)
      return has_mace(e->loadout) ? g->mace_damage : g->sword_damage;
  } else if (e->swing >= impact_frame(e) + 2) {
    e->swing = 0;
    e->cooldown = has_mace(e->loadout) ? 1.f : .75f;
  }
  return 0;
}

void update_enemies(Area *area, Player *target, const GameConfig *g, float dt) {
  Character *player = &target->rig;
  begin_navigation(area->nav);
  float away = fmaxf(0, player->elapsed - area->last_active - dt);
  int fps = g->animation_fps;
  float frame = floorf((player->elapsed + .7f) * fps) / fps;
  // Loading an area can require a pose refresh between two actual ticks.
  // Only a full tick advances an attack.
  bool tick =
      away < .1f && frame != floorf((area->last_active + .7f) * fps) / fps;
  area->last_active = player->elapsed;
  for (int i = 0; i < area->count; i++) {
    Enemy *e = &area->enemies[i];
    age_numbers(e->numbers, dt + away);
    if (e->health <= 0)
      continue;
    // Time spent in another level also counts as hidden and out of range.
    if (e->pursuing) {
      e->lost += away;
      if (e->lost >= g->skeleton_timeout)
        e->pursuing = false;
    }
    if (away > .1f)
      e->swing = 0;
    advance(area, e, player->position, player, g, dt);
    if (e->loadout == MAGE) {
      if (away > .1f)
        e->cast_time = e->rig.cast_phase = 0;
      mage_cast(e, g, dt, tick);
    } else if (e->loadout != UNARMED)
      hit_player(target, melee(e, player, g, dt, tick),
                 Vector3Subtract(player->position, e->rig.position));
    if (frame != e->rig.elapsed)
      sample_skeleton(e, frame);
  }
}

// Only engaged enemies keep walking after the player leaves. Both sides of
// an entrance share world positions, but movement and impulses are local.
static void follow_entrance(Area *from, Area *to, const Player *target,
                            const GameConfig *g, float dt) {
  Area *cave = from->cave ? from : to;
  Vector3 door = Vector3Transform((Vector3){0, 0, .25f}, cave->transform);
  float beyond = Vector3Distance(door, target->rig.position);
  update_status(NULL, from, &g->spell, dt);
  begin_navigation(from->nav);
  from->following = false;
  from->last_active = target->rig.elapsed;
  for (int i = 0; i < from->count; i++) {
    Enemy *e = from->enemies + i;
    age_numbers(e->numbers, dt);
    if (e->health <= 0 || !e->pursuing)
      continue;
    e->swing = 0;
    e->release = e->can_cast = e->can_strike = false;
    e->rig.cast_phase = e->cast_time = 0;
    e->cooldown = fmaxf(0, e->cooldown - dt);
    float distance = Vector3Distance(e->rig.position, door);
    e->lost = distance + beyond <= g->skeleton_radius ? 0 : e->lost + dt;
    if (e->lost >= g->skeleton_timeout) {
      e->pursuing = false;
      continue;
    }
    advance(from, e, door, NULL, g, dt);
    if (Vector3Distance(e->rig.position, door) > .18f) {
      from->following = true;
      continue;
    }
    if (to->count == to->capacity) {
      int capacity = to->capacity ? 2 * to->capacity : 4;
      Enemy *next = realloc(to->enemies, capacity * sizeof(Enemy));
      if (!next) {
        from->following = true;
        continue;
      }
      to->enemies = next;
      to->capacity = capacity;
    }
    e->velocity = (Vector3){0};
    e->rig.ground = e->rig.position.y = ground_height(to, e->rig.position);
    to->enemies[to->count++] = *e;
    to->following = true;
    *e = from->enemies[--from->count];
    i--;
  }
}

void update_followers(Layout *layout, const Player *target, const GameConfig *g,
                      float dt) {
  Area *surface = layout->surface;
  if (surface != layout->active && surface->following)
    follow_entrance(surface, layout->active, target, g, dt);
  for (int i = 0; i < layout->scene->count; i++) {
    Area *a = layout->areas + i;
    if (a->cave && a != layout->active && a->following)
      follow_entrance(a, surface, target, g, dt);
  }
}

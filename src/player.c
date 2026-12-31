#include "player.h"
#include "raymath.h"

static void update_potion(float *remaining, float *stat, bool pressed,
                          float amount, float cooldown, float dt) {
  *remaining -= dt;
  if (*remaining > .00001f)
    return;
  *remaining = 0;
  if (pressed && *stat < 100) {
    *stat = fminf(100, *stat + amount);
    *remaining = cooldown;
  }
}

static void update_resources(Player *player, const GameConfig *g,
                             bool sprinting, bool rolling, bool shield,
                             float dt) {
  PlayerStats *stats = &player->stats;
  stats->health = fminf(100, stats->health + g->regeneration.health * dt);
  // After depletion require release so regeneration can't flicker the shield.
  if (!shield)
    player->shield_spent = false;
  if (shield && !player->shield_spent) {
    stats->mana = fmaxf(0, stats->mana - g->shield_mana_per_second * dt);
    player->shield_spent = stats->mana <= 0;
  } else
    stats->mana = fminf(100, stats->mana + g->regeneration.mana * dt);
  player->rig.shield_time =
      shield && !player->shield_spent ? player->rig.shield_time + dt : 0;

  float rate =
      sprinting ? -g->sprint_stamina_per_second : g->regeneration.stamina;
  if (!rolling)
    stats->stamina = Clamp(stats->stamina + rate * dt, 0, 100);
  // Prevent a held sprint key from alternating between sprint and walk every
  // frame.
  if (stats->stamina <= 0)
    player->exhausted = true;
  else if (stats->stamina >= g->sprint_resume)
    player->exhausted = false;
}

static Vector3 roll_step(Player *p, const GameConfig *g, float dt) {
  // Integrate a fast start and slower recovery, independent of frame rate.
  float before = p->rig.roll_remaining / g->roll_duration;
  p->rig.roll_remaining = fmaxf(0, p->rig.roll_remaining - dt);
  if (p->rig.roll_remaining < .00001f)
    p->rig.roll_remaining = 0;
  float after = p->rig.roll_remaining / g->roll_duration;
  float travel =
      g->roll_distance * (before - after) * (.4f + .6f * (before + after));
  return Vector3Scale((Vector3){-sinf(p->rig.facing), 0, -cosf(p->rig.facing)},
                      travel);
}

Vector3 shield_forward(const Player *player) {
  float facing = player->rig.facing;
  return (Vector3){-sinf(facing), 0, -cosf(facing)};
}

void hit_player(Player *player, float damage, Vector3 direction) {
  if (damage <= 0)
    return;
  // Incoming motion points toward the player. Check its opposite in the ground
  // plane.
  direction.y = 0;
  direction = Vector3Normalize(direction);
  if (player->rig.shield_time > 0 &&
      Vector3DotProduct(shield_forward(player), direction) <= -SHIELD_CUTOFF) {
    push_damage_number(player->numbers, 0, DAMAGE_BLOCKED);
    return;
  }
  player->stats.health = fmaxf(0, player->stats.health - damage);
  player->flash = 1;
  player->knockback = Vector3Scale(direction, .34f);
}

static void turn_toward(Character *rig, float x, float z, float dt) {
  float turn = atan2f(-x, -z) - rig->facing;
  rig->facing += atan2f(sinf(turn), cosf(turn)) * (1 - expf(-18 * dt));
}

static void face_cursor(Character *rig, Vector3 previous, Ray ray, float dt) {
  // Aim on a horizontal plane through the chest, independent of terrain.
  if (fabsf(ray.direction.y) < .0001f)
    return;
  float t = (rig->position.y + .95f - ray.position.y) / ray.direction.y;
  float x = ray.position.x + t * ray.direction.x - previous.x;
  float z = ray.position.z + t * ray.direction.z - previous.z;
  // Keep the last heading when the cursor is over the caster.
  if (x * x + z * z > .01f)
    turn_toward(rig, x, z, dt);
}

void update_player(Player *player, Layout *layout, const GameConfig *g,
                   PlayerInput input, float dt) {
  update_potion(&player->potion_remaining[HEALTH_POTION], &player->stats.health,
                input.health_potion, g->potion_health, g->potion_cooldown, dt);
  update_potion(&player->potion_remaining[MANA_POTION], &player->stats.mana,
                input.mana_potion, g->potion_mana, g->potion_cooldown, dt);
  age_numbers(player->numbers, dt);
  player->flash = fmaxf(0, player->flash - dt / .5f);
  // Resolve movement and trunk collisions on the ground plane.
  Vector3 previous = player->rig.position;
  float stamina = player->stats.stamina;
  bool start_roll = input.roll && player->rig.roll_remaining == 0 &&
                    player->jump_remaining == 0 &&
                    player->rig.cast_phase == 0 && stamina >= g->roll_stamina;
  if (start_roll) {
    if (Vector3LengthSqr(input.direction) > 0)
      player->rig.facing = atan2f(-input.direction.x, -input.direction.z);
    player->stats.stamina -= g->roll_stamina;
    player->rig.roll_remaining = g->roll_duration;
    player->animation_clock = 0;
  }
  bool rolling = player->rig.roll_remaining > 0;
  bool sprinting = !rolling && input.sprint && !input.crouch &&
                   !player->exhausted && stamina > 0;
  float sprint_time = sprinting ? dt : 0;
  if (g->sprint_stamina_per_second > 0)
    sprint_time = fminf(sprint_time, stamina / g->sprint_stamina_per_second);

  // If stamina runs out mid-frame, walk for the rest of the frame.
  float move_time = input.crouch ? dt * g->crouch_multiplier : dt;
  move_time += sprint_time * (g->sprint_multiplier - 1);
  Vector3 delta = rolling ? roll_step(player, g, dt)
                          : Vector3Scale(input.direction, g->speed * move_time);
  // Integrate the remaining displacement through the normal wall collision.
  Vector3 recoil = Vector3Scale(player->knockback, 1 - expf(-14 * dt));
  player->knockback = Vector3Subtract(player->knockback, recoil);
  if (Vector3LengthSqr(player->knockback) < .000001f)
    player->knockback = (Vector3){0};
  delta = Vector3Add(delta, recoil);
  player->rig.position =
      move_on_ground(player->rig.position, delta, layout, &player->passage);
  // Grass and the hat respond to actual travel, even against obstacles.
  Vector2 travel = {player->rig.position.x - previous.x,
                    player->rig.position.z - previous.z};
  player->rig.travel_trail = Vector2Add(
      Vector2Scale(player->rig.travel_trail, expf(-3.8f * dt)), travel);
  // The model faces local -Z. Turn along the shortest arc and match strides to
  // travel.
  float distance = Vector2Length(travel);
  bool moving = distance > 0.0001f && Vector3LengthSqr(input.direction) > 0;
  float previous_shield = player->rig.shield_time;
  update_resources(player, g, moving && sprinting, rolling, input.shield, dt);
  bool start_jump = !rolling && input.jump && player->jump_remaining <= 0;
  if (start_jump)
    player->jump_remaining = g->jump_duration;

  if (moving && sprinting)
    player->endurance_progress += sprint_time * g->endurance.sprint_per_second;
  if (start_jump)
    player->endurance_progress += g->endurance.jump;
  if (start_roll)
    player->endurance_progress += g->endurance.roll;
  while (player->endurance_progress >= g->endurance.points_per_level &&
         g->endurance.points_per_level > 0) {
    player->endurance_progress -= g->endurance.points_per_level;
    player->attributes[ENDURANCE]++;
  }

  player->rig.ground = ground_height(layout->active, player->rig.position);
  player->rig.position.y = player->rig.ground;
  if (player->jump_remaining > 0) {
    player->jump_remaining = fmaxf(0, player->jump_remaining - dt);
    float t = player->jump_remaining / g->jump_duration;
    player->rig.position.y += 4 * g->jump_height * t * (1 - t);
  }

  // A projectile cast owns facing through release, then the shield tracks
  // again.
  if (!rolling && (player->rig.cast_phase == 0 ||
                   player->rig.cast_phase >= RELEASE_PHASE)) {
    if (player->rig.shield_time > 0)
      face_cursor(&player->rig, previous, input.shield_aim, dt);
    else if (moving)
      turn_toward(&player->rig, input.direction.x, input.direction.z, dt);
  }

  float height = (player->rig.position.y - player->rig.ground) /
                 fmaxf(g->jump_height, 0.1f);
  player->rig.tuck = height * height * (3 - 2 * height);
  player->rig.elapsed += dt;
  player->animation_clock += dt;
  bool grounded = player->jump_remaining == 0;
  bool walking = !rolling && moving && grounded;
  float blend = 1 - expf(-14 * dt);
  player->rig.sprint =
      Lerp(player->rig.sprint, walking && sprinting ? 1 : 0, blend);
  player->rig.crouch =
      Lerp(player->rig.crouch, grounded && input.crouch ? 1 : 0, blend);
  if (walking)
    player->rig.step_phase =
        fmodf(player->rig.step_phase +
                  distance * (2 * PI / stride_length(&player->rig)),
              2 * PI);
  player->rig.walk_weight =
      Lerp(player->rig.walk_weight, walking ? 1 : 0, 1 - expf(-16 * dt));
  float interval = 1.0f / g->animation_fps;
  if ((rolling && player->rig.roll_remaining == 0) ||
      (!rolling && (previous_shield > 0) != (player->rig.shield_time > 0))) {
    player->rig.lowering_shield =
        !rolling && previous_shield >= interval && player->rig.shield_time == 0;
    player->animation_clock = rolling ? 0 : player->rig.shield_time;
    sample_pose(&player->rig);
  } else if (start_roll || player->animation_clock >= interval) {
    player->rig.lowering_shield = false;
    player->animation_clock = fmodf(player->animation_clock, interval);
    if (rolling) {
      // Begin already tucked and sample the turn on animation ticks.
      float sampled = g->roll_duration - player->rig.roll_remaining -
                      player->animation_clock;
      player->rig.roll_angle = PI / 6 + 2 * PI * sampled / g->roll_duration;
    }
    sample_pose(&player->rig);
  }
}

Player create_player(const GameConfig *game, const Prop *start) {
  Player player = {.stats = game->initial_stats,
                   .level = 1,
                   .exhausted = game->initial_stats.stamina <= 0};
  for (int i = 0; i < ATTRIBUTE_COUNT; i++)
    player.attributes[i] = 10;
  player.rig.position = start->position;
  player.rig.facing = start->rotation * DEG2RAD;
  equip_player(&player, game->equipped);
  return player;
}
void equip_player(Player *player, Equipment gear) {
  player->rig.equipped = gear;
  sample_pose(&player->rig);
}

bool update_cast(Player *player, const SpellConfig *spell,
                 const Vector3 *target, float dt) {
  if (player->rig.roll_remaining > 0)
    return false;
  float phase = player->rig.cast_phase;
  if (phase == 0) {
    if (!target || player->stats.mana < spell->mana_cost)
      return false;
    player->stats.mana -= spell->mana_cost;
    if (player->rig.shield_time > 0 && player->stats.mana <= 0) {
      player->rig.shield_time = 0;
      sample_pose(&player->rig);
      player->shield_spent = true;
    }
    player->cast_target = *target;
  }
  if (phase < RELEASE_PHASE) {
    Vector3 aim = Vector3Subtract(player->cast_target, player->rig.position);
    turn_toward(&player->rig, aim.x, aim.z, dt);
  }
  player->rig.cast_phase += dt / spell->cast_seconds;
  bool release =
      phase < RELEASE_PHASE && player->rig.cast_phase >= RELEASE_PHASE;
  if (release)
    sample_pose(&player->rig);
  if (player->rig.cast_phase >= 1 - .00001f)
    player->rig.cast_phase = 0;
  return release;
}

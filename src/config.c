#include "config.h"
#include "tomlc17.h"
#include <stdio.h>
#include <string.h>

static bool integer(toml_datum_t root, const char *key, int min, int max,
                    int *out) {
  toml_datum_t v = toml_seek(root, key);
  if (v.type != TOML_INT64 || v.u.int64 < min || v.u.int64 > max) {
    fprintf(stderr, "%s must be an integer in [%d, %d]\n", key, min, max);
    return false;
  }
  *out = (int)v.u.int64;
  return true;
}

static bool number(toml_datum_t root, const char *key, float min, float max,
                   float *out) {
  toml_datum_t v = toml_seek(root, key);
  if (v.type == TOML_INT64)
    *out = (float)v.u.int64;
  else if (v.type == TOML_FP64)
    *out = (float)v.u.fp64;
  else
    goto invalid;
  if (*out >= min && *out <= max)
    return true;
invalid:
  fprintf(stderr, "%s must be a number in [%g, %g]\n", key, min, max);
  return false;
}

static bool string(toml_datum_t root, const char *key, char *out,
                   size_t capacity) {
  toml_datum_t v = toml_seek(root, key);
  if (v.type != TOML_STRING || v.u.str.len <= 0 ||
      (size_t)v.u.str.len >= capacity || strlen(v.u.s) != (size_t)v.u.str.len) {
    fprintf(stderr, "%s must be a nonempty string under %zu bytes\n", key,
            capacity);
    return false;
  }
  memcpy(out, v.u.s, v.u.str.len + 1);
  return true;
}

static bool boolean(toml_datum_t root, const char *key, bool *out) {
  toml_datum_t value = toml_seek(root, key);
  if (value.type != TOML_BOOLEAN) {
    fprintf(stderr, "%s must be a boolean\n", key);
    return false;
  }
  *out = value.u.boolean;
  return true;
}

static bool read_engine(toml_datum_t root, EngineConfig *e) {
  return boolean(root, "window.msaa", &e->msaa) &&
         boolean(root, "ui.metrics", &e->metrics) &&
         string(root, "ui.hotbar", e->hotbar, sizeof e->hotbar) &&
         string(root, "ui.inventory", e->inventory, sizeof e->inventory) &&
         integer(root, "window.width", 320, 16384, &e->width) &&
         integer(root, "window.height", 240, 16384, &e->height) &&
         integer(root, "window.target_fps", 1, 1000, &e->fps) &&
         string(root, "renderer.vertex_shader", e->vertex, sizeof e->vertex) &&
         string(root, "renderer.fragment_shader", e->fragment,
                sizeof e->fragment) &&
         string(root, "renderer.grass_shader", e->grass_vertex,
                sizeof e->grass_vertex) &&
         string(root, "renderer.outline_shader", e->outline,
                sizeof e->outline) &&
         string(root, "renderer.depth_shader", e->depth, sizeof e->depth) &&
         string(root, "renderer.shield_shader", e->shield_shader,
                sizeof e->shield_shader) &&
         string(root, "renderer.skybox_shader", e->skybox, sizeof e->skybox) &&
         number(root, "renderer.resolution_percent", 1, 100,
                &e->resolution_percent) &&
         integer(root, "renderer.color_levels", 2, 256, &e->levels) &&
         number(root, "renderer.outline_percent", 0, 1, &e->outline_percent) &&
         number(root, "renderer.snap_pixels", 0, 4, &e->snap);
}

static bool read_spell(toml_datum_t root, SpellConfig *spell) {
  char selected[64], kind[32];
  if (!string(root, "player.spell", selected, sizeof selected))
    return false;
  toml_datum_t table = toml_get(toml_get(root, "spells"), selected);
  if (!string(table, "kind", kind, sizeof kind) ||
      strcmp(kind, "fireball") != 0) {
    fprintf(stderr, "Missing or unsupported spell: %s\n", selected);
    return false;
  }
  return number(table, "damage", 0, 10000, &spell->damage) &&
         number(table, "blast_radius", .1f, 10, &spell->blast_radius) &&
         number(table, "splash_fraction", .01f, .99f,
                &spell->splash_fraction) &&
         integer(table, "ignite_hits", 1, 100, &spell->ignite_hits) &&
         number(table, "heat_seconds", .1f, 60, &spell->heat_seconds) &&
         number(table, "burn_seconds", .1f, 30, &spell->burn_seconds) &&
         number(table, "burn_damage", 0, 10000, &spell->burn_damage) &&
         number(table, "mana_cost", 0, 100, &spell->mana_cost) &&
         number(table, "cast_seconds", 0.25f, 1.5f, &spell->cast_seconds) &&
         number(table, "speed", 1, 60, &spell->speed) &&
         number(table, "radius", 0.05f, 0.5f, &spell->radius) &&
         number(table, "range", 1, 30, &spell->range);
}

static bool read_game(toml_datum_t root, GameConfig *g) {
  *g = (GameConfig){0};
  return string(root, "scene.file", g->scene, sizeof g->scene) &&
         number(root, "skeleton.health", 1, 10000, &g->skeleton_health) &&
         number(root, "skeleton.detection_radius", .1f, 512,
                &g->skeleton_radius) &&
         number(root, "skeleton.mage.pursuit_speed", .1f, 5, &g->mage_speed) &&
         number(root, "skeleton.forget_seconds", .1f, 600,
                &g->skeleton_timeout) &&
         number(root, "skeleton.sword_damage", 0, 1000, &g->sword_damage) &&
         number(root, "skeleton.mace_damage", 0, 1000, &g->mace_damage) &&
         number(root, "skeleton.mage.damage", 0, 1000, &g->mage_spell.damage) &&
         number(root, "skeleton.mage.speed", 1, 60, &g->mage_spell.speed) &&
         number(root, "skeleton.mage.range", 1, 30, &g->mage_spell.range) &&
         number(root, "skeleton.mage.radius", .05f, .5f,
                &g->mage_spell.radius) &&
         number(root, "skeleton.mage.cast_seconds", .5f, 5,
                &g->mage_spell.cast_seconds) &&
         number(root, "skeleton.mage.cooldown", 0, 60, &g->mage_cooldown) &&
         number(root, "sky.start_hour", 0, 24, &g->start_hour) &&
         number(root, "sky.day_seconds", 1, 86400, &g->day_seconds) &&
         integer(root, "player.animation_fps", 1, 24, &g->animation_fps) &&
         boolean(root, "player.equip_hat", &g->equipped.hat) &&
         boolean(root, "player.equip_staff", &g->equipped.staff) &&
         boolean(root, "player.equip_trimmed_robe",
                 &g->equipped.trimmed_robe) &&
         integer(root, "grass.density", 0, 512, &g->grass_density) &&
         number(root, "grass.height", 0.05f, 1, &g->grass_height) &&
         number(root, "grass.wind_strength", 0, 1, &g->wind_strength) &&
         number(root, "player.health", 0, 100, &g->initial_stats.health) &&
         number(root, "spells.shield.mana_per_second", .01f, 100,
                &g->shield_mana_per_second) &&
         number(root, "player.mana", 0, 100, &g->initial_stats.mana) &&
         number(root, "player.stamina", 0, 100, &g->initial_stats.stamina) &&
         number(root, "player.potions.health", 1, 100, &g->potion_health) &&
         number(root, "player.potions.mana", 1, 100, &g->potion_mana) &&
         number(root, "player.potions.cooldown", .01f, 60,
                &g->potion_cooldown) &&
         number(root, "player.regeneration.health", 0, 100,
                &g->regeneration.health) &&
         number(root, "player.regeneration.mana", 0, 100,
                &g->regeneration.mana) &&
         number(root, "player.regeneration.stamina", 0, 100,
                &g->regeneration.stamina) &&
         number(root, "player.regeneration.sprint_resume", 1, 100,
                &g->sprint_resume) &&
         number(root, "player.endurance.points_per_level", 1, 100000,
                &g->endurance.points_per_level) &&
         number(root, "player.endurance.sprint_per_second", 0, 100,
                &g->endurance.sprint_per_second) &&
         number(root, "player.endurance.jump", 0, 100, &g->endurance.jump) &&
         number(root, "player.endurance.roll", 0, 100, &g->endurance.roll) &&
         number(root, "player.sprint_stamina_per_second", 0, 100,
                &g->sprint_stamina_per_second) &&
         number(root, "spells.ice_spike.chilled_speed", .01f, 1,
                &g->chilled_speed) &&
         read_spell(root, &g->spell) &&
         number(root, "player.speed", 0, 30, &g->speed) &&
         number(root, "player.sprint_multiplier", 1, 3,
                &g->sprint_multiplier) &&
         number(root, "player.crouch_multiplier", 0.1f, 1,
                &g->crouch_multiplier) &&
         number(root, "player.jump_height", 0, 3, &g->jump_height) &&
         number(root, "player.jump_duration", 0.1f, 2, &g->jump_duration) &&
         number(root, "player.roll_distance", .1f, 10, &g->roll_distance) &&
         number(root, "player.roll_duration", .2f, 2, &g->roll_duration) &&
         number(root, "player.roll_stamina", 0, 100, &g->roll_stamina) &&
         number(root, "camera.tree_fade_radius", 0.1f, 10,
                &g->camera.tree_fade_radius) &&
         number(root, "camera.yaw", -360, 360, &g->camera.yaw) &&
         number(root, "camera.elevation", 1, 89, &g->camera.elevation) &&
         number(root, "camera.view_height", 1, 100, &g->camera.height) &&
         number(root, "camera.min_view_height", 1, g->camera.height,
                &g->camera.min_height) &&
         number(root, "camera.max_view_height", g->camera.height, 100,
                &g->camera.max_height) &&
         number(root, "camera.zoom_step", 1.01f, 2, &g->camera.zoom_step) &&
         number(root, "camera.forward_offset", -20, 20, &g->camera.offset);
}

bool load_config(EngineConfig *engine, GameConfig *game) {
  const char *paths[] = {"config/engine.toml", "config/game.toml"};
  for (int i = 0; i < 2; ++i) {
    toml_result_t doc = toml_parse_file_ex(paths[i]);
    bool ok = doc.ok && (i == 0 ? read_engine(doc.toptab, engine)
                                : read_game(doc.toptab, game));
    if (!ok)
      fprintf(stderr, "%s: %s\n", paths[i],
              doc.ok ? "invalid setting" : doc.errmsg);
    toml_free(doc);
    if (!ok)
      return false;
  }
  return true;
}

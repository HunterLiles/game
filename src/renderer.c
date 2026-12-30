#include "renderer.h"
#include "bones.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void highlight(Shader shader, int enabled) {
  SetShaderValue(shader, GetShaderLocation(shader, "highlighted"), &enabled,
                 SHADER_UNIFORM_INT);
  if (enabled)
    rlDisableColorBlend();
  else
    rlEnableColorBlend();
}

static void set_frame(Shader shader, Vector3 dir, Vector3 player, Vector4 light,
                      float phase, int ice) {
  SetShaderValue(shader, GetShaderLocation(shader, "iceLight"), &ice,
                 SHADER_UNIFORM_INT);
  SetShaderValue(shader, GetShaderLocation(shader, "dayPhase"), &phase,
                 SHADER_UNIFORM_FLOAT);
  SetShaderValue(shader, GetShaderLocation(shader, "fireLight"), &light,
                 SHADER_UNIFORM_VEC4);
  SetShaderValue(shader, GetShaderLocation(shader, "player"), &player,
                 SHADER_UNIFORM_VEC3);
  SetShaderValue(shader, GetShaderLocation(shader, "forwardDir"), &dir,
                 SHADER_UNIFORM_VEC3);
}

static void draw_structure(Model model, Matrix transform, Shader shader) {
  Material material = model.materials[model.meshMaterial[0]];
  material.shader = shader;
  DrawMesh(model.meshes[0], material, transform);
}

static Matrix held_item(const Character *enemy, int side, Matrix orientation) {
  Matrix grip = MatrixMultiply(MatrixTranslate(0, -.24f, -.025f),
                               enemy->pose.body[FOREARM][side]);
  Matrix root = MatrixMultiply(
      MatrixRotateY(enemy->facing),
      MatrixTranslate(enemy->position.x, enemy->position.y, enemy->position.z));
  return MatrixMultiply(MatrixMultiply(orientation, grip), root);
}

static void draw_enemies(const Renderer *f, const Player *player,
                         Shader shader) {
  Area *a = f->layout->active;
  for (int i = 0; i < a->count; i++) {
    Enemy *e = a->enemies + i;
    if (e->health <= 0 ||
        Vector3Distance(e->rig.position, player->rig.position) >
            (a->cave ? CAVE_VISIBILITY : 55))
      continue;
    if (shader.id == f->shader.id) {
      SetShaderValue(shader, GetShaderLocation(shader, "groundLevel"),
                     &e->rig.ground, SHADER_UNIFORM_FLOAT);
      SetShaderValue(shader, GetShaderLocation(shader, "chilled"),
                     &(int){e->slow_remaining > 0}, SHADER_UNIFORM_INT);
      SetShaderValue(shader, GetShaderLocation(shader, "hitFlash"), &e->flash,
                     SHADER_UNIFORM_FLOAT);
    }
    draw_character(&e->rig, &f->skeleton, shader);
    if (e->loadout == UNARMED || e->loadout == MAGE)
      continue;
    Model weapon = has_mace(e->loadout) ? f->mace : f->sword;
    draw_structure(weapon, held_item(&e->rig, 1, e->weapon), shader);
    if (has_shield(e->loadout))
      draw_structure(
          f->shield,
          held_item(&e->rig, 0,
                    MatrixMultiply(MatrixRotateY(.24f), MatrixRotateX(-1.1f))),
          shader);
  }
}
static void entrances(const Renderer *f, Shader shader) {
  for (int i = 0; i < f->layout->scene->count; i++) {
    Area *a = f->layout->areas + i;
    if (a->cave)
      draw_structure(f->entrance, a->transform, shader);
  }
}
Matrix bake_shadow(Renderer *f, Area *a, RenderTexture2D target) {
  float side = a->source->side * SECTION_SIZE;
  Vector3 center =
      Vector3Transform((Vector3){0, 0, .5f - side * .5f}, a->transform);
  Camera3D camera = {.target = center,
                     .position = Vector3Add(
                         center, Vector3Scale((Vector3){-.35f, 1, .18f}, side)),
                     .up = {0, 1, 0},
                     .projection = CAMERA_ORTHOGRAPHIC,
                     .fovy = side * 1.5f};
  BeginTextureMode(target);
  ClearBackground(WHITE);
  BeginMode3D(camera);
  Matrix vp = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  Material mat = f->modules.materials[f->modules.meshMaterial[0]];
  mat.shader = f->depth;
  rlDisableBackfaceCulling();
  for (int i = 0; i < a->cave->model.meshCount; i++)
    DrawMesh(a->cave->model.meshes[i], mat, a->transform);
  for (int i = 0; i < a->cave->count; i++) {
    Section *s = a->cave->sections + i;
    DrawMesh(*a->cave->meshes[s->module], mat, s->transform);
  }
  rlEnableBackfaceCulling();
  EndMode3D();
  EndTextureMode();
  return vp;
}
static void draw_interior(const Renderer *f, const Player *player,
                          Shader shader) {
  const Interior *d = f->layout->active->cave;
  Material material = f->modules.materials[f->modules.meshMaterial[0]];
  material.shader = shader;
  for (int i = 0; i < d->model.meshCount; i++)
    DrawMesh(d->model.meshes[i], material, f->layout->active->transform);
  for (int i = 0; i < d->count; i++) {
    const Section *s = &d->sections[i];
    Vector3 center = {s->transform.m12, 0, s->transform.m14};
    if (Vector3DistanceSqr(center, player->rig.position) > 20 * 20)
      continue;
    DrawMesh(*d->meshes[s->module], material, s->transform);
  }
}

static void set_torches(const Renderer *f, const Player *player,
                        Shader shader) {
  const Interior *d = f->layout->active->cave;
  Vector3 lights[12];
  int count = 0;
  int n = d->walk ? d->light_count : d->count;
  for (int i = 0; i < n && count < 12; i++) {
    Vector3 local = d->walk ? d->lights[i] : d->sections[i].torch;
    Vector3 light = Vector3Transform(local, f->layout->active->transform);
    // Keep lights until their entire five-unit reach is lost in the fog.
    if (Vector3Distance(light, player->rig.position) < CAVE_VISIBILITY + 5)
      lights[count++] = light;
  }
  SetShaderValue(shader, GetShaderLocation(shader, "torchCount"), &count,
                 SHADER_UNIFORM_INT);
  if (count)
    SetShaderValueV(shader, GetShaderLocation(shader, "torches[0]"), lights,
                    SHADER_UNIFORM_VEC3, count);
}

static void shadow_pass(const Renderer *f, const Player *player,
                        bool interior) {
  float angle = 2 * PI * (f->day_phase - .25f);
  Vector3 sun = {cosf(angle), sinf(angle), -.42f};
  if (sun.y < 0)
    sun = Vector3Negate(sun);
  Vector3 light = interior ? (Vector3){-.35f, 1, .18f} : sun;
  Vector3 center = player->rig.position;
  center.y = 0;
  Camera3D camera = {
      .position = Vector3Add(center, Vector3Scale(Vector3Normalize(light), 40)),
      .target = center,
      .up = {0, 1, 0},
      .projection = CAMERA_ORTHOGRAPHIC,
      .fovy = interior ? 26 : 46};
  BeginTextureMode(interior ? f->interior_shadow : f->exterior_shadow);
  ClearBackground(WHITE);
  BeginMode3D(camera);
  Matrix vp = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  rlDisableBackfaceCulling();
  if (!interior)
    entrances(f, f->depth);
  if (interior == (f->layout->active->cave != NULL))
    draw_enemies(f, player, f->depth);
  draw_character(&player->rig, &f->models, f->depth);
  rlEnableBackfaceCulling();
  EndMode3D();
  EndTextureMode();
  SetShaderValueMatrix(
      f->shader,
      GetShaderLocation(f->shader, interior ? "interiorVP" : "exteriorVP"), vp);
  if (interior)
    SetShaderValueMatrix(f->grass, GetShaderLocation(f->grass, "interiorVP"),
                         vp);
}

static void render_shadows(const Renderer *f, const Player *player) {
  if (player->passage < 1)
    shadow_pass(f, player, false);
  if (player->passage > 0)
    shadow_pass(f, player, true);
}

static void draw_world(Renderer *f, Camera3D camera, const Player *player,
                       int width, int height, int fps) {
  Vector3 dir =
      Vector3Normalize(Vector3Subtract(camera.target, camera.position));
  ViewBounds bounds = {camera.target, Vector3CrossProduct(dir, camera.up),
                       camera.up, camera.fovy * .5f * width / height,
                       camera.fovy * .5f};
  if (player->passage > 0) {
    ClearBackground((Color){6, 7, 12, 255});
  } else {
    SetShaderValue(f->sky, GetShaderLocation(f->sky, "dayPhase"), &f->day_phase,
                   SHADER_UNIFORM_FLOAT);
    BeginShaderMode(f->sky);
    DrawRectangle(0, 0, width, height, WHITE);
    EndShaderMode();
  }

  bool ice;
  Vector4 light = spell_light(f->spells, player, f->layout->active, &ice);
  set_frame(f->shader, dir, player->rig.position, light, f->day_phase, ice);
  if (f->grass.id) {
    set_frame(f->grass, dir, player->rig.position, light, f->day_phase, ice);
    float pixels_per_unit = height / camera.fovy;
    SetShaderValue(f->grass, GetShaderLocation(f->grass, "pixelsPerUnit"),
                   &pixels_per_unit, SHADER_UNIFORM_FLOAT);
    SetShaderValue(f->grass, GetShaderLocation(f->grass, "passage"),
                   &player->passage, SHADER_UNIFORM_FLOAT);
  }
  float time = player->rig.elapsed;
  BeginMode3D(camera);
  int object = 0;
  int loc = GetShaderLocation(f->shader, "objectType");
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "dungeonTime"), &time,
                 SHADER_UNIFORM_FLOAT);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "passage"),
                 &player->passage, SHADER_UNIFORM_FLOAT);
  if (player->passage < 1) {
    SetShaderValue(f->shader, loc, &object, SHADER_UNIFORM_INT);
    DrawModel(f->ground, (Vector3){0}, 1, WHITE);
    draw_props(f, f->layout->surface, &bounds, time);
    object = 8; // Exterior cave entrance, including the stone threshold.
    SetShaderValue(f->shader, loc, &object, SHADER_UNIFORM_INT);
    entrances(f, f->shader);
  }
  if (player->passage > 0) {
    object = 5;
    SetShaderValue(f->shader, loc, &object, SHADER_UNIFORM_INT);
    set_torches(f, player, f->shader);
    set_torches(f, player, f->grass);
    draw_interior(f, player, f->shader);
    draw_props(f, f->layout->active, &bounds, time);
  }
  highlight(f->shader, 1);
  object = player->passage > 0 ? 6 : 9;
  SetShaderValue(f->shader, loc, &object, SHADER_UNIFORM_INT);
  draw_enemies(f, player, f->shader);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "chilled"), &(int){0},
                 SHADER_UNIFORM_INT);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "groundLevel"),
                 &player->rig.ground, SHADER_UNIFORM_FLOAT);
  object = 2;
  SetShaderValue(f->shader, loc, &object, SHADER_UNIFORM_INT);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "hitFlash"),
                 &player->flash, SHADER_UNIFORM_FLOAT);
  draw_character(&player->rig, &f->models, f->shader);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "hitFlash"),
                 &(float){0}, SHADER_UNIFORM_FLOAT);
  highlight(f->shader, 0);
  draw_bones(&f->spells->effects, f->skeleton.base, player->passage > 0, fps);
  if (player->passage < 1)
    draw_grass(f, player, time, &bounds);
  if (player->passage > 0)
    draw_grass(f, player, time, NULL);
  draw_spells(f->spells, player, f->fireball, f->layout->active);
  if (player->rig.shield_time > 0) {
    rlDrawRenderBatchActive();
    Shader shader = f->barrier.materials[0].shader;
    Vector3 forward = shield_forward(player);
    SetShaderValue(shader, GetShaderLocation(shader, "shieldCutoff"),
                   &(float){SHIELD_CUTOFF}, SHADER_UNIFORM_FLOAT);
    float tick = floorf(player->rig.shield_time * fps) / fps;
    SetShaderValue(shader, GetShaderLocation(shader, "forward"), &forward,
                   SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, GetShaderLocation(shader, "tick"), &tick,
                   SHADER_UNIFORM_FLOAT);
    // Place the pole of the spherical cap just beyond both palms.
    float radius = tick == 0 ? .48f : .72f;
    Vector3 center = Vector3Add(hand_midpoint(&player->rig),
                                Vector3Scale(forward, .22f - radius));
    // Show the inside as well, preserving the outline mask in scene alpha.
    rlDisableBackfaceCulling();
    rlColorMask(true, true, true, false);
    DrawModel(f->barrier, center, radius, WHITE);
    rlColorMask(true, true, true, true);
    rlEnableBackfaceCulling();
  }
  EndMode3D();
}

void draw_scene(Renderer *f, const GameConfig *g, Camera3D camera,
                const Player *player, Vector2 travel, float dt) {
  Layout *layout = f->layout;
  RenderTexture2D buffer = f->buffer;
  int w = buffer.texture.width, h = buffer.texture.height;
  f->day_phase = (float)fmod(
      g->start_hour / 24.0 + player->rig.elapsed / g->day_seconds, 1.0);

  activate_area(f);
  update_mist(&f->mist, f->textures.items[f->mist.texture], &f->spells->effects,
              player->rig.position, travel, layout->active, dt);
  render_shadows(f, player);
  BeginTextureMode(buffer);
  ClearBackground(BLACK);
  draw_world(f, camera, player, w, h, g->animation_fps);
  EndTextureMode();
  SetShaderValue(f->outline, GetShaderLocation(f->outline, "hitFlash"),
                 &player->flash, SHADER_UNIFORM_FLOAT);
  BeginShaderMode(f->outline);
  DrawTexturePro(buffer.texture, (Rectangle){0, 0, w, -h},
                 (Rectangle){0, 0, GetScreenWidth(), GetScreenHeight()},
                 (Vector2){0}, 0, WHITE);
  EndShaderMode();
}

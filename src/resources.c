#include "raylib.h"
#include "raymath.h"
#include "renderer.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Shader surface_shader(const EngineConfig *e, const char *path) {
  char *vertex = LoadFileText(path);
  char *sky = LoadFileText(e->skybox);
  char *surface = LoadFileText(e->fragment);
  Shader shader = {0};
  if (vertex && sky && surface) {
    const char *body = strchr(sky, '\n');
    if (body) {
      size_t length = strlen(body) + strlen(surface) + 64;
      char *source = malloc(length);
      if (source) {
        snprintf(source, length, "#version 330 core\n#define SURFACE\n%s\n%s",
                 body, surface);
        shader = LoadShaderFromMemory(vertex, source);
        free(source);
      }
    }
  }
  UnloadFileText(vertex);
  UnloadFileText(sky);
  UnloadFileText(surface);
  return shader;
}

static bool setup_shader(Shader shader, const EngineConfig *e) {
  if (!IsShaderValid(shader) || shader.id == rlGetShaderIdDefault())
    return false;
  float levels = e->levels - 1;
  SetShaderValue(shader, GetShaderLocation(shader, "levels"), &levels,
                 SHADER_UNIFORM_FLOAT);
  return true;
}

static bool load_shadow_map(RenderTexture2D *target) {
  const int size = 1024;
  target->id = rlLoadFramebuffer();
  if (!target->id)
    return false;
  target->texture.width = target->texture.height = size;
  target->depth = (Texture2D){.id = rlLoadTextureDepth(size, size, false),
                              .width = size,
                              .height = size,
                              .mipmaps = 1};
  rlFramebufferAttach(target->id, target->depth.id, RL_ATTACHMENT_DEPTH,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  return target->depth.id && rlFramebufferComplete(target->id);
}

static void bind_surface(const Renderer *f, Model *model) {
  for (int m = 0; m < model->materialCount; ++m) {
    model->materials[m].shader = f->shader;
    SetMaterialTexture(&model->materials[m], MATERIAL_MAP_NORMAL,
                       f->textures.items[f->mist.texture]);
    SetMaterialTexture(&model->materials[m], MATERIAL_MAP_OCCLUSION,
                       f->textures.items[f->canopy]);
    SetMaterialTexture(&model->materials[m], MATERIAL_MAP_METALNESS,
                       f->exterior_shadow.depth);
    SetMaterialTexture(&model->materials[m], MATERIAL_MAP_HEIGHT,
                       f->interior_shadow.depth);
  }
}

bool load_renderer(Renderer *f, Layout *layout, const Spells *spells,
                   const EngineConfig *e, const GameConfig *g) {
  f->layout = layout;
  f->spells = spells;
  f->shader = surface_shader(e, e->vertex);
  f->sky = LoadShader(NULL, e->skybox);
  f->grass = surface_shader(e, e->grass_vertex);
  if (!setup_shader(f->shader, e) || !setup_shader(f->sky, e) ||
      !setup_shader(f->grass, e))
    return false;

  f->barrier = LoadModelFromMesh(GenMeshSphere(1, 24, 36));
  if (!IsModelValid(f->barrier))
    return false;
  Shader barrier = LoadShader(e->vertex, e->shield_shader);
  if (!IsShaderValid(barrier) || barrier.id == rlGetShaderIdDefault())
    return false;
  f->barrier.materials[0].shader = barrier;
  f->outline = LoadShader(NULL, e->outline);
  if (!IsShaderValid(f->outline) || f->outline.id == rlGetShaderIdDefault())
    return false;
  SetShaderValue(f->outline, GetShaderLocation(f->outline, "outlinePercent"),
                 &e->outline_percent, SHADER_UNIFORM_FLOAT);

  float field_width = layout->width;
  const float cave_visibility = CAVE_VISIBILITY;
  Shader surfaces[] = {f->shader, f->grass};
  for (int i = 0; i < 2; ++i) {
    Shader shader = surfaces[i];
    if (!shader.id)
      continue;
    SetShaderValue(shader, GetShaderLocation(shader, "caveVisibility"),
                   &cave_visibility, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, GetShaderLocation(shader, "fieldWidth"),
                   &field_width, SHADER_UNIFORM_FLOAT);
  }

  f->depth = LoadShader(e->vertex, e->depth);
  if (!IsShaderValid(f->depth) || f->depth.id == rlGetShaderIdDefault() ||
      !load_shadow_map(&f->exterior_shadow) ||
      !load_shadow_map(&f->interior_shadow))
    return false;
  f->shader.locs[SHADER_LOC_MAP_METALNESS] =
      GetShaderLocation(f->shader, "exteriorDepth");
  f->shader.locs[SHADER_LOC_MAP_HEIGHT] =
      GetShaderLocation(f->shader, "interiorDepth");
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "meshShadows"),
                 &(int){1}, SHADER_UNIFORM_INT);
  Image field = {0}, terrain = {0};
  if (!bake_field(layout, &field, &terrain))
    return false;
  Texture2D ground = LoadTextureFromImage(terrain);
  UnloadImage(terrain);
  if (!store_texture(&f->textures, ground, &f->terrain)) {
    UnloadImage(field);
    return false;
  }
  f->shader.locs[SHADER_LOC_MAP_ALBEDO] =
      GetShaderLocation(f->shader, "terrain");
  f->shader.locs[SHADER_LOC_MAP_ROUGHNESS] =
      GetShaderLocation(f->shader, "staticDepth");
  f->shader.locs[SHADER_LOC_VERTEX_INSTANCETRANSFORM] =
      GetShaderLocationAttrib(f->shader, "instanceTransform");

  Texture2D canopy = LoadTextureFromImage(field);
  UnloadImage(field);
  if (!store_texture(&f->textures, canopy, &f->canopy))
    return false;
  SetTextureFilter(canopy, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(canopy, TEXTURE_WRAP_CLAMP);
  f->shader.locs[SHADER_LOC_MAP_OCCLUSION] =
      GetShaderLocation(f->shader, "canopy");
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "snapPixels"),
                 &e->snap, SHADER_UNIFORM_FLOAT);
  SetShaderValue(f->shader, GetShaderLocation(f->shader, "treeFadeRadius"),
                 &g->camera.tree_fade_radius, SHADER_UNIFORM_FLOAT);
  if (!load_mist(&f->mist, &f->textures))
    return false;
  f->shader.locs[SHADER_LOC_MAP_NORMAL] =
      GetShaderLocation(f->shader, "wakeMap");
  struct {
    Model *model;
    const char *path;
    int meshes;
  } assets[] = {
      {&f->skeleton.base, layout->scene->assets[SKULL_MODEL], 7},
      {&f->skeleton.mage, layout->scene->assets[MAGE_MODEL], 5},
      {&f->sword, layout->scene->assets[SWORD_MODEL], 1},
      {&f->mace, layout->scene->assets[MACE_MODEL], 1},
      {&f->shield, layout->scene->assets[SHIELD_MODEL], 1},
      {&f->entrance, layout->scene->assets[CAVE_MODEL], 1},
      {&f->modules, layout->scene->assets[MODULE_MODEL], MODULE_MESHES},
      {&f->fir, layout->scene->assets[FIR_MODEL], 1},
      {&f->trees, layout->scene->assets[TREE_MODEL], 3},
      {&f->models.base, layout->scene->assets[BODY_MODEL], 0},
      {&f->models.trimmed, layout->scene->assets[ROBE_MODEL], 0},
      {&f->models.hat, layout->scene->assets[HAT_MODEL], 2},
      {&f->models.staff, layout->scene->assets[STAFF_MODEL], 1},
      {&f->flower, layout->scene->assets[FLOWER_MODEL], FLOWER_VARIANTS},
      {&f->rock, layout->scene->assets[ROCK_MODEL], ROCK_VARIANTS},
      {&f->fireball, layout->scene->assets[SPELL_MODEL], 1}};
  for (size_t i = 0; i < sizeof assets / sizeof *assets; ++i) {
    if (!assets[i].path[0])
      continue;
    Model *model = assets[i].model;
    *model = LoadModel(assets[i].path);
    if (!IsModelValid(*model) ||
        (assets[i].meshes && model->meshCount != assets[i].meshes))
      return false;
    if (model == &f->skeleton.base || model == &f->skeleton.mage ||
        model == &f->models.base || model == &f->models.trimmed ||
        model == &f->models.hat) {
      for (int m = 0; m < model->meshCount; ++m) {
        float *uv = model->meshes[m].texcoords;
        if (!uv || !(uv[0] >= 0 && uv[0] <= BODY_PARTS - 1))
          return false;
      }
    }
    if (model == &f->fireball)
      continue;
    bind_surface(f, model);
  }

  f->ground = LoadModelFromMesh(GenMeshPlane(field_width, field_width, 1, 1));
  if (!IsModelValid(f->ground) || !load_vegetation(f, g))
    return false;
  bind_surface(f, &f->ground);
  SetMaterialTexture(f->ground.materials, MATERIAL_MAP_ALBEDO, ground);
  for (int i = 0; i < layout->scene->count; i++) {
    Area *a = &layout->areas[i];
    if (!a->cave)
      continue;
    Image mask = bake_mask(a, f->modules, a->key);
    if (!mask.data)
      return false;
    for (int j = 0; j < a->count; j++) {
      Character *rig = &a->enemies[j].rig;
      rig->ground = rig->position.y = ground_height(a, rig->position);
    }
    for (int j = 0; j < a->chunk[0].count; j++) {
      Instance *prop = &a->instances[j];
      Vector3 p = prop->prop.position;
      prop->transform.m13 = prop->prop.position.y =
          floor_height(a->cave, p.x, p.z);
    }
    if (!build_navigation(a)) {
      UnloadImage(mask);
      return false;
    }
    for (int j = 0; j < a->source->count; j++) {
      Prop p = a->source->objects[j];
      if ((p.kind == SKELETON && !fits(a->cave, p.position)) ||
          (a->cave->walk && !floor_at(a->cave, p.position.x, p.position.z))) {
        fprintf(stderr, "Object %u outside floor in level %u\n", p.id,
                a->source->id);
        UnloadImage(mask);
        return false;
      }
    }
    Texture2D texture = LoadTextureFromImage(mask);
    UnloadImage(mask);
    if (!store_texture(&f->textures, texture, &f->caves[i].mask) ||
        !load_shadow_map(&f->caves[i].shadow))
      return false;
    f->caves[i].vp = bake_shadow(f, a, f->caves[i].shadow);
  }
  return true;
}

void activate_area(Renderer *f) {
  Area *a = f->layout->active;
  if (a == f->bound)
    return;
  f->bound = a;
  memset(f->mist.wake, 0, sizeof f->mist.wake);
  UpdateTexture(f->textures.items[f->mist.texture], f->mist.wake);
  if (!a->cave)
    return;
  int index = a - f->layout->areas;
  SetShaderValueMatrix(f->grass, GetShaderLocation(f->grass, "caveSpace"),
                       a->inverse);
  Shader shaders[] = {f->shader, f->grass};
  for (int i = 0; i < 2; i++)
    SetShaderValueMatrix(shaders[i], GetShaderLocation(shaders[i], "staticVP"),
                         f->caves[index].vp);
  Model models[] = {f->mace,          f->skeleton.mage, f->models.base,
                    f->models.hat,    f->models.staff,  f->models.trimmed,
                    f->skeleton.base, f->sword,         f->shield,
                    f->modules,       f->fir,           f->trees,
                    f->rock,          f->flower};
  for (size_t i = 0; i < sizeof models / sizeof *models; i++)
    for (int j = 0; j < models[i].materialCount; j++)
      SetMaterialTexture(&models[i].materials[j], MATERIAL_MAP_ROUGHNESS,
                         f->caves[index].shadow.depth);
}
bool resize_renderer(Renderer *renderer, float percent) {
  RenderTexture2D *buffer = &renderer->buffer;
  int width = GetRenderWidth(), height = GetRenderHeight();
  int w = (int)fmaxf(1, roundf(width * percent / 100));
  int h = (int)fmaxf(1, roundf(height * percent / 100));
  if (buffer->texture.width == w && buffer->texture.height == h)
    return true;

  RenderTexture2D next = LoadRenderTexture(w, h);
  if (!IsRenderTextureValid(next)) {
    fprintf(stderr, "Could not create %dx%d render texture\n", w, h);
    return false;
  }
  if (buffer->id)
    UnloadRenderTexture(*buffer);
  *buffer = next;
  SetTextureFilter(buffer->texture, TEXTURE_FILTER_POINT);
  Vector2 resolution = {w, h};
  if (renderer->grass.id)
    SetShaderValue(renderer->grass,
                   GetShaderLocation(renderer->grass, "resolution"),
                   &resolution, SHADER_UNIFORM_VEC2);
  SetShaderValue(renderer->shader,
                 GetShaderLocation(renderer->shader, "resolution"), &resolution,
                 SHADER_UNIFORM_VEC2);
  return true;
}

void unload_renderer(Renderer *f) {
  for (int i = 0; i < MAX_LEVELS; i++)
    if (f->caves[i].shadow.id)
      rlUnloadFramebuffer(f->caves[i].shadow.id);
  if (f->skeleton.mage.meshCount)
    UnloadModel(f->skeleton.mage);
  if (f->sword.meshCount)
    UnloadModel(f->sword);
  if (f->mace.meshCount)
    UnloadModel(f->mace);
  if (f->barrier.meshCount) {
    UnloadShader(f->barrier.materials[0].shader);
    UnloadModel(f->barrier);
  }
  if (f->shield.meshCount)
    UnloadModel(f->shield);
  if (f->skeleton.base.meshCount)
    UnloadModel(f->skeleton.base);
  if (f->exterior_shadow.id)
    rlUnloadFramebuffer(f->exterior_shadow.id);
  if (f->interior_shadow.id)
    rlUnloadFramebuffer(f->interior_shadow.id);
  if (IsShaderValid(f->depth))
    UnloadShader(f->depth);
  if (f->modules.meshCount)
    UnloadModel(f->modules);
  if (f->entrance.meshCount)
    UnloadModel(f->entrance);
  if (f->trees.meshCount)
    UnloadModel(f->trees);
  if (f->models.hat.meshCount)
    UnloadModel(f->models.hat);
  if (f->models.staff.meshCount)
    UnloadModel(f->models.staff);
  UnloadModel(f->fireball);
  if (f->ground.meshCount)
    UnloadModel(f->ground);
  if (f->fir.meshCount)
    UnloadModel(f->fir);
  UnloadModel(f->models.base);
  UnloadModel(f->models.trimmed);
  if (f->flower.meshCount)
    UnloadModel(f->flower);
  if (f->rock.meshCount)
    UnloadModel(f->rock);
  if (IsShaderValid(f->shader))
    UnloadShader(f->shader);
  if (IsShaderValid(f->sky))
    UnloadShader(f->sky);
  if (IsShaderValid(f->grass))
    UnloadShader(f->grass);
  if (IsShaderValid(f->outline))
    UnloadShader(f->outline);
  unload_textures(&f->textures);
  UnloadImage(f->gust_field);
  free(f->cells);
  if (f->grass_cells)
    rlUnloadVertexBuffer(f->grass_cells);
  if (f->grass_indices)
    rlUnloadVertexBuffer(f->grass_indices);
  if (f->grass_vao)
    rlUnloadVertexArray(f->grass_vao);
  if (f->buffer.id)
    UnloadRenderTexture(f->buffer);
}

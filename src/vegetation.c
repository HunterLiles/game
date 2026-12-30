#include "raylib.h"
#include "raymath.h"
#include "renderer.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Texture2D wind_map(Image noise) {
  Texture2D map = LoadTextureFromImage(noise);

  if (IsTextureValid(map)) {
    SetTextureFilter(map, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(map, TEXTURE_WRAP_MIRROR_REPEAT);
  }
  return map;
}

bool load_vegetation(Renderer *f, const GameConfig *g) {
  f->grass_density = g->grass_density;
  f->grass_vao = rlLoadVertexArray();
  if (!f->grass_vao)
    return false;
  // Share the five blade vertices across all three triangles.
  const unsigned short indices[] = {0, 1, 2, 2, 1, 3, 2, 3, 4};
  rlEnableVertexArray(f->grass_vao);
  f->grass_indices = rlLoadVertexBufferElement(indices, sizeof indices, false);
  // One attribute per square metre, shared by all blades in the cell.
  if (f->grass_density) {
    int capacity = (int)fmaxf(484, f->layout->width * f->layout->width);
    f->cells = malloc(capacity * sizeof(Vector2));
    f->grass_cells = rlLoadVertexBuffer(NULL, capacity * sizeof(Vector2), true);
    rlSetVertexAttribute(0, 2, RL_FLOAT, false, sizeof(Vector2), 0);
    rlSetVertexAttributeDivisor(0, f->grass_density);
    rlEnableVertexAttribute(0);
    SetShaderValue(f->grass, GetShaderLocation(f->grass, "density"),
                   &f->grass_density, SHADER_UNIFORM_INT);
  }
  rlDisableVertexArray();
  rlDisableVertexBuffer();
  if (f->grass_density && (!f->cells || !f->grass_cells))
    return false;
  f->wind_strength = g->wind_strength;
  f->gust_field = GenImagePerlinNoise(256, 256, 0, 0, 4);
  if (!f->grass_indices ||
      !store_texture(&f->textures, wind_map(f->gust_field), &f->gusts))
    return false;
  Image ripples = GenImagePerlinNoise(256, 256, 173, 173, 19);
  Texture2D ripple_map = wind_map(ripples);
  UnloadImage(ripples);
  if (!store_texture(&f->textures, ripple_map, &f->ripples))
    return false;
  SetShaderValue(f->grass, GetShaderLocation(f->grass, "bladeHeight"),
                 &g->grass_height, SHADER_UNIFORM_FLOAT);
  SetShaderValue(f->grass, GetShaderLocation(f->grass, "windStrength"),
                 &g->wind_strength, SHADER_UNIFORM_FLOAT);
  return true;
}

// Mirror the bilinear gust samples from grass.vert at each trunk's root.
static float mirror(float value, int length) {
  float u = fmodf(fabsf(value), 2);
  return Clamp((1 - fabsf(u - 1)) * length - .5f, 0, length - 1);
}

static float wind_sample(Image image, float u, float v) {
  float x = mirror(u, image.width), y = mirror(v, image.height);
  int left = (int)x, top = (int)y;
  int right = left + 1 < image.width ? left + 1 : left;
  int bottom = top + 1 < image.height ? top + 1 : top;
  float a = Lerp(GetImageColor(image, left, top).r,
                 GetImageColor(image, right, top).r, x - left);
  float b = Lerp(GetImageColor(image, left, bottom).r,
                 GetImageColor(image, right, bottom).r, x - left);
  return Lerp(a, b, y - top) / 255;
}

static Matrix sway(const Renderer *f, const Prop *tree, float time) {
  Vector3 p = tree->position;
  float gust = wind_sample(f->gust_field, p.x * .055f - .91f * time * .105f,
                           p.z * .055f - .41f * time * .105f);
  // Trees respond to broad gusts, while grass also follows fast ripples.
  float strength =
      f->wind_strength * (tree->variant == DEAD_TREE ? .006f : .032f);
  float lean = strength * (gust * 2.6f - .95f);
  Matrix shear = MatrixIdentity();
  shear.m4 = .91f * lean;
  shear.m6 = .41f * lean;
  return shear;
}

static void batch(const Renderer *f, const Instance *items, int n,
                  const ViewBounds *bounds, float time, bool inside) {
  const Prop *p = &items->prop;
  Model model = p->kind == ROCK     ? f->rock
                : p->kind == FLOWER ? f->flower
                : p->variant        ? f->trees
                                    : f->fir;
  int mesh = p->kind == TREE && p->variant ? p->variant - 1 : p->variant;
  int object = inside ? 10 : p->kind == TREE ? 1 : 2;
  Shader shader = f->shader;
  Material mat = model.materials[model.meshMaterial[mesh]];
  SetShaderValue(shader, GetShaderLocation(shader, "objectType"), &object,
                 SHADER_UNIFORM_INT);
  Matrix matrices[256];
  int count = 0;
  for (int i = 0; i < n; i++) {
    const Instance *item = items + i;
    const Prop *prop = &item->prop;
    Matrix m = item->transform;
    Vector3 pos = {m.m12, m.m13, m.m14};
    if (!prop->id ||
        !visible(bounds, pos, (p->kind == TREE ? 2.6f : 1.6f) * prop->size,
                 (p->kind == TREE ? 7 : 1) * prop->size * prop->height))
      continue;
    if (p->kind == TREE) {
      Matrix wind = sway(f, prop, time);
      m = MatrixMultiply(m, wind);
    }
    if (prop->interactable ||
        shader.locs[SHADER_LOC_VERTEX_INSTANCETRANSFORM] < 0) {
      if (prop->interactable)
        highlight(shader, 1);
      mat.maps[MATERIAL_MAP_ALBEDO].color = item->tint;
      DrawMesh(model.meshes[mesh], mat, m);
      if (prop->interactable)
        highlight(shader, 0);
      continue;
    }
    // The unused affine row carries the baked tint.
    m.m3 = item->tint.r / 255.f;
    m.m7 = item->tint.g / 255.f;
    m.m11 = item->tint.b / 255.f;
    matrices[count++] = m;
  }
  if (!count)
    return;
  int loc = GetShaderLocation(shader, "instanced");
  mat.maps[MATERIAL_MAP_ALBEDO].color = WHITE;
  SetShaderValue(shader, loc, &(int){1}, SHADER_UNIFORM_INT);
  DrawMeshInstanced(model.meshes[mesh], mat, matrices, count);
  SetShaderValue(shader, loc, &(int){0}, SHADER_UNIFORM_INT);
}
void draw_props(const Renderer *f, const Area *a, const ViewBounds *bounds,
                float time) {
  for (int i = 0; i < a->chunks; i++) {
    Chunk c = a->chunk[i];
    if (!c.count || !visible(bounds, c.center, c.radius, c.height))
      continue;
    for (int j = c.first; j < c.first + c.count;) {
      Instance *v = a->instances + j;
      int n = 1;
      while (n < 256 && j + n < c.first + c.count &&
             v[n].prop.kind == v->prop.kind &&
             v[n].prop.variant == v->prop.variant)
        n++;
      batch(f, v, n, bounds, time, a->cave != NULL);
      j += n;
    }
  }
}
void draw_grass(Renderer *f, const Player *player, float time,
                const ViewBounds *outdoors) {
  if (f->grass_density == 0)
    return;

  Shader shader = f->grass;

  int object = outdoors ? 3 : 7;
  int grid[4] = {(int)floorf(player->rig.position.x) - 11,
                 (int)floorf(player->rig.position.z) - 11, 22, 22};
  if (outdoors) {
    // Project the orthographic rectangle onto y=0, then enclose the rotated
    // footprint in whole world cells so zooming never reseeds a blade.
    Vector3 right = outdoors->right;
    Vector3 dir = Vector3CrossProduct(outdoors->up, right);
    Vector3 center = Vector3Subtract(
        outdoors->center, Vector3Scale(dir, outdoors->center.y / dir.y));
    Vector2 halfSize = {outdoors->half_width,
                        outdoors->half_height / fabsf(dir.y)};
    const float margin = .75f;
    // Quantize only the conservative candidate footprint. The shader
    // still fades each root against the exact moving camera rectangle.
    int coverage[] = {floorf(center.x), floorf(center.z), ceilf(halfSize.x),
                      ceilf(halfSize.y)};
    if (memcmp(f->coverage, coverage, sizeof coverage)) {
      memcpy(f->coverage, coverage, sizeof coverage);
      int limit = f->layout->width * .5f;
      float hx = coverage[2] + margin + 1.6f, hz = coverage[3] + margin + 1.6f;
      int dx = ceilf(fabsf(right.x) * hx + fabsf(right.z) * hz);
      int dz = ceilf(fabsf(right.z) * hx + fabsf(right.x) * hz);
      int count = 0;
      for (int z = fmaxf(-limit, coverage[1] - dz);
           z < fminf(limit, coverage[1] + dz + 1); z++)
        for (int x = fmaxf(-limit, coverage[0] - dx);
             x < fminf(limit, coverage[0] + dx + 1); x++) {
          int u = x - coverage[0], v = z - coverage[1];
          if (fabsf(u * right.x + v * right.z) > hx ||
              fabsf(v * right.x - u * right.z) > hz)
            continue;
          f->cells[count++] = (Vector2){x, z};
        }
      f->cell_count = count;
      rlUpdateVertexBuffer(f->grass_cells, f->cells, count * sizeof(Vector2),
                           0);
    }
    if (!f->cell_count)
      return;
    SetShaderValue(shader, GetShaderLocation(shader, "grassMargin"), &margin,
                   SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, GetShaderLocation(shader, "groundHalfSize"),
                   &halfSize, SHADER_UNIFORM_VEC2);
  }
  SetShaderValue(shader, GetShaderLocation(shader, "grassGrid"), grid,
                 SHADER_UNIFORM_IVEC4);
  const char *names[] = {"gusts",         "ripples", "canopy",     "grassMask",
                         "interiorDepth", "wakeMap", "staticDepth"};
  unsigned ids[] = {
      f->textures.items[f->gusts].id,
      f->textures.items[f->ripples].id,
      f->textures.items[f->canopy].id,
      f->textures
          .items[outdoors ? f->terrain
                          : f->caves[f->layout->active - f->layout->areas].mask]
          .id,
      f->interior_shadow.depth.id,
      f->textures.items[f->mist.texture].id,
      outdoors
          ? f->interior_shadow.depth.id
          : f->caves[f->layout->active - f->layout->areas].shadow.depth.id};
  int slots = sizeof ids / sizeof *ids;
  for (int i = 0; i < slots; i++)
    SetShaderValue(shader, GetShaderLocation(shader, names[i]), &i,
                   SHADER_UNIFORM_INT);
  SetShaderValue(shader, GetShaderLocation(shader, "dungeonTime"), &time,
                 SHADER_UNIFORM_FLOAT);
  Matrix vp = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  SetShaderValueMatrix(shader, GetShaderLocation(shader, "mvp"), vp);
  SetShaderValue(shader, GetShaderLocation(shader, "objectType"), &object,
                 SHADER_UNIFORM_INT);
  SetShaderValue(shader, GetShaderLocation(shader, "time"), &time,
                 SHADER_UNIFORM_FLOAT);
  SetShaderValue(shader, GetShaderLocation(shader, "trail"),
                 &player->rig.travel_trail, SHADER_UNIFORM_VEC2);
  rlEnableShader(shader.id);
  rlEnableVertexArray(f->grass_vao);
  for (int i = 0; i < slots; i++) {
    rlActiveTextureSlot(i);
    rlEnableTexture(ids[i]);
  }
  rlDrawVertexArrayElementsInstanced(
      0, 9, NULL,
      (outdoors ? f->cell_count : grid[2] * grid[3]) * f->grass_density);
  for (int i = slots - 1; i >= 0; i--) {
    rlActiveTextureSlot(i);
    rlDisableTexture();
  }
  rlDisableVertexArray();
  rlDisableShader();
}

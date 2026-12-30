#include "raylib.h"
#include "raymath.h"
#include "world.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cache.h"
enum { NORTH, EAST, SOUTH, WEST };
static const int dx[] = {0, 1, 0, -1};
static const int dz[] = {-1, 0, 1, 0};

static void place(Interior *d, int x, int z) {
  d->sections[d->count] = (Section){.x = x, .z = z};
  d->grid[-z][x + d->side / 2] = ++d->count;
}

static unsigned connections(const Interior *d, int x, int z) {
  unsigned exits = 0;
  for (int i = 0; i < 4; i++)
    if (section_at(d, x + dx[i], z + dz[i]))
      exits |= 1u << i;
  return exits;
}

static void fit_module(Section *s, Matrix entrance) {
  // Same connector order and UV slots as dungeon_modules in tools/assets.py.
  const unsigned masks[] = {1, 3, 5, 7, 15};
  for (int i = 0; i < 5; i++) {
    unsigned mask = masks[i];
    for (int turn = 0; turn < 4; turn++) {
      if (mask == s->exits) {
        s->module = i + (s->room ? 5 : 0);
        Vector3 p = section_center(s);
        Matrix rotation = MatrixRotateY(-turn * PI * .5f);
        Matrix local = MatrixMultiply(rotation, MatrixTranslate(p.x, 0, p.z));
        s->transform = MatrixMultiply(local, entrance);
        s->inverse_rotation = MatrixTranspose(rotation);
        s->torch = Vector3Transform((Vector3){1.24f, 1.58f, -3.66f}, local);
        s->barrel = Vector3Transform((Vector3){-1.87f, 0, -1.35f}, local);
        return;
      }
      mask = ((mask << 1) & 15) | (mask >> 3);
    }
  }
}

static bool fit_sections(Interior *d, const Level *game, Matrix entrance) {
  d->side = game->side;
  int middle = d->side / 2;
  if (game->cells[middle] != 1)
    return false;
  // Visit only authored cells, starting at the surface door.
  place(d, 0, 0);
  for (int i = 0; i < d->count; i++) {
    Section *s = &d->sections[i];
    s->room = game->cells[(-s->z) * d->side + s->x + middle] == 2;
    for (int j = 0; j < 4; j++) {
      int x = s->x + dx[j], z = s->z + dz[j];
      if (section_bounds(d, x, z) &&
          game->cells[(-z) * d->side + x + middle] != 0 && !section_at(d, x, z))
        place(d, x, z);
    }
    s->exits = connections(d, s->x, s->z);
    if (i == 0)
      s->exits |= 1u << SOUTH;
    fit_module(s, entrance);
  }
  for (int z = 0; z < d->side; z++)
    for (int x = 0; x < d->side; x++)
      if (game->cells[(z)*d->side + x] != 0 &&
          (!d->grid[z][x] || (z == 0 && x != middle)))
        return false;
  return true;
}

static bool bind_modules(Interior *d, Model model, bool cached) {
  for (int i = 0; i < model.meshCount; i++) {
    const Mesh *mesh = &model.meshes[i];
    if (!mesh->texcoords)
      return false;
    int slot = (int)roundf(mesh->texcoords[0]);
    if (slot < 0 || slot >= MODULE_MESHES || d->meshes[slot])
      return false;
    d->meshes[slot] = mesh;
    if (cached)
      continue;
    // Each dirt quad is a half-unit square at y=0. Read the actual footprint
    // so a changed wall or bend cannot leave a rectangular invisible barrier.
    for (int t = 0; t < mesh->triangleCount; t++) {
      float x = 0, z = 0;
      bool ground = true;
      for (int k = 0; k < 3; k++) {
        int i = 3 * t + k;
        const float *v =
            mesh->vertices + 3 * (mesh->indices ? mesh->indices[i] : i);
        if (fabsf(v[1]) > .001f)
          ground = false;
        x += v[0];
        z += v[2];
      }
      int col = (int)floorf(9 + x * 2 / 3), row = (int)floorf(9 + z * 2 / 3);
      if (ground && col >= 0 && col < 18 && row >= 0 && row < 18)
        d->floor[slot][row][col] = true;
    }
  }
  return model.meshCount == MODULE_MESHES;
}

bool preview_interior(Interior *d, const Level *l, const char *path) {
  if (d->walk) {
    unload_cavern(d);
    d->side = 0;
  }
  if (l->model[0]) {
    memset(d, 0, sizeof *d);
    return load_cavern(d, l);
  }
  bool ready = d->side != 0;
  memset(d, 0, offsetof(Interior, floor));
  if (!fit_sections(d, l, MatrixIdentity())) {
    d->side = 0;
    return false;
  }
  if (ready)
    return true;
  Model model = LoadModel(path);
  bool ok = IsModelValid(model) && bind_modules(d, model, false);
  UnloadModel(model);
  if (!ok)
    d->side = 0;
  memset(d->meshes, 0, sizeof d->meshes);
  return ok;
}

static Image interior_grass_mask(const Interior *d) {
  int side = d->side * 18;
  Image image = GenImageColor(side, side, BLACK);
  for (int z = 0; z < side; z++)
    for (int x = 0; x < side; x++) {
      float px = (x + .5f) * .5f - side * .25f, pz = .5f - (z + .5f) * .5f;
      if (!floor_at(d, px, pz))
        continue;
      bool edge = false;
      for (int i = 0; i < 4; i++)
        if (!floor_at(d, px + dx[i], pz + dz[i]))
          edge = true;
      if (edge) {
        int h = roundf(128 + floor_height(d, px, pz) * 32);
        ImageDrawPixel(&image, x, z, (Color){255, Clamp(h, 0, 255), 255, 255});
      }
    }
  return image;
}

Image bake_mask(Area *a, Model model, uint32_t key) {
  Level *l = a->source;
  Interior *d = a->cave;
  if (l->model[0]) {
    if (!load_cavern(d, l))
      return (Image){0};
    return interior_grass_mask(d);
  }
  key = digest(key, l->cells, l->side * l->side * sizeof(uint16_t));
  key = digest(key, &a->transform, sizeof(Matrix));
  size_t n = offsetof(Interior, meshes);
  bool hit = cached(l->id, -1, key, d, n);
  if (!hit) {
    memset(d, 0, n);
    if (!fit_sections(d, l, a->transform))
      return (Image){0};
  }
  if (!bind_modules(d, model, hit))
    return (Image){0};
  if (!hit)
    cache(l->id, -1, key, d, n);
  int side = l->side * 18;
  Image mask = GenImageColor(side, side, BLACK);
  if (!cached(l->id, -2, key, mask.data, side * side * sizeof(Color))) {
    UnloadImage(mask);
    mask = interior_grass_mask(d);
    cache(l->id, -2, key, mask.data, side * side * sizeof(Color));
  }
  return mask;
}

static Instance instance(Prop p, Matrix parent) {
  float size = p.size;
  Matrix scale = MatrixScale(size * (1 + .17f * p.variation.x), size * p.height,
                             size * (1 + .16f * p.variation.z));
  Matrix m = MatrixMultiply(scale, MatrixRotateY(p.rotation * DEG2RAD));
  m.m12 = p.position.x;
  m.m14 = p.position.z;
  float hue = Clamp(p.variation.w, -1, 1);
  return (Instance){p,
                    MatrixMultiply(m, parent),
                    {232 + 22 * hue, 244 + 10 * hue, 226 - 26 * hue, 255}};
}

static int group(const void *left, const void *right) {
  const Prop *a = &((const Instance *)left)->prop,
             *b = &((const Instance *)right)->prop;
  return a->kind != b->kind ? a->kind - b->kind : a->variant - b->variant;
}

static int bucket(const Level *l, Prop p) {
  int k = cell_at(l, p.position);
  return l->type == INTERIOR
             ? 0
             : (k / l->side / CHUNK_CELLS) * (l->side / CHUNK_CELLS) +
                   (k % l->side) / CHUNK_CELLS;
}
bool bake_area(Area *a, uint32_t key) {
  Level *l = a->source;
  int n = a->cave ? 1 : l->side / CHUNK_CELLS;
  a->chunks = n * n;
  a->chunk = calloc(a->chunks, sizeof(Chunk));
  if (!a->chunk)
    return false;
  for (int i = 0; i < l->count; i++) {
    Prop p = l->objects[i];
    a->chunk[bucket(l, p)].count += p.kind == ENTRANCE ? 5 : p.kind <= FLOWER;
  }
  int total = 0;
  for (int i = 0; i < a->chunks; i++) {
    Chunk *c = a->chunk + i;
    c->first = total;
    total += c->count;
    c->count = 0;
    float size = l->side * l->cell / n;
    c->center =
        (Vector3){(i % n + .5f - n * .5f) * size, 0,
                  a->cave ? .5f - size * .5f : (n * .5f - i / n - .5f) * size};
    c->radius = size * .71f;
  }
  a->instances = calloc(total + 1, sizeof(Instance));
  if (!a->instances)
    return false;
  for (int i = 0; i < l->count; i++) {
    Prop p = l->objects[i];
    Chunk *c = &a->chunk[bucket(l, p)];
    if (p.kind <= FLOWER)
      a->instances[c->first + c->count++].prop = p;
    if (p.kind != ENTRANCE)
      continue;
    // Invisible colliders around the opening. ID zero is reserved for them.
    const float rocks[][4] = {{-1.36f, -.19f, .64f, 1.81f},
                              {1.31f, -.21f, .62f, 1.96f},
                              {-1.13f, -1.12f, .89f, 2.22f},
                              {1.13f, -1.12f, .84f, 2.14f},
                              {0, -1.7f, .98f, 2.58f}};
    for (int j = 0; j < 5; j++) {
      const float *r = rocks[j];
      Vector3 off = Vector3Transform((Vector3){r[0], 0, r[1]},
                                     MatrixRotateY(p.rotation * DEG2RAD));
      a->instances[c->first + c->count++].prop =
          (Prop){.position = Vector3Add(p.position, off),
                 .kind = ROCK,
                 .size = r[2],
                 .height = r[3] / r[2]};
    }
  }
  for (int i = 0; i < a->chunks; i++) {
    Chunk *c = a->chunk + i;
    if (!c->count)
      continue;
    Instance *batch = a->instances + c->first;
    size_t bytes = sizeof(Instance) * c->count;
    uint32_t input =
        digest(digest(key, &a->transform, sizeof(Matrix)), batch, bytes);
    // Read into scratch so a damaged cache cannot overwrite the input.
    Instance *temp = malloc(bytes);
    if (temp && cached(l->id, 10000 + i, input, temp, bytes))
      memcpy(batch, temp, bytes);
    else {
      for (int j = 0; j < c->count; j++)
        batch[j] = instance(batch[j].prop, a->transform);
      qsort(batch, c->count, sizeof(Instance), group);
      cache(l->id, 10000 + i, input, batch, bytes);
    }
    free(temp);
    for (int j = 0; j < c->count; j++) {
      Prop p = batch[j].prop;
      c->radius = fmaxf(c->radius,
                        Vector3Distance(p.position, c->center) + 2.6f * p.size);
      c->height = fmaxf(c->height, 7 * p.size * p.height);
    }
    c->center = Vector3Transform(c->center, a->transform);
  }
  return true;
}
// Bake solid height, canopy top, and contact occlusion into a local field.
// The lighting shader traces this field instead of iterating over every prop.
static void stamp(Image image, Prop prop, bool tree) {
  float scale = 8;
  float cx = image.width * .5f + prop.position.x * scale;
  float cz = image.height * .5f + prop.position.z * scale;
  float radius = prop.size * scale;
  int bounds = (int)ceilf(radius * 2.2f);
  for (int z = (int)cz - bounds; z <= cz + bounds; ++z) {
    for (int x = (int)cx - bounds; x <= cx + bounds; ++x) {
      if (x < 0 || z < 0 || x >= image.width || z >= image.height)
        continue;
      Color *pixel = &((Color *)image.data)[z * image.width + x];
      float r = hypotf(x + .5f - cx, z + .5f - cz) / radius;
      float height = prop.size * prop.height;
      float solid = tree ? (r < .23f ? 5.6f * height : 0)
                         : height * sqrtf(fmaxf(0, 1 - r * r));
      float crown = 0;
      if (tree && prop.variant != DEAD_TREE)
        crown = height * (6.5f - 3.1f * r + .36f * sinf(x * 2 + z * .7f));
      pixel->r = fmaxf(pixel->r, Clamp(solid * 16, 0, 255));
      pixel->g = fmaxf(pixel->g, Clamp(crown * 16, 0, 255));
      pixel->b =
          fmaxf(pixel->b, 255 * Clamp(1 - r / (tree ? .95f : 1.48f), 0, 1));
    }
  }
}

typedef struct {
  Color canopy[128][128], terrain[CHUNK_CELLS][CHUNK_CELLS];
} Tile;
static Color ground(const Level *l, int x, int z) {
  int id = l->cells[z * l->side + x];
  if (!id)
    return BLANK;
  bool near = false;
  if (id == 1)
    for (int j = z - 5; j <= z + 5 && !near; j++)
      for (int i = x - 5; i <= x + 5; i++) {
        if (i >= 0 && i < l->side && j >= 0 && j < l->side &&
            l->cells[j * l->side + i] == 2) {
          near = true;
          break;
        }
      }
  static const unsigned colors[][4] = {
      {0x478055, 0x56884b, 0x407854, 0x729449},
      {0x245855, 0x296052, 0x346752, 0x295548},
      {0xba7958, 0xc58d64, 0xb98a67, 0xb17b62},
      {0x636366, 0x686569, 0x616365, 0x666367},
      {0x777777, 0x777777, 0x777777, 0x777777}};
  unsigned k = (unsigned)(z * l->side + x) * 2654435761u;
  unsigned rgb = colors[near ? 0 : id][k >> 30];
  return (Color){rgb >> 16, rgb >> 8, rgb, id == 1 ? 255 : id == 4 ? 64 : 128};
}

bool bake_field(Layout *w, Image *field, Image *terrain) {
  Area *a = w->surface;
  Level *l = a->source;
  int n = l->side;
  *field = GenImageColor(n * 4, n * 4, BLACK);
  *terrain = GenImageColor(n, n, BLANK);
  if (!field->data || !terrain->data)
    return false;
  Tile tile;
  for (int i = 0; i < a->chunks; i++) {
    int x = i % (n / CHUNK_CELLS) * CHUNK_CELLS,
        z = i / (n / CHUNK_CELLS) * CHUNK_CELLS;
    Vector3 center = a->chunk[i].center;
    uint32_t key = digest(a->key, &center, sizeof center);
    Vector3 doors[MAX_LEVELS];
    int count = 0;
    for (int j = 0; j < w->scene->count; j++) {
      Area *area = w->areas + j;
      if (!area->cave)
        continue;
      Vector3 offset = Vector3Subtract(
          (Vector3){area->transform.m12, 0, area->transform.m14}, center);
      if (fabsf(offset.x) < 12 && fabsf(offset.z) < 12)
        doors[count++] = offset;
    }
    key = digest(key, doors, count * sizeof(Vector3));
    // Include the path fringe and every crown overlapping this tile.
    int left = x > 0 ? x - 5 : x,
        right = x + CHUNK_CELLS < n ? x + CHUNK_CELLS + 5 : n;
    for (int j = z - 5; j < z + CHUNK_CELLS + 5; j++)
      if (j >= 0 && j < n)
        key = digest(key, l->cells + j * n + left,
                     (right - left) * sizeof(uint16_t));
    for (int j = 0; j < a->chunks; j++) {
      Chunk c = a->chunk[j];
      if (c.count && Vector3Distance(c.center, center) < c.radius + 12)
        key = digest(key, a->instances + c.first, c.count * sizeof(Instance));
    }
    if (!cached(l->id, i, key, &tile, sizeof tile)) {
      memset(&tile, 0, sizeof tile);
      Image block = {tile.canopy, 128, 128, 1,
                     PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
      for (int j = 0; j < a->chunks; j++) {
        Chunk c = a->chunk[j];
        if (Vector3Distance(c.center, center) >= c.radius + 12)
          continue;
        for (int k = c.first; k < c.first + c.count; k++) {
          Prop p = a->instances[k].prop;
          if (!p.id || p.kind == FLOWER)
            continue;
          p.position = Vector3Subtract(p.position, center);
          if (fabsf(p.position.x) < 8 + 2.2f * p.size &&
              fabsf(p.position.z) < 8 + 2.2f * p.size)
            stamp(block, p, p.kind == TREE);
        }
      }
      for (int r = 0; r < CHUNK_CELLS; r++)
        for (int t = 0; t < CHUNK_CELLS; t++)
          tile.terrain[r][t] = ground(l, x + t, z + r);
      // The fourth channel stores proximity to the nearest entrance.
      // Mist and grass use the same field even when two doors share a view.
      for (int j = 0; j < count; j++)
        for (int row = 0; row < 128; row++)
          for (int col = 0; col < 128; col++) {
            float d = hypotf((col + .5f) / 8 - 8 - doors[j].x,
                             (row + .5f) / 8 - 8 - doors[j].z);
            Color *pixel = &tile.canopy[row][col];
            pixel->a = fmaxf(pixel->a, 255 * (1 - d * .25f));
          }
      cache(l->id, i, key, &tile, sizeof tile);
    }
    for (int r = 0; r < CHUNK_CELLS; r++)
      memcpy((Color *)terrain->data + (z + r) * n + x, tile.terrain[r],
             sizeof tile.terrain[r]);
    for (int r = 0; r < 128; r++)
      memcpy((Color *)field->data + ((n - z - CHUNK_CELLS) * 4 + r) * n * 4 +
                 x * 4,
             tile.canopy[r], sizeof tile.canopy[r]);
  }
  return true;
}

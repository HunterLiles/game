#include "level.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
// Avoid the Win32 Rectangle and CloseWindow declarations.
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *,
                                                unsigned long);
#define MOVEFILE_REPLACE_EXISTING 1
#endif

// Only persistence and the editor include detached layouts.
Level *stored_level(Scene *s, int index) {
  return index < s->count ? &s->levels[index] : &s->detached[index - s->count];
}
Level *find_level(Scene *s, uint32_t id) {
  for (int i = 0; i < s->count; i++)
    if (s->levels[i].id == id)
      return &s->levels[i];
  return NULL;
}
Prop *find_object(Level *l, uint32_t id) {
  if (l)
    for (int i = 0; i < l->count; i++)
      if (l->objects[i].id == id)
        return &l->objects[i];
  return NULL;
}
Prop *add_object(Level *l, Prop p) {
  if (l->count >= MAX_OBJECTS)
    return NULL;
  Prop *next = realloc(l->objects, (l->count + 1) * sizeof *next);
  if (!next)
    return NULL;
  l->objects = next;
  if (!p.id) {
    p.id = 1;
    for (int i = 0; i < l->count; i++)
      if (next[i].id >= p.id)
        p.id = next[i].id + 1;
    if (p.id > MAX_OBJECTS) {
      bool used[MAX_OBJECTS + 1] = {0};
      for (int i = 0; i < l->count; i++)
        used[next[i].id] = true;
      for (p.id = 1; used[p.id]; p.id++) {
      }
    }
  }
  next[l->count] = p;
  return &next[l->count++];
}
bool new_level(Level *l, uint32_t id, LevelType type, int side) {
  if (!id || id > 9999 ||
      (type == SURFACE
           ? side < 32 || side > 1024 || side % 32
           : type != INTERIOR || side < 3 || side > 31 || !(side & 1)))
    return false;
  *l = (Level){.id = id,
               .type = type,
               .side = side,
               .cell = type == INTERIOR ? SECTION_SIZE : .5f};
  l->cells = calloc(side * side, sizeof *l->cells);
  return l->cells != NULL;
}
bool copy_level(Level *dst, const Level *src) {
  if (!new_level(dst, src->id, src->type, src->side))
    return false;
  memcpy(dst->model, src->model, sizeof dst->model);
  memcpy(dst->cells, src->cells, src->side * src->side * sizeof *src->cells);
  if (src->count) {
    dst->objects = malloc(src->count * sizeof(Prop));
    if (!dst->objects) {
      free_level(dst);
      return false;
    }
    memcpy(dst->objects, src->objects, src->count * sizeof(Prop));
    dst->count = src->count;
  }
  return true;
}
void free_level(Level *l) {
  free(l->cells);
  free(l->objects);
  *l = (Level){0};
}
void free_scene(Scene *s) {
  for (int i = 0; i < s->count; i++)
    free_level(&s->levels[i]);
  for (int i = 0; i < s->detached_count; i++)
    free_level(&s->detached[i]);
  free(s->detached);
  *s = (Scene){0};
}

// Rows run north (-Z). Interior coordinates are relative to the return arch.
Vector3 cell_center(const Level *l, int x, int row) {
  float half = l->side * l->cell * .5f;
  return (Vector3){(x + .5f) * l->cell - half, 0,
                   (l->type == INTERIOR ? .5f : half) - (row + .5f) * l->cell};
}
int cell_at(const Level *l, Vector3 p) {
  float half = l->side * l->cell * .5f;
  float x = (p.x + half) / l->cell,
        z = ((l->type == INTERIOR ? .5f : half) - p.z) / l->cell;
  if (!(x >= 0 && x < l->side && z >= 0 && z < l->side))
    return -1;
  return (int)z * l->side + (int)x;
}

bool connected(const Level *l, bool *seen) {
  int n = l->side, queue[31 * 31] = {n / 2}, tail = 1;

  if (l->cells[n / 2] != 1)
    return false;
  seen[n / 2] = true;
  for (int i = 0; i < tail; i++) {
    int k = queue[i];
    int neighbors[] = {k - n, k + n, k % n ? k - 1 : -1,
                       (k + 1) % n ? k + 1 : -1};
    for (int j = 0; j < 4; j++) {
      int a = neighbors[j];
      if (a >= 0 && a < n * n && !seen[a] && l->cells[a]) {
        seen[a] = true;
        queue[tail++] = a;
      }
    }
  }
  bool ok = true;
  for (int k = 0; k < n * n; k++) {
    if (k < n && k != n / 2)
      seen[k] = false;
    if (l->cells[k] && !seen[k])
      ok = false;
  }
  if (!ok)
    return false;
  return true;
}

static bool model_valid(const char *path) {
  if (!IsFileExtension(path, ".glb"))
    return false;
  FILE *file = fopen(path, "rb");
  if (!file)
    return false;
  unsigned char header[12];
  bool valid =
      fread(header, 1, 12, file) == 12 && !memcmp(header, "glTF\2\0\0\0", 8);
  fclose(file);
  if (!valid)
    return false;
  uint32_t size = header[8] | header[9] << 8 | header[10] << 16 |
                  (uint32_t)header[11] << 24;
  return size > 20 && size == (uint32_t)GetFileLength(path);
}

bool valid_placement(const Level *l, const Prop *p) {
  int k = cell_at(l, p->position);
  if (k < 0 || (!l->model[0] && !l->cells[k]))
    return false;
  if (p->kind != START && p->kind != SKELETON && p->kind != ENTRANCE)
    return true;
  if (l->type == INTERIOR && p->position.z > -1.8f)
    return false;
  float margin = p->kind == ENTRANCE ? 1.5f : .23f;
  for (int x = -1; x <= 1; x += 2)
    for (int z = -1; z <= 1; z += 2) {
      Vector3 v = {p->position.x + x * margin, 0, p->position.z + z * margin};
      k = cell_at(l, v);
      if (k < 0 || (!l->model[0] && !l->cells[k]))
        return false;
    }
  return true;
}

#define FAIL(...)                                                              \
  do {                                                                         \
    snprintf(error, 256, __VA_ARGS__);                                         \
    return false;                                                              \
  } while (0)
bool validate_scene(Scene *s, char error[256]) {
  Level *root = find_level(s, s->start);
  if (!root || root->type != SURFACE)
    FAIL("Missing starting surface");
  for (int i = 0; i < ASSET_COUNT; i++)
    if (!model_valid(s->assets[i]))
      FAIL("Missing or invalid model %.127s", s->assets[i]);
  bool used[10000] = {0};
  for (int i = 0; i < s->count + s->detached_count; i++) {
    Level *l = stored_level(s, i);
    bool detached = i >= s->count;
    if (!l->id || l->id > 9999 || (detached && l->type != INTERIOR))
      FAIL("Invalid level %u", l->id);
    if (used[l->id])
      FAIL("Duplicate level %u", l->id);
    used[l->id] = true;
    int n = l->side;
    for (int k = 0; k < n * n; k++)
      if (l->cells[k] > (l->type == INTERIOR ? 2 : 4))
        FAIL("Level %u invalid tile at %d,%d", l->id, k % n, k / n);
    if (l->model[0] && (l->type != INTERIOR || !model_valid(l->model)))
      FAIL("Invalid interior model for level %u", l->id);
    if (!detached && l->type == INTERIOR && !l->model[0] &&
        !connected(l, (bool[31 * 31]){0}))
      FAIL("Level %u needs connected rooms and a central entry", l->id);
    int starts = 0, exits = 0;
    const int variants[] = {
        4, ROCK_VARIANTS, FLOWER_VARIANTS, 1, LOADOUT_COUNT, 1, 1};
    unsigned char ids[MAX_OBJECTS + 1] = {0};
    for (int j = 0; j < l->count; j++) {
      Prop *p = &l->objects[j];
      if (!p->id || p->id > MAX_OBJECTS || ids[p->id]++ ||
          p->kind >= KIND_COUNT || p->variant >= variants[p->kind] ||
          (detached ? cell_at(l, p->position) < 0 : !valid_placement(l, p)) ||
          !(p->size > 0 && p->size <= 8 && p->height > 0 && p->height <= 8) ||
          !(p->variation.x >= -1 && p->variation.x <= 1 &&
            p->variation.z >= -1 && p->variation.z <= 1) ||
          !isfinite(p->rotation) || !isfinite(p->variation.x) ||
          !isfinite(p->variation.y) || !isfinite(p->variation.z) ||
          !isfinite(p->variation.w))
        FAIL("Level %u invalid placement #%u at %.2f, %.2f", l->id, p->id,
             p->position.x, p->position.z);
      starts += p->kind == START;
      exits += p->kind == EXIT;
      if (p->kind == ENTRANCE || p->kind == EXIT) {
        bool door = p->kind == ENTRANCE;
        if (door != (l->type == SURFACE) ||
            (!door && (p->position.x != 0 || p->position.z != 0)))
          FAIL("Level %u invalid portal #%u", l->id, p->id);
        int matches = 0;
        for (int a = 0; a < s->links; a++) {
          Link b = s->link[a];
          matches += door ? (b.from == l->id && b.door == p->id)
                          : (b.to == l->id && b.exit == p->id);
        }
        if (matches != (detached ? 0 : 1))
          FAIL("Level %u portal #%u needs exactly one link", l->id, p->id);
      }
    }
    if (starts != (l->type == SURFACE) || exits != (l->type == INTERIOR))
      FAIL("Level %u needs one %s", l->id,
           l->type == SURFACE ? "player start" : "return");
  }
  for (int i = 0; i < s->links; i++) {
    Link b = s->link[i];
    Prop *door = find_object(find_level(s, b.from), b.door),
         *exit = find_object(find_level(s, b.to), b.exit);
    if (!door || !exit || door->kind != ENTRANCE || exit->kind != EXIT)
      FAIL("Broken link %u to %u", b.from, b.to);
  }
  error[0] = 0;
  return true;
}

// All persisted numbers use explicit little-endian fields. Never serialize
// pointers, padding, native enums or GPU handles.
typedef struct {
  FILE *f;
  bool writing, failed;
} Stream;
static void bytes(Stream *s, void *p, size_t n) {
  if (!s->failed &&
      (s->writing ? fwrite(p, 1, n, s->f) : fread(p, 1, n, s->f)) != n)
    s->failed = true;
}
static uint32_t number(Stream *s, uint32_t v, int n) {
  unsigned char b[4] = {0};
  if (s->writing)
    for (int i = 0; i < n; i++)
      b[i] = v >> (8 * i);
  bytes(s, b, n);
  return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}
static float real(Stream *s, float v) {
  uint32_t bits;
  memcpy(&bits, &v, 4);
  bits = number(s, bits, 4);
  memcpy(&v, &bits, 4);
  return v;
}
static uint32_t header(Stream *s, const char *tag, uint32_t latest) {
  char magic[4];
  memcpy(magic, tag, 4);
  bytes(s, magic, 4);
  return !memcmp(magic, tag, 4) ? number(s, latest, 4) : 0;
}
static bool level_data(Stream *s, Level *l) {
  unsigned version = header(s, "LEVL", l->model[0] ? 2 : 1);
  if (!version || version > 2 || number(s, l->id, 4) != l->id)
    return false;
  uint32_t type = number(s, l->type, 4), side = number(s, l->side, 4);
  float cell = real(s, l->cell);
  uint32_t count = number(s, l->count, 4);
  if (count > MAX_OBJECTS || side > 1024 || type > INTERIOR)
    return false;
  if (!s->writing) {
    if (!new_level(l, l->id, type, side) || cell != l->cell)
      return false;
    if (count && !(l->objects = calloc(count, sizeof(Prop))))
      return false;
    l->count = count;
  }
  if (version == 2) {
    bytes(s, l->model, sizeof l->model);
    if (type != INTERIOR || !l->model[0] ||
        !memchr(l->model, 0, sizeof l->model))
      return false;
  } else {
    for (int i = 0; i < l->side * l->side; i++)
      l->cells[i] = number(s, l->cells[i], 2);
  }
  for (int i = 0; i < l->count; i++) {
    Prop *p = &l->objects[i];
    p->id = number(s, p->id, 4);
    p->kind = number(s, p->kind, 2);
    p->variant = number(s, p->variant, 2);
    p->position.x = real(s, p->position.x);
    p->position.z = real(s, p->position.z);
    p->size = real(s, p->size);
    p->rotation = real(s, p->rotation);
    p->height = real(s, p->height);
    p->variation.x = real(s, p->variation.x);
    p->variation.y = real(s, p->variation.y);
    p->variation.z = real(s, p->variation.z);
    p->variation.w = real(s, p->variation.w);
    uint32_t flag = number(s, p->interactable, 1);
    if (flag > 1)
      return false;
    p->interactable = flag;
  }
  return !s->failed;
}
static bool scene_data(Stream *s, Scene *scene) {
  uint32_t version = header(s, "SCNE", scene->detached_count ? 4 : 3);
  if (!version || version > 4)
    return false;
  scene->start = number(s, scene->start, 4);
  uint32_t n = number(s, scene->count, 4), m = number(s, scene->links, 4);
  if (!n || n > MAX_LEVELS || m > MAX_LEVELS)
    return false;
  scene->count = n;
  scene->links = m;
  // Version one predates the separate mage outfit.
  if (version == 1)
    strcpy(scene->assets[MAGE_MODEL], "assets/models/skeleton_mage.glb");
  if (version < 3)
    strcpy(scene->assets[MACE_MODEL], "assets/models/mace.glb");
  int assets = version == 1   ? MAGE_MODEL
               : version == 2 ? MACE_MODEL
                              : ASSET_COUNT;
  for (int i = 0; i < assets; i++) {
    bytes(s, scene->assets[i], 128);
    if (!memchr(scene->assets[i], 0, 128))
      return false;
  }
  for (int i = 0; i < scene->count; i++) {
    Level *l = &scene->levels[i];
    l->id = number(s, l->id, 4);
  }
  for (int i = 0; i < scene->links; i++) {
    Link *b = &scene->link[i];
    b->from = number(s, b->from, 4);
    b->door = number(s, b->door, 4);
    b->to = number(s, b->to, 4);
    b->exit = number(s, b->exit, 4);
  }
  if (version >= 4) {
    uint32_t count = number(s, scene->detached_count, 4);
    if (!count || count > 9999 - n)
      return false;
    if (!s->writing) {
      scene->detached = calloc(count, sizeof(Level));
      if (!scene->detached)
        return false;
      scene->detached_count = count;
    }
    for (int i = 0; i < scene->detached_count; i++) {
      Level *l = &scene->detached[i];
      l->id = number(s, l->id, 4);
    }
  }
  return !s->failed;
}
static bool transfer(const char *path, bool writing, Scene *scene, Level *l) {
  Stream s = {.f = fopen(path, writing ? "wb" : "rb"), .writing = writing};
  if (!s.f)
    return false;
  bool ok = l ? level_data(&s, l) : scene_data(&s, scene);
  if (!writing && (fgetc(s.f) != EOF || ferror(s.f)))
    ok = false;
  if (fclose(s.f))
    ok = false;
  return ok;
}

static bool publish(const char *temp, const char *path) {
#ifdef _WIN32
  return MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING);
#else
  return rename(temp, path) == 0;
#endif
}
bool read_scene(Scene *s, const char *path, bool include_detached,
                char error[256]) {
  *s = (Scene){0};
  if (!transfer(path, false, s, NULL))
    FAIL("Invalid scene %.200s", path);
  if (!include_detached) {
    free(s->detached);
    s->detached = NULL;
    s->detached_count = 0;
  }
  for (int i = 0; i < s->count + s->detached_count; i++) {
    Level *l = stored_level(s, i);
    if (!transfer(TextFormat("assets/levels/%04u.level", l->id), false, s, l))
      FAIL("Invalid level %04u", l->id);
  }
  return validate_scene(s, error);
}
bool save_scene(Scene *s, const char *path, char error[256]) {
  if (!validate_scene(s, error))
    return false;
  // Stage all files before replacing any originals. Each rename is atomic.
  int total = s->count + s->detached_count;
  struct File {
    char dest[512], temp[520];
  };
  struct File *files = calloc(total + 1, sizeof *files);
  if (!files)
    FAIL("Cannot allocate save paths");
  int staged = 0, published = 0;
  for (; staged <= total; staged++) {
    Level *l = staged < total ? stored_level(s, staged) : NULL;
    struct File *file = files + staged;
    snprintf(file->dest, sizeof file->dest, "%s",
             l ? TextFormat("assets/levels/%04u.level", l->id) : path);
    snprintf(file->temp, sizeof file->temp, "%s.tmp", file->dest);
    if (!transfer(file->temp, true, s, l)) {
      snprintf(error, 256, "Cannot write %.200s", file->dest);
      remove(file->temp);
      break;
    }
  }
  if (staged == total + 1) {
    for (; published < staged; published++) {
      struct File *file = files + published;
      if (!publish(file->temp, file->dest)) {
        snprintf(error, 256, "Cannot replace %.200s", file->dest);
        break;
      }
    }
  }
  for (int i = published; i < staged; i++)
    remove(files[i].temp);
  free(files);
  return published == total + 1;
}

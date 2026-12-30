#pragma once
#include "config.h"
#include "raylib.h"
#include <stdint.h>

enum {
  MAX_LEVELS = 64,
  MAX_OBJECTS = 65535,
  CHUNK_CELLS = 32,
  SECTION_SIZE = 9,
  MODULE_MESHES = 10,
  FLOWER_VARIANTS = 4,
  ROCK_VARIANTS = 12,
  DEAD_TREE = 3
};
#define CAVE_VISIBILITY 11.0f
typedef enum { SURFACE, INTERIOR } LevelType;
typedef enum {
  TREE,
  ROCK,
  FLOWER,
  START,
  SKELETON,
  ENTRANCE,
  EXIT,
  KIND_COUNT
} ObjectKind;
typedef enum {
  UNARMED,
  SWORD,
  SWORD_SHIELD,
  RANDOM_GEAR,
  MAGE,
  MACE,
  MACE_SHIELD,
  LOADOUT_COUNT
} Loadout;
typedef enum {
  BODY_MODEL,
  ROBE_MODEL,
  HAT_MODEL,
  STAFF_MODEL,
  SKULL_MODEL,
  SWORD_MODEL,
  SHIELD_MODEL,
  CAVE_MODEL,
  MODULE_MODEL,
  FIR_MODEL,
  TREE_MODEL,
  FLOWER_MODEL,
  ROCK_MODEL,
  SPELL_MODEL,
  MAGE_MODEL,
  MACE_MODEL,
  ASSET_COUNT
} Asset;
typedef struct {
  uint32_t id;
  uint16_t kind, variant;
  Vector3 position;
  float size, rotation, height;
  Vector4 variation;
  bool interactable;
} Prop;
typedef struct {
  uint32_t id;
  LevelType type;
  int side;
  float cell;
  char model[128]; // Optional whole-level interior mesh.
  uint16_t *cells;
  Prop *objects;
  int count;
} Level;
typedef struct {
  uint32_t from, door, to, exit;
} Link;
typedef struct {
  char assets[ASSET_COUNT][128];
  uint32_t start;
  int count, links;
  Level levels[MAX_LEVELS];
  Link link[MAX_LEVELS];
  Level *detached;
  int detached_count;
} Scene;
Level *stored_level(Scene *s, int index);
Level *find_level(Scene *s, uint32_t id);
Prop *find_object(Level *l, uint32_t id);
Prop *add_object(Level *l, Prop p);
bool new_level(Level *l, uint32_t id, LevelType type, int side);
bool copy_level(Level *dst, const Level *src);
void free_level(Level *l);
void free_scene(Scene *s);
Vector3 cell_center(const Level *l, int x, int row);
int cell_at(const Level *l, Vector3 p);
bool validate_scene(Scene *s, char error[256]);
bool read_scene(Scene *s, const char *path, bool include_detached,
                char error[256]);
bool save_scene(Scene *s, const char *path, char error[256]);
bool valid_placement(const Level *l, const Prop *p);
bool connected(const Level *l, bool *seen);

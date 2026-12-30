#pragma once
#include "enemy.h"
typedef struct {
  int x, z;
  unsigned exits;
  bool room;
  int module;
  Matrix transform;
  Matrix inverse_rotation;
  Vector3 torch, barrel; // Interior coordinates, before the entrance rotation.
} Section;

typedef struct {
  // Zero is empty. Other values are one-based indices into sections.
  int side, grid[31][31];
  Section sections[31 * 31];
  int count;
  bool floor[MODULE_MESHES][18][18];
  const Mesh *meshes[MODULE_MESHES];
  // Whole-level meshes use one continuous half-unit floor, in cave space.
  Model model;
  bool *walk;
  float *heights;
  Vector3 lights[12];
  int light_count;
} Interior;

typedef struct {
  Prop prop;
  Matrix transform;
  Color tint;
} Instance;
typedef struct {
  Vector3 center;
  float radius, height;
  int first, count;
} Chunk;
typedef struct Navigation Navigation;
typedef struct {
  Navigation *nav;
  float last_active;
  Level *source;
  uint32_t key;
  Matrix transform, inverse;
  Interior *cave;
  Enemy *enemies;
  int count, capacity;
  bool following;
  Instance *instances;
  int chunks;
  Chunk *chunk;
} Area;
typedef struct {
  Scene *scene;
  Area areas[MAX_LEVELS], *active, *surface;
  Prop start;
  float width;
} Layout;
// Conservative bounds in the fixed orthographic camera's screen plane.
typedef struct {
  Vector3 center, right, up;
  float half_width, half_height;
} ViewBounds;

bool visible(const ViewBounds *bounds, Vector3 position, float radius,
             float height);

bool load_world(Layout *layout, Scene *scene, const GameConfig *game);
void unload_world(Layout *layout);
Vector3 move_on_ground(Vector3 p, Vector3 delta, Layout *layout,
                       float *passage);
Vector3 move_local(const Area *area, Vector3 p, Vector3 delta);
float trace_cavern(const Area *area, Ray ray, float distance, float radius);
float trace_interior(const Interior *d, Ray ray, float distance, float radius);
bool build_navigation(Area *area);
void begin_navigation(Navigation *nav);
void free_navigation(Navigation *nav);
Vector3 approach_step(Area *area, const Enemy *e, Vector3 from, Vector3 target,
                      const GameConfig *game, float dt, float stop);
Vector3 pursuit_step(Area *area, Enemy *e, Vector3 from, Vector3 target,
                     const GameConfig *game, float dt);

bool bake_area(Area *area, uint32_t key);
Image bake_mask(Area *area, Model modules, uint32_t key);
bool bake_field(Layout *layout, Image *field, Image *terrain);
bool preview_interior(Interior *d, const Level *l, const char *path);
bool section_bounds(const Interior *d, int x, int z);
const Section *section_at(const Interior *d, int x, int z);
Vector3 section_center(const Section *s);
bool fits(const Interior *d, Vector3 p);
bool load_cavern(Interior *d, const Level *l);
void unload_cavern(Interior *d);
float floor_height(const Interior *d, float x, float z);
float ground_height(const Area *area, Vector3 world);
bool floor_at(const Interior *d, float x, float z);
uint32_t asset_key(const Scene *scene);

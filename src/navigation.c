#include "player.h"
#include "raylib.h"
#include "raymath.h"
#include <stdlib.h>

// Static half-unit cells. A narrow gap can admit sight but not a body.
enum { SIGHT = 1, WALK = 2 };
struct Navigation {
  Level grid;
  int *next, *queue;
  int goal, head, tail, budget;
};

static int cell(const Navigation *nav, Vector3 p) {
  return cell_at(&nav->grid, p);
}
static Vector3 center(const Navigation *nav, int k) {
  int n = nav->grid.side;
  return cell_center(&nav->grid, k % n, k / n);
}

bool build_navigation(Area *a) {
  Navigation *nav = a->nav = calloc(1, sizeof *nav);
  if (!nav)
    return false;
  int n = a->source->side * (a->cave ? 18 : 1);
  nav->grid = (Level){.side = n, .type = a->source->type, .cell = .5f};
  nav->goal = -1;
  nav->grid.cells = calloc(n * n, sizeof(uint16_t));
  nav->next = calloc(n * n, sizeof(int));
  nav->queue = malloc(n * n * sizeof(int));
  if (!nav->grid.cells || !nav->next || !nav->queue)
    return false;
  for (int k = 0; k < n * n; k++) {
    Vector3 p = center(nav, k);
    if (a->cave ? !floor_at(a->cave, p.x, p.z) : !a->source->cells[k])
      continue;
    nav->grid.cells[k] = SIGHT;
    if (!a->cave || fits(a->cave, p))
      nav->grid.cells[k] |= WALK;
  }
  // Stamp the same trunk and rock footprints used by movement. Low stones
  // block a step but leave a clear view at eye height.
  for (int i = 0; i < a->chunks; i++) {
    Chunk c = a->chunk[i];
    for (int j = c.first; j < c.first + c.count; j++) {
      Prop p = a->instances[j].prop;
      p.position.y = 0;
      bool tree = p.kind == TREE;
      float height = p.height * p.size;
      if (!tree && (p.kind != ROCK || height < .32f))
        continue;
      float radius = tree ? .44f * p.size : .85f * p.size;
      float clearance = radius + (tree ? .34f : .24f);
      int k = cell(nav, p.position);
      if (k < 0)
        continue;
      int r = ceilf(clearance * 2) + 1;
      for (int y = k / n - r; y <= k / n + r; y++)
        for (int x = k % n - r; x <= k % n + r; x++) {
          if (x < 0 || y < 0 || x >= n || y >= n)
            continue;
          int b = y * n + x;
          float d = Vector3Distance(center(nav, b), p.position);
          if (d < clearance)
            nav->grid.cells[b] &= ~WALK;
          if ((tree || height >= 1.15f) && d < radius + .1f)
            nav->grid.cells[b] &= ~SIGHT;
        }
    }
  }
  return true;
}
// Share a per-frame budget even if the target is unreachable on a large map.
void begin_navigation(Navigation *nav) {
  if (nav)
    nav->budget = 4096;
}

void free_navigation(Navigation *nav) {
  if (!nav)
    return;
  free(nav->grid.cells);
  free(nav->next);
  free(nav->queue);
  free(nav);
}

// Traverse every crossed cell, including both neighbors at exact corners.
static bool clear_line(const Navigation *nav, Vector3 a, Vector3 b, int flag) {
  int k = cell(nav, a), end = cell(nav, b), n = nav->grid.side;
  if (k < 0 || end < 0)
    return false;
  const uint16_t *cells = nav->grid.cells;
  float dx = b.x - a.x, dz = b.z - a.z;
  int sx = dx > 0 ? 1 : -1, sz = dz > 0 ? -n : n;
  Vector3 p = center(nav, k);
  float tx = dx ? (p.x + sx * .25f - a.x) / dx : INFINITY;
  float tz = dz ? (p.z + (dz > 0 ? .25f : -.25f) - a.z) / dz : INFINITY;
  float stepX = dx ? .5f / fabsf(dx) : INFINITY,
        stepZ = dz ? .5f / fabsf(dz) : INFINITY;
  while (cells[k] & flag) {
    if (k == end)
      return true;
    if (k % n == end % n || (k / n != end / n && tz < tx)) {
      k += sz;
      tz += stepZ;
    } else {
      if (tx == tz && k / n != end / n && !(cells[k + sz] & flag))
        return false;
      k += sx;
      tx += stepX;
    }
  }
  return false;
}

// Keep the footprint inside the corridor when skipping waypoints. The cave
// walk grid already includes the larger clearance around cave walls.
static bool walk_line(const Navigation *nav, Vector3 from, Vector3 to) {
  for (int x = -1; x <= 1; x += 2)
    for (int z = -1; z <= 1; z += 2) {
      Vector3 offset = {x * .23f, 0, z * .23f};
      if (!clear_line(nav, Vector3Add(from, offset), Vector3Add(to, offset),
                      WALK))
        return false;
    }
  return true;
}

static int nearest(const Navigation *nav, Vector3 p) {
  int k = cell(nav, p), n = nav->grid.side;
  if (k < 0 || nav->grid.cells[k] & WALK)
    return k;
  int best = -1;
  float distance = INFINITY;
  for (int y = k / n - 1; y <= k / n + 1; y++)
    for (int x = k % n - 1; x <= k % n + 1; x++) {
      if (x < 0 || y < 0 || x >= n || y >= n)
        continue;
      int i = y * n + x;
      if (!(nav->grid.cells[i] & WALK))
        continue;
      float d = Vector3DistanceSqr(center(nav, i), p);
      if (d < distance && clear_line(nav, p, center(nav, i), SIGHT)) {
        distance = d;
        best = i;
      }
    }
  return best;
}

// A reverse breadth-first search is shared by all pursuers. Expand only as
// far as requested and retain the result until the player's cell changes.
static Vector3 waypoint(Navigation *nav, Vector3 from, Vector3 target) {
  if (walk_line(nav, from, target))
    return target;
  int start = nearest(nav, from), goal = nearest(nav, target);
  if (start < 0 || goal < 0)
    return from;
  if (start == goal)
    return target;
  if (nav->goal != goal) {
    for (int i = 0; i < nav->tail; i++)
      nav->next[nav->queue[i]] = 0;
    nav->goal = goal;
    nav->head = 0;
    nav->tail = 1;
    nav->queue[0] = goal;
    nav->next[goal] = goal + 1;
  }
  int n = nav->grid.side;
  while (!nav->next[start] && nav->head < nav->tail && nav->budget > 0) {
    nav->budget--;
    int k = nav->queue[nav->head++];
    int adj[] = {k - n, k + n, k % n ? k - 1 : -1, (k + 1) % n ? k + 1 : -1};
    for (int i = 0; i < 4; i++) {
      int j = adj[i];
      if (j < 0 || j >= n * n || nav->next[j] || !(nav->grid.cells[j] & WALK))
        continue;
      nav->next[j] = k + 1;
      nav->queue[nav->tail++] = j;
    }
  }
  if (!nav->next[start])
    return from;
  // Cut across open stretches but never cut a blocked corner.
  int k = start;
  for (int i = 0; i < 8 && k != goal; i++) {
    int next = nav->next[k] - 1;
    if (!walk_line(nav, from, center(nav, next)))
      break;
    k = next;
  }
  return center(nav, k);
}

Vector3 pursuit_step(Area *area, Enemy *e, Vector3 from, Vector3 target,
                     const GameConfig *g, float dt) {
  e->can_cast = e->can_strike = false;
  Navigation *nav = area->nav;
  float distance = Vector3Distance(from, target);
  bool near = distance <= g->skeleton_radius;
  if (!e->pursuing && !near)
    return (Vector3){0};
  bool seen = clear_line(nav, from, target, SIGHT);
  if (!e->pursuing && !seen)
    return (Vector3){0};
  e->pursuing = true;
  e->lost = near || seen ? 0 : e->lost + dt;
  if (e->lost >= g->skeleton_timeout) {
    e->pursuing = false;
    return (Vector3){0};
  }
  if (e->loadout == MAGE && seen && distance <= g->mage_spell.range) {
    e->can_cast = true;
    return (Vector3){0};
  }
  float reach = has_mace(e->loadout) ? .96f : 1.07f;
  e->can_strike = seen && distance <= reach + PLAYER_HIT_RADIUS;
  if (e->swing)
    return (Vector3){0};
  if (seen && distance <= .76f)
    return (Vector3){0};
  return approach_step(area, e, from, target, g, dt, seen ? .76f : 0);
}

Vector3 approach_step(Area *area, const Enemy *e, Vector3 from, Vector3 target,
                      const GameConfig *g, float dt, float stop) {
  Vector3 aim = waypoint(area->nav, from, target);
  Vector3 delta = Vector3Subtract(aim, from);
  float length = Vector3Length(delta);
  float speed = e->loadout == MAGE
                    ? g->mage_speed
                    : Lerp(g->speed, g->speed * g->sprint_multiplier, .35f);
  if (e->slow_remaining > 0)
    speed *= g->chilled_speed;
  float travel = fminf(speed * dt, length);
  if (stop > 0)
    travel = fminf(travel, Vector3Distance(from, target) - stop);
  if (travel <= 0 || length < .001f)
    return (Vector3){0};
  return Vector3Scale(delta, travel / length);
}

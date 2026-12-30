#include "world.h"
#include "raymath.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Grid row zero holds the surface entrance. Deeper rows run toward local -Z.
bool section_bounds(const Interior *d, int x, int z) {
  return x >= -d->side / 2 && x <= d->side / 2 && z <= 0 && z > -d->side;
}

const Section *section_at(const Interior *d, int x, int z) {
  if (!section_bounds(d, x, z))
    return NULL;
  int id = d->grid[-z][x + d->side / 2];
  return id ? &d->sections[id - 1] : NULL;
}

Vector3 section_center(const Section *s) {
  return (Vector3){s->x * SECTION_SIZE, 0, s->z * SECTION_SIZE - 4};
}

static const Section *section_at_point(const Interior *d, float x, float z) {
  int gx = (int)floorf((x + 4.5f) / SECTION_SIZE);
  int gz = (int)floorf((z + 8.5f) / SECTION_SIZE);
  return section_at(d, gx, gz);
}

bool floor_at(const Interior *d, float x, float z) {
  if (d->walk) {
    int n = d->side * 18;
    int col = floorf(x * 2 + n * .5f), row = floorf((.5f - z) * 2);
    return col >= 0 && col < n && row >= 0 && row < n && d->walk[row * n + col];
  }
  const Section *s = section_at_point(d, x, z);
  if (!s)
    return false;
  Vector3 p =
      Vector3Transform(Vector3Subtract((Vector3){x, 0, z}, section_center(s)),
                       s->inverse_rotation);
  int col = (int)Clamp(floorf(9 + p.x * 2), 0, 17);
  int row = (int)Clamp(floorf(9 + p.z * 2), 0, 17);
  return d->floor[s->module][row][col];
}

bool fits(const Interior *d, Vector3 p) {
  const Section *s = section_at_point(d, p.x, p.z);
  if (s && s->room && s->module != 8 && Vector3Distance(p, s->barrel) < .61f)
    return false;
  const float margin = .4f;
  // A single blocked half-unit cell can fit between the four corners.
  int step = d->walk ? 1 : 2;
  for (int x = -1; x <= 1; x += step)
    for (int z = -1; z <= 1; z += step)
      if (!floor_at(d, p.x + x * margin, fminf(0, p.z + z * margin)))
        return false;
  return true;
}

static Vector3 move_inside(const Interior *d, Vector3 local, Vector3 delta) {
  Vector3 next = local;
  next.x += delta.x;
  if (!fits(d, next))
    next.x = local.x;
  next.z += delta.z;
  if (!fits(d, next))
    next.z = local.z;
  // Guide the player back through the narrower opening in the exterior mesh.
  if (next.z > -1.5f) {
    float width = .59f + .51f * Clamp(-next.z - .5f, 0, 1);
    next.x = Clamp(next.x, -width, width);
  }
  return next;
}

float trace_interior(const Interior *d, Ray ray, float distance, float radius) {
  for (int i = 0; i < d->count; i++) {
    const Section *s = &d->sections[i];
    Vector3 p = {s->transform.m12, 0, s->transform.m14};
    float reach = 8 + distance;
    if (Vector3DistanceSqr(ray.position, p) > reach * reach)
      continue;
    RayCollision hit =
        GetRayCollisionMesh(ray, *d->meshes[s->module], s->transform);
    if (hit.hit)
      distance = Clamp(hit.distance - radius, 0, distance);
  }
  return distance;
}
bool visible(const ViewBounds *bounds, Vector3 position, float radius,
             float height) {
  Vector3 base = Vector3Subtract(position, bounds->center);
  float x = Vector3DotProduct(base, bounds->right);
  float y = Vector3DotProduct(base, bounds->up);
  return fabsf(x) < bounds->half_width + radius &&
         y < bounds->half_height + radius &&
         y + height * bounds->up.y > -bounds->half_height - radius;
}

static Vector3 push_out(Vector3 point, Vector3 center, float radius) {
  Vector3 offset = Vector3Subtract(point, center);
  float distance = Vector3LengthSqr(offset);
  if (distance >= radius * radius)
    return point;
  Vector3 normal = distance > 0 ? Vector3Scale(offset, 1 / sqrtf(distance))
                                : (Vector3){1, 0, 0};
  return Vector3Add(center, Vector3Scale(normal, radius));
}

bool load_world(Layout *w, Scene *s, const GameConfig *g) {
  *w = (Layout){.scene = s};
  uint32_t key = asset_key(s);
  for (int i = 0; i < s->count; i++) {
    Level *l = s->levels + i;
    Area *a = w->areas + i;
    a->source = l;
    a->transform = MatrixIdentity();
    float yaw = 0;
    if (l->type == SURFACE) {
      if (l->id != s->start)
        continue;
      w->active = w->surface = a;
      w->width = l->side * l->cell;
    } else {
      for (int j = 0; j < s->links; j++) {
        Link b = s->link[j];
        if (b.to != l->id || b.from != s->start)
          continue;
        Prop *door = find_object(find_level(s, b.from), b.door);
        yaw = door->rotation;
        a->transform = MatrixMultiply(
            MatrixRotateY(yaw * DEG2RAD),
            MatrixTranslate(door->position.x, 0, door->position.z));
        a->cave = calloc(1, sizeof(Interior));
        if (!a->cave)
          return false;
      }
      if (!a->cave)
        continue;
    }
    a->inverse = MatrixInvert(a->transform);
    a->key = key;
    int enemies = 0;
    for (int j = 0; j < l->count; j++)
      enemies += l->objects[j].kind == SKELETON;
    a->capacity = enemies;
    if (enemies && !(a->enemies = calloc(enemies, sizeof(Enemy))))
      return false;
    for (int j = 0; j < l->count; j++) {
      Prop p = l->objects[j];
      if (p.kind == START)
        w->start = p;
      if (p.kind != SKELETON)
        continue;
      p.position = Vector3Transform(p.position, a->transform);
      p.rotation += yaw;
      a->enemies[a->count++] = spawn_enemy(p, g->skeleton_health);
    }
    if (!bake_area(a, key) || (!a->cave && !build_navigation(a)))
      return false;
  }
  return w->surface != NULL;
}
void unload_world(Layout *w) {
  for (int i = 0; i < MAX_LEVELS; i++) {
    Area *a = w->areas + i;
    free_navigation(a->nav);
    free(a->chunk);
    free(a->instances);
    if (a->cave)
      unload_cavern(a->cave);
    free(a->cave);
    free(a->enemies);
  }
  *w = (Layout){0};
}

static bool solid_ground(const Level *l, Vector3 p) {
  for (int i = -1; i <= 1; i += 2)
    for (int j = -1; j <= 1; j += 2) {
      int k = cell_at(l, (Vector3){p.x + i * .23f, 0, p.z + j * .23f});
      if (k < 0 || !l->cells[k])
        return false;
    }
  return true;
}

Vector3 move_local(const Area *a, Vector3 p, Vector3 delta) {
  Vector3 next =
      a->cave ? move_inside(a->cave, p, delta) : Vector3Add(p, delta);
  for (int j = 0; j < a->chunks; j++) {
    Chunk c = a->chunk[j];
    if (!a->cave && Vector3Distance(next, c.center) > c.radius + 1)
      continue;
    for (int i = c.first; i < c.first + c.count; i++) {
      Prop t = a->instances[i].prop;
      t.position.y = 0;
      if (t.kind == TREE)
        next = push_out(next, t.position, .34f + .44f * t.size);
      if (t.kind == ROCK && t.height * t.size >= .32f)
        next = push_out(next, t.position, .24f + .85f * t.size);
    }
  }
  if (a->cave)
    return fits(a->cave, next) ? next : p;
  if (solid_ground(a->source, next))
    return next;
  Vector3 slide = {next.x, 0, p.z};
  if (solid_ground(a->source, slide))
    return slide;
  slide = (Vector3){p.x, 0, next.z};
  return solid_ground(a->source, slide) ? slide : p;
}

Vector3 move_on_ground(Vector3 p, Vector3 delta, Layout *w, float *passage) {
  if (!delta.x && !delta.z)
    return p;
  int n = 1 + (int)(Vector3Length(delta) / .25f);
  Vector3 step = Vector3Scale(delta, 1.f / n);
  p.y = 0;
  while (n--) {
    Vector3 target = Vector3Add(p, step);
    if (!w->active->cave) {
      for (int i = 0; i < w->scene->count; i++) {
        Area *a = w->areas + i;
        if (!a->cave)
          continue;
        Vector3 local = Vector3Transform(target, a->inverse);
        if (local.z > 0 && local.z < .5f && fabsf(local.x) < .59f &&
            Vector3Transform(p, a->inverse).z >= .5f) {
          w->active = a;
          break;
        }
      }
    }
    Area *a = w->active;
    if (!a->cave) {
      p = move_local(a, p, step);
      continue;
    }
    Vector3 local = Vector3Transform(p, a->inverse);
    local = move_local(
        a, local, Vector3Subtract(Vector3Transform(target, a->inverse), local));
    p = Vector3Transform(local, a->transform);
    *passage = Clamp((.5f - local.z) / 2.15f, 0, 1);
    if (!*passage)
      w->active = w->surface;
  }
  return p;
}

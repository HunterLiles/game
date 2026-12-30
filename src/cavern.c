#include "raylib.h"
#include "raymath.h"
#include "world.h"
#include <stdlib.h>

// Rock faces can extend out over the floor. Stamp their footprints once at
// load time so movement, sight, spells and the editor share the same boundary.
static void block_outcrops(Interior *d, const Mesh *mesh) {
  int n = d->side * 18;
  for (int t = 0; t < mesh->triangleCount; t++) {
    Vector3 triangle[3];
    int left = n, right = -1, top = n, bottom = -1;
    for (int j = 0; j < 3; j++) {
      int k = 3 * t + j;
      const float *v =
          mesh->vertices + 3 * (mesh->indices ? mesh->indices[k] : k);
      triangle[j] = (Vector3){v[0], v[1], v[2]};
      int x = floorf(v[0] * 2 + n * .5f), z = floorf((.5f - v[2]) * 2);
      left = fminf(left, x);
      right = fmaxf(right, x);
      top = fminf(top, z);
      bottom = fmaxf(bottom, z);
    }
    for (int z = fmaxf(0, top); z <= bottom && z < n; z++)
      for (int x = fmaxf(0, left); x <= right && x < n; x++) {
        if (!d->walk[z * n + x])
          continue;
        float px = (x + .5f) * .5f - n * .25f, pz = .5f - (z + .5f) * .5f;
        float ground = floor_height(d, px, pz);
        Ray ray = {{px, ground + 5, pz}, {0, -1, 0}};
        RayCollision hit =
            GetRayCollisionTriangle(ray, triangle[0], triangle[1], triangle[2]);
        // Allow loose gravel and the low shale steps underfoot.
        if (hit.hit && hit.point.y > ground + .35f)
          d->walk[z * n + x] = false;
      }
  }
}

// The authored floor is a continuous lattice of half-unit quads. UV tags
// separate walkable dirt (0), outcrops (1) and individual light fixtures (2+).
bool load_cavern(Interior *d, const Level *l) {
  d->side = l->side;
  int n = l->side * 18;
  d->model = LoadModel(l->model);
  d->walk = calloc(n * n, sizeof(bool));
  d->heights = calloc((n + 1) * (n + 1), sizeof(float));
  if (!IsModelValid(d->model) || !d->walk || !d->heights)
    goto fail;
  for (int i = 0; i < d->model.meshCount; i++) {
    Mesh mesh = d->model.meshes[i];
    if (!mesh.texcoords || !mesh.vertices)
      goto fail;
    int slot = roundf(mesh.texcoords[0]);
    if (slot >= 2 && d->light_count < 12) {
      BoundingBox box = GetMeshBoundingBox(mesh);
      Vector3 light = Vector3Lerp(box.min, box.max, .5f);
      light.y = box.max.y - .32f;
      d->lights[d->light_count++] = light;
    }
    if (slot != 0)
      continue;
    for (int t = 0; t < mesh.triangleCount; t++) {
      int x = n, z = n;
      for (int j = 0; j < 3; j++) {
        int k = 3 * t + j;
        float *v = mesh.vertices + 3 * (mesh.indices ? mesh.indices[k] : k);
        int col = roundf(v[0] * 2 + n * .5f), row = roundf((.5f - v[2]) * 2);
        if (col < 0 || col > n || row < 0 || row > n || !isfinite(v[1]))
          goto fail;
        d->heights[row * (n + 1) + col] = v[1];
        x = x < col ? x : col;
        z = z < row ? z : row;
      }
      if (x >= n || z >= n)
        goto fail;
      d->walk[z * n + x] = true;
    }
  }
  for (int i = 0; i < d->model.meshCount; i++) {
    const Mesh *mesh = &d->model.meshes[i];
    if (roundf(mesh->texcoords[0]) == 1)
      block_outcrops(d, mesh);
  }
  if (fits(d, (Vector3){0}))
    return true;
fail:
  unload_cavern(d);
  return false;
}

void unload_cavern(Interior *d) {
  if (d->model.meshCount)
    UnloadModel(d->model);
  free(d->walk);
  free(d->heights);
  d->model = (Model){0};
  d->walk = NULL;
  d->heights = NULL;
  d->light_count = 0;
}

float floor_height(const Interior *d, float x, float z) {
  if (!d || !d->heights)
    return 0;
  int n = d->side * 18;
  float a = Clamp(x * 2 + n * .5f, 0, n - .001f),
        b = Clamp((.5f - z) * 2, 0, n - .001f);
  int i = (int)b * (n + 1) + (int)a;
  const float *h = d->heights + i;
  float u = a - floorf(a), v = b - floorf(b);
  return Lerp(Lerp(h[0], h[1], u), Lerp(h[n + 1], h[n + 2], u), v);
}

float ground_height(const Area *a, Vector3 world) {
  if (!a->cave || !a->cave->heights)
    return 0;
  Vector3 p = Vector3Transform(world, a->inverse);
  return floor_height(a->cave, p.x, p.z);
}

// Camera picking ignores overhead rock. Projectiles stop at solid cells.
// A short sweep over the baked grid avoids testing the entire GLB per frame.
float trace_cavern(const Area *a, Ray ray, float distance, float radius) {
  const Interior *d = a->cave;
  Vector3 start = Vector3Transform(ray.position, a->inverse);
  Vector3 dir = Vector3Transform(ray.direction, MatrixTranspose(a->transform));
  float step = .1f;
  for (float t = 0;; t = fminf(distance, t + step)) {
    Vector3 p = Vector3Add(start, Vector3Scale(dir, t));
    bool floor = floor_at(d, p.x, p.z);
    if (radius > 0 && !floor)
      return fmaxf(0, t - radius);
    if (p.y <= floor_height(d, p.x, p.z) + radius)
      return t;
    if (t >= distance)
      return distance;
  }
}

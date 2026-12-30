#include "bones.h"
#include "animation.h"
#include "raymath.h"

// Mesh-local center and resting height. Thicker shafts stay readable at low
// resolution.
static const struct {
  float pivot, radius, thickness;
} shapes[BODY_PARTS] = {[HEAD] = {.09f, .15f, 1},
                        [HIPS] = {.02f, .085f, 1},
                        [THIGH] = {-.1665f, .046f, 1.55f},
                        [UPPER_ARM] = {-.12f, .036f, 1.6f}};

static float unit(void) { return GetRandomValue(0, 1000) * .001f; }

void scatter_bones(World *w, Vector3 feet, Vector3 impact) {
  enum { COUNT = 32 };
  float offset = unit() * 2 * PI;
  for (int i = 0; i < COUNT; i++) {
    // Distribute the burst around the entire body, with a bias away from the
    // hit.
    float angle = offset + 2 * PI * (i + unit()) / COUNT;
    int part = i == 0 ? HEAD : i == 1 ? HIPS : i % 3 ? UPPER_ARM : THIGH;
    float scale = part == HEAD ? 1.1f : part == HIPS ? 1 : .6f + unit() * 1.04f;
    float radius = scale * shapes[part].radius * shapes[part].thickness;
    Vector3 p = feet;
    p.y += part == HEAD ? 1.36f : .30f + unit() * .95f;
    Entity id = spawn(w, VELOCITY | GRAVITY | DECAY | BONE_FRAGMENT, p, radius);
    if (id == NO_ENTITY)
      return;
    float speed = .8f + unit() * 2.65f;
    w->velocity[id] =
        (Vector3){cosf(angle) * speed + impact.x * .75f, 1.1f + unit() * 3.4f,
                  sinf(angle) * speed + impact.z * .75f};
    w->fragments[id] =
        (Fragment){part, unit() * 2 * PI, (i % 2 ? 1 : -1) * (5 + unit() * 9)};
    w->decay[id] = 1 / (1.85f + unit() * .85f);
  }
}

static Matrix fragment_pose(const World *w, Entity id, int fps) {
  Fragment b = w->fragments[id];
  float life = w->life[id];
  float age = floorf((1 - life) / w->decay[id] * fps) / fps;
  float spin = (w->mask[id] & GRAVITY) ? b.spin * age + b.yaw : 0;
  // Recenter the original rigid meshes on their pivots and lay limbs flat on
  // landing.
  float pivot = shapes[b.part].pivot;
  float width = shapes[b.part].radius * shapes[b.part].thickness;
  float scale = w->radius[id] / width * Clamp(life * 4, 0, 1);
  float girth = scale * shapes[b.part].thickness;
  float tilt = spin + (b.part == UPPER_ARM || b.part == THIGH ? PI / 2 : 0);
  Matrix m = MatrixMultiply(MatrixTranslate(0, -pivot, 0),
                            MatrixScale(girth, scale, girth));
  m = MatrixMultiply(m, MatrixRotateX(tilt));
  m = MatrixMultiply(m, MatrixRotateY(b.yaw + spin * .37f));
  Vector3 p = w->position[id];
  m.m12 = p.x;
  m.m13 = p.y - w->radius[id] + width * scale;
  m.m14 = p.z;
  return m;
}

static void draw_batch(Mesh mesh, Material mat, Matrix *batch, int count,
                       bool inside) {
  Shader shader = mat.shader;
  int type = inside ? 10 : 2;
  SetShaderValue(shader, GetShaderLocation(shader, "objectType"), &type,
                 SHADER_UNIFORM_INT);
  if (shader.locs[SHADER_LOC_VERTEX_INSTANCETRANSFORM] < 0) {
    for (int i = 0; i < count; i++)
      DrawMesh(mesh, mat, batch[i]);
    return;
  }
  // The instancing shader reads the tint from the unused affine row.
  for (int i = 0; i < count; i++)
    batch[i].m3 = batch[i].m7 = batch[i].m11 = 1.15f;
  int loc = GetShaderLocation(shader, "instanced");
  SetShaderValue(shader, loc, &(int){1}, SHADER_UNIFORM_INT);
  DrawMeshInstanced(mesh, mat, batch, count);
  SetShaderValue(shader, loc, &(int){0}, SHADER_UNIFORM_INT);
}

void draw_bones(const World *w, Model skeleton, bool inside, int fps) {
  int first = 0;
  while (first < ENTITY_CAPACITY && !(w->mask[first] & BONE_FRAGMENT))
    first++;
  if (first == ENTITY_CAPACITY)
    return;
  Matrix batch[32];
  for (int i = 0; i < skeleton.meshCount; i++) {
    Mesh mesh = skeleton.meshes[i];
    int part = (int)roundf(mesh.texcoords[0]);
    if (!shapes[part].radius)
      continue;
    Material mat = skeleton.materials[skeleton.meshMaterial[i]];
    int count = 0;
    for (int id = first; id < ENTITY_CAPACITY; id++) {
      if (!(w->mask[id] & BONE_FRAGMENT) || w->fragments[id].part != part)
        continue;
      batch[count++] = fragment_pose(w, id, fps);
      if (count == 32) {
        draw_batch(mesh, mat, batch, count, inside);
        count = 0;
      }
    }
    if (count)
      draw_batch(mesh, mat, batch, count, inside);
  }
}

#include "mist.h"
#include "raymath.h"

bool load_mist(Mist *mist, Textures *textures) {
  Image image = {mist->wake, MIST_SIZE, MIST_SIZE, 1,
                 PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
  Texture2D field = LoadTextureFromImage(image);
  if (!store_texture(textures, field, &mist->texture))
    return false;
  SetTextureWrap(field, TEXTURE_WRAP_REPEAT);
  SetTextureFilter(field, TEXTURE_FILTER_BILINEAR);
  return true;
}

// World-space ring covering 64 units. Trails fade before they can wrap
// into the visible area. Sweep between frames to keep fast spells continuous.
static void disturb(Mist *mist, Vector3 p, float radius) {
  mist->active = true;
  const float scale = MIST_SIZE / 64.f;
  float x = p.x * scale, z = p.z * scale, r = radius * scale;
  for (int j = (int)floorf(z - r); j <= z + r; j++) {
    for (int i = (int)floorf(x - r); i <= x + r; i++) {
      float dx = i + .5f - x, dz = j + .5f - z;
      float strength = 1 - (dx * dx + dz * dz) / (r * r);
      if (strength <= 0)
        continue;
      unsigned char *cell =
          &mist->wake[(unsigned)j % MIST_SIZE][(unsigned)i % MIST_SIZE];
      *cell = (unsigned char)fmaxf(*cell, 255 * strength);
    }
  }
}

void update_mist(Mist *mist, Texture2D texture, const World *effects,
                 Vector3 player, Vector2 travel, const Area *area, float dt) {
  mist->decay += dt * 160;
  int fade = (int)mist->decay;
  mist->decay -= fade;
  bool changed = mist->active && fade;
  if (changed) {
    mist->active = false;
    for (int z = 0; z < MIST_SIZE; z++)
      for (int x = 0; x < MIST_SIZE; x++) {
        unsigned char *v = &mist->wake[z][x];
        *v = *v > fade ? *v - fade : 0;
        mist->active |= *v != 0;
      }
  }
  for (int i = 0; i < area->count; i++)
    if (area->enemies[i].health > 0 &&
        Vector3LengthSqr(area->enemies[i].velocity) > .01f)
      disturb(mist, area->enemies[i].rig.position, .68f);
  if (Vector2LengthSqr(travel) > .000001f)
    disturb(mist, player, .76f);
  for (int i = 0; i < ENTITY_CAPACITY; i++) {
    if (effects->mask[i] & PROJECTILE) {
      Vector3 step = Vector3Scale(effects->velocity[i], dt);
      int count = 1 + (int)(Vector3Length(step) / .25f);
      for (int j = 0; j < count; j++)
        disturb(mist,
                Vector3Subtract(effects->position[i],
                                Vector3Scale(step, (float)j / count)),
                .96f);
    } else if (effects->mask[i] & BURST) {
      disturb(mist, effects->position[i], 1.8f);
    }
  }
  if (changed || mist->active)
    UpdateTexture(texture, mist->wake);
}

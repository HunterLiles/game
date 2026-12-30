#pragma once
#include "ecs.h"
#include "textures.h"
#include "world.h"

#define MIST_SIZE 256
typedef struct {
  unsigned char wake[MIST_SIZE][MIST_SIZE];
  float decay;
  bool active;
  TextureId texture;
} Mist;

bool load_mist(Mist *mist, Textures *textures);
void update_mist(Mist *mist, Texture2D texture, const World *effects,
                 Vector3 player, Vector2 travel, const Area *area, float dt);

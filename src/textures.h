#pragma once
#include "raylib.h"
#include <stddef.h>

// Stable indices survive reallocation of the underlying vector.
typedef size_t TextureId;
typedef struct {
  Texture2D *items;
  size_t count, capacity;
} Textures;

bool store_texture(Textures *textures, Texture2D texture, TextureId *out);
void unload_textures(Textures *textures);

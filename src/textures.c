#include "textures.h"
#include <stdlib.h>

bool store_texture(Textures *textures, Texture2D texture, TextureId *out) {
  if (!IsTextureValid(texture))
    return false;
  if (textures->count == textures->capacity) {
    size_t capacity = textures->capacity ? 2 * textures->capacity : 8;
    Texture2D *items = realloc(textures->items, capacity * sizeof(*items));
    if (!items) {
      UnloadTexture(texture);
      return false;
    }
    textures->items = items;
    textures->capacity = capacity;
  }
  *out = textures->count;
  textures->items[textures->count++] = texture;
  return true;
}

void unload_textures(Textures *textures) {
  for (size_t i = 0; i < textures->count; ++i)
    UnloadTexture(textures->items[i]);
  free(textures->items);
  *textures = (Textures){0};
}

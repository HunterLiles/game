#include "cache.h"
#include "world.h"
#include <stdio.h>

// Disposable, native-format blocks. Never store addresses or GPU resources.
uint32_t digest(uint32_t key, const void *data, size_t size) {
  const unsigned char *bytes = data;
  for (size_t i = 0; i < size; i++)
    key = (key ^ bytes[i]) * 16777619u;
  return key;
}
uint32_t asset_key(const Scene *s) {
  uint32_t key = 2166136261u ^ 8; // Bake revision
  for (int i = 0; i < ASSET_COUNT; i++) {
    int n = 0;
    unsigned char *bytes = LoadFileData(s->assets[i], &n);
    if (bytes) {
      key = digest(key, bytes, n);
      UnloadFileData(bytes);
    }
  }
  if (!DirectoryExists(CACHE_DIR))
    MakeDirectory(CACHE_DIR);
  return key;
}
static const char *path(uint32_t id, int index) {
  return TextFormat(CACHE_DIR "/%04u.%d.cache", id, index);
}
bool cached(uint32_t level, int index, uint32_t key, void *data, size_t size) {
  FILE *f = fopen(path(level, index), "rb");
  if (!f)
    return false;
  uint32_t header[2];
  bool ok = fread(header, sizeof header, 1, f) == 1 && header[0] == key &&
            fread(data, size, 1, f) == 1 && fgetc(f) == EOF &&
            header[1] == digest(key, data, size);
  fclose(f);
  return ok;
}
void cache(uint32_t level, int index, uint32_t key, const void *data,
           size_t size) {
  FILE *f = fopen(path(level, index), "wb");
  if (!f)
    return;
  uint32_t header[] = {key, digest(key, data, size)};
  fwrite(header, sizeof header, 1, f);
  fwrite(data, size, 1, f);
  fclose(f);
}

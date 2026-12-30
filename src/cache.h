#pragma once
#include "level.h"
#include <stddef.h>
uint32_t digest(uint32_t key, const void *data, size_t n);
bool cached(uint32_t level, int index, uint32_t key, void *data, size_t size);
void cache(uint32_t level, int index, uint32_t key, const void *data,
           size_t size);

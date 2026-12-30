#pragma once
#include "level.h"
typedef int (*Playtest)(const EngineConfig *, const GameConfig *, Scene *,
                        bool);
int edit_scene(const EngineConfig *, const GameConfig *, Scene *, Playtest);

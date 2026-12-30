#pragma once
#include "ecs.h"

void scatter_bones(World *effects, Vector3 feet, Vector3 impact);
void draw_bones(const World *effects, Model skeleton, bool inside, int fps);

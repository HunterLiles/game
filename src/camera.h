#pragma once
#include "config.h"
#include "raylib.h"

typedef struct {
  Camera3D view;
  Vector3 right, back;
  float target_height, min_height, max_height, zoom_step;
} CameraRig;

CameraRig create_camera(const GameConfig *game);
void zoom_camera(CameraRig *rig, float wheel, float dt);
Vector3 camera_movement(const CameraRig *rig, Vector2 input);
Camera3D follow_camera(const CameraRig *rig, Vector3 position);

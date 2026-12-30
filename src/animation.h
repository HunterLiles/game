#pragma once
#include "config.h"
#include "raylib.h"
#define RELEASE_PHASE 0.60f

typedef enum {
  TORSO,
  HEAD,
  HIPS,
  UPPER_ARM,
  FOREARM,
  THIGH,
  SHIN,
  ROBE,
  HAT,
  BOOT,
  HAT_TIP,
  BOOK,
  BODY_PARTS
} BodyPart;

typedef struct {
  Matrix body[BODY_PARTS][2];
  Matrix staff;
  float brim_lift, hover_height;
} Pose;

typedef struct {
  Vector3 position;
  Equipment equipped;
  bool carries_book, lowering_shield;
  Vector2 travel_trail;
  float roll_remaining, roll_angle;
  float facing, step_phase, walk_weight;
  float tuck, sprint, crouch, cast_phase;
  float elapsed, shield_time, ground;
  Pose pose;
} Character;
float stride_length(const Character *view);
void sample_pose(Character *p);
Vector3 head_position(const Character *player);
Vector3 hand_midpoint(const Character *player);
Vector3 cast_origin(const Character *player);
typedef struct {
  Model base, trimmed, hat, staff, mage;
} CharacterModels;

void draw_character(const Character *player, const CharacterModels *models,
                    Shader shader);

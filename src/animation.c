#include "animation.h"
#include "raymath.h"
float stride_length(const Character *view) {
  return 1.35f + 0.49f * view->sprint - 0.43f * view->crouch;
}

static float smooth_step(float start, float end, float phase) {
  float t = Clamp((phase - start) / (end - start), 0, 1);
  return t * t * (3 - 2 * t);
}

// All attachments use local pivots. World translation stays smooth between
// poses.
static Matrix joint(Matrix parent, Vector3 pivot, float angle) {
  Matrix local = MatrixMultiply(MatrixRotateX(angle),
                                MatrixTranslate(pivot.x, pivot.y, pivot.z));
  return MatrixMultiply(local, parent);
}

// Curl around the hips. Keep the staff across the body and the crown folded
// toward the brim so the same pose works for all equipment combinations.
static void sample_roll(Character *p) {
  Pose *pose = &p->pose;
  float angle = p->roll_angle;
  // Shift contact from the hands to the shoulders and back to the robe hem.
  float height = .46f - .19f * sinf(angle) +
                 (p->equipped.hat ? .16f : -.03f) * fmaxf(0, -cosf(angle));
  Matrix spin = joint(MatrixIdentity(), (Vector3){0, height, 0}, -angle);
  Matrix hips = joint(spin, (Vector3){0, 0, .23f}, 0);
  Matrix torso = joint(hips, (Vector3){0}, -.93f);
  Matrix head = joint(torso, (Vector3){0, .495f, 0}, -.82f);
  pose->body[HIPS][0] = hips;
  pose->body[TORSO][0] = torso;
  pose->body[HEAD][0] = pose->body[HAT][0] = head;
  pose->brim_lift = 0;
  Matrix fold = MatrixScale(1, .5f, 1);
  fold.m13 = .17f;
  pose->body[HAT_TIP][0] = MatrixMultiply(fold, head);
  pose->body[ROBE][0] = MatrixMultiply(MatrixScale(.9f, .68f, .9f),
                                       joint(hips, (Vector3){0}, .60f));
  for (int i = 0; i < 2; i++) {
    float side = i ? 1 : -1;
    Matrix thigh = joint(hips, (Vector3){side * .095f, 0, 0}, 1.32f);
    Matrix shin = joint(thigh, (Vector3){0, -.333f, 0}, -2.42f);
    pose->body[THIGH][i] = thigh;
    pose->body[SHIN][i] = shin;
    pose->body[BOOT][i] = joint(shin, (Vector3){0, -.347f, 0}, .7f);
    Matrix arm = joint(torso, (Vector3){side * .20f, .37f, 0}, 1.18f);
    pose->body[UPPER_ARM][i] = arm;
    pose->body[FOREARM][i] = joint(arm, (Vector3){0, -.24f, 0}, .75f);
  }
  Vector3 grip =
      Vector3Transform((Vector3){0, -.225f, 0}, pose->body[FOREARM][1]);
  pose->staff = MatrixMultiply(MatrixRotateZ(PI / 2),
                               MatrixTranslate(grip.x, grip.y, grip.z));
}

void sample_pose(Character *p) {
  if (p->roll_remaining > 0) {
    sample_roll(p);
    return;
  }
  float step = sinf(p->step_phase) * p->walk_weight;
  float lift = cosf(p->step_phase) * p->walk_weight;
  float charge = smooth_step(0, 0.35f, p->cast_phase);
  float throw_weight = smooth_step(0.35f, RELEASE_PHASE, p->cast_phase);
  float cast = charge * (1 - smooth_step(RELEASE_PHASE, 1, p->cast_phase));
  // Hold the extension until release, then lower the arms for one pose.
  float guard = (p->lowering_shield   ? .55f
                 : p->shield_time > 0 ? 1.f
                                      : 0.f) *
                (1 - cast);
  float push =
      p->lowering_shield ? .75f : smooth_step(.08f, .25f, p->shield_time);
  float lean = -0.22f * p->sprint - 0.44f * p->crouch - 0.14f * p->tuck +
               cast * Lerp(0.12f, -0.24f, throw_weight) +
               guard * Lerp(.12f, -.16f, push);
  float breath =
      sinf(p->elapsed * 2.5f) * (1 - p->walk_weight) * (1 - cast) * (1 - guard);
  float bob = fabsf(lift) * (0.033f + 0.04f * p->sprint) + 0.015f * breath;
  float hip = .723f - fabsf(step) * (.054f + .072f * p->sprint) + bob * .42f -
              .19f * p->crouch;
  float twist = 0.13f * step * (1 - guard) + guard * Lerp(-.32f, .12f, push) +
                cast * Lerp(-0.28f, 0.24f, throw_weight);
  Matrix pelvis = MatrixTranslate(0, hip, 0.09f * p->crouch);
  Matrix torso =
      MatrixMultiply(MatrixRotateY(twist), joint(pelvis, (Vector3){0}, lean));
  Pose *pose = &p->pose;
  pose->body[HIPS][0] = pelvis;
  pose->body[TORSO][0] = torso;
  pose->body[HEAD][0] =
      MatrixMultiply(MatrixRotateY(-0.75f * twist),
                     joint(torso, (Vector3){0, .495f, 0}, -.18f - .78f * lean));

  pose->body[HAT][0] = pose->body[HEAD][0];
  pose->brim_lift = .09f * p->tuck;
  // Convert recent ground travel into the hat's local axes, including turns
  // while casting. Anchor the shear at the seam above the band.
  Vector2 trail = Vector2ClampValue(p->travel_trail, 0, 1.3f);
  Vector3 lag = Vector3RotateByAxisAngle((Vector3){-trail.x, 0, -trail.y},
                                         (Vector3){0, 1, 0}, -p->facing);
  lag = Vector3Transform(lag, MatrixTranspose(pose->body[HAT][0]));
  Matrix bend = MatrixIdentity();
  bend.m4 = .30f * lag.x + .045f * step;
  bend.m6 = .30f * lag.z + .04f * lift + .10f * p->tuck;
  bend.m12 = -.34f * bend.m4;
  bend.m14 = -.34f * bend.m6;
  pose->body[HAT_TIP][0] = MatrixMultiply(bend, pose->body[HAT][0]);

  // Gather the cloth as the hips drop. Anchor the hem just above the feet.
  float hem = .148f + .043f * p->tuck + .046f * fabsf(step);
  Matrix skirt = MatrixScale(1 + .08f * p->crouch, (hip - hem) / .588f,
                             1 + .25f * p->crouch + .49f * p->sprint);
  skirt.m6 = .18f * p->crouch - .025f * p->sprint;
  pose->body[ROBE][0] = MatrixMultiply(skirt, pelvis);

  for (int i = 0; i < 2; ++i) {
    float side = i ? 1 : -1;
    float stride = side * step;
    // Solve two links to a moving ankle. Only the returning leg lifts.
    float forward = stride * stride_length(p) * .18f + .09f * p->crouch;
    float clearance =
        fmaxf(0, side * lift) * (.105f + .105f * p->sprint) + .16f * p->tuck;
    float drop = hip - .056f - clearance;
    float reach = hypotf(forward, drop);
    const float upper = .333f, lower = .347f;
    float cosine =
        (upper * upper + lower * lower - reach * reach) / (2 * upper * lower);
    float knee = acosf(Clamp(cosine, -1, 1)) - PI;
    float thigh = atan2f(forward, drop) -
                  atan2f(lower * sinf(knee), upper + lower * cosf(knee));
    pose->body[THIGH][i] = joint(pelvis, (Vector3){side * .095f, 0, 0}, thigh);
    pose->body[SHIN][i] =
        joint(pose->body[THIGH][i], (Vector3){0, -.333f, 0}, knee);

    Vector3 ankle =
        Vector3Transform((Vector3){0, -lower, 0}, pose->body[SHIN][i]);
    pose->body[BOOT][i] = joint(MatrixIdentity(), ankle, .28f * stride);

    float arm =
        -stride * (.46f + .28f * p->sprint) + .38f * p->tuck + .28f * p->crouch;
    float elbow = .22f + .44f * p->sprint;
    if (i == 1) {
      if (p->equipped.staff) {
        arm = .48f + arm * .48f;
        elbow = .55f + .43f * p->crouch;
      }
      arm = Lerp(arm, Lerp(.49f, 1.78f, throw_weight), cast);
      elbow = Lerp(elbow,
                   Lerp(p->equipped.staff ? .96f : 1.54f, .12f, throw_weight),
                   cast);
    } else if (p->carries_book) {
      arm = .56f + .06f * step;
      elbow = 1.38f;
    } else {
      arm -= .34f * cast;
    }
    // Roll the whole arm out from the shoulder. The elbow and hand sit
    // directly at the end of each link, including during the throw.
    float spread = side * (Lerp(.42f, .21f, cast) + .026f * breath);
    arm = Lerp(arm, Lerp(.52f, 1.41f, push) - lean, guard);
    elbow = Lerp(elbow, Lerp(1.95f, .36f, push), guard);
    spread = Lerp(spread, side * Lerp(.32f, .13f, push), guard);
    Matrix shoulder = joint(torso, (Vector3){side * .181f, .37f, 0}, arm);
    pose->body[UPPER_ARM][i] = MatrixMultiply(MatrixRotateZ(spread), shoulder);
    pose->body[FOREARM][i] =
        joint(pose->body[UPPER_ARM][i], (Vector3){0, -.24f, 0}, elbow);
  }
  if (p->carries_book) {
    Vector3 palm =
        Vector3Transform((Vector3){0, -.258f, 0}, pose->body[FOREARM][0]);
    pose->body[BOOK][0] = joint(MatrixIdentity(), palm, .34f);
  }
  if (!p->equipped.staff)
    return;
  Vector3 grip =
      Vector3Transform((Vector3){0, -.225f, 0}, pose->body[FOREARM][1]);
  float ferrule = .12f * fmaxf(0, -lift) + .09f * p->tuck;
  float plant = -acosf(Clamp((grip.y - ferrule) / .8f, 0, 1));
  float shaft = Lerp(plant, -.92f + .17f * step, p->sprint);
  shaft = Lerp(shaft, Lerp(.56f, -1.46f, throw_weight), cast);
  shaft = Lerp(shaft, Lerp(.46f, -.12f, push), guard);
  pose->staff = joint(MatrixIdentity(), grip, shaft);
}

static Matrix character_root(const Character *player) {
  Vector3 p = player->position;
  p.y += player->pose.hover_height;
  return MatrixMultiply(MatrixRotateY(player->facing),
                        MatrixTranslate(p.x, p.y, p.z));
}

Vector3 head_position(const Character *player) {
  Matrix head =
      MatrixMultiply(player->pose.body[HEAD][0], character_root(player));
  return Vector3Transform((Vector3){0, .10f, 0}, head);
}

Vector3 hand_midpoint(const Character *player) {
  const Matrix *arms = player->pose.body[FOREARM];
  Vector3 palm = {0, -.25f, 0};
  Vector3 center = Vector3Lerp(Vector3Transform(palm, arms[0]),
                               Vector3Transform(palm, arms[1]), .5f);
  return Vector3Transform(center, character_root(player));
}

Vector3 cast_origin(const Character *player) {
  if (!player->equipped.staff) {
    Matrix hand =
        MatrixMultiply(player->pose.body[FOREARM][1], character_root(player));
    return Vector3Transform((Vector3){0, -.32f, 0}, hand);
  }
  return Vector3Transform(
      (Vector3){0, 1.062f, 0},
      MatrixMultiply(player->pose.staff, character_root(player)));
}

static void draw_parts(const Character *player, Model body, Matrix root,
                       Shader shader) {
  for (int i = 0; i < body.meshCount; ++i) {
    Mesh mesh = body.meshes[i];
    int slot = (int)roundf(mesh.texcoords[0]);
    bool paired = (slot >= UPPER_ARM && slot <= SHIN) || slot == BOOT;
    for (int side = 0; side < (paired ? 2 : 1); ++side) {
      Matrix transform = MatrixMultiply(player->pose.body[slot][side], root);
      Material material = body.materials[body.meshMaterial[i]];
      material.shader = shader;
      DrawMesh(mesh, material, transform);
    }
  }
}

void draw_character(const Character *player, const CharacterModels *models,
                    Shader shader) {
  Matrix root = character_root(player);
  Model robe = player->equipped.trimmed_robe ? models->trimmed : models->base;
  draw_parts(player, robe, root, shader);
  if (player->carries_book)
    draw_parts(player, models->mage, root, shader);
  if (player->equipped.hat) {
    int brim = GetShaderLocation(shader, "brimLift");
    SetShaderValue(shader, brim, &player->pose.brim_lift, SHADER_UNIFORM_FLOAT);
    draw_parts(player, models->hat, root, shader);
    SetShaderValue(shader, brim, &(float){0}, SHADER_UNIFORM_FLOAT);
  }
  if (player->equipped.staff) {
    Model staff = models->staff;
    Material material = staff.materials[staff.meshMaterial[0]];
    material.shader = shader;
    DrawMesh(staff.meshes[0], material,
             MatrixMultiply(player->pose.staff, root));
  }
}

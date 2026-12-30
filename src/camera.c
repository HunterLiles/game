#include "camera.h"
#include "raymath.h"

CameraRig create_camera(const GameConfig *game) {
  const Vector3 up = {0, 1, 0};
  const Vector3 right = {1, 0, 0};
  const Vector3 back = {0, 0, 1};
  Quaternion heading = QuaternionFromAxisAngle(up, game->camera.yaw * DEG2RAD);
  Quaternion tilt =
      QuaternionFromAxisAngle(right, -game->camera.elevation * DEG2RAD);
  Quaternion orientation = QuaternionMultiply(heading, tilt);

  CameraRig rig = {0};
  rig.target_height = game->camera.height;
  rig.min_height = game->camera.min_height;
  rig.max_height = game->camera.max_height;
  rig.zoom_step = game->camera.zoom_step;
  rig.right = Vector3RotateByQuaternion(right, heading);
  rig.back = Vector3RotateByQuaternion(back, heading);
  Vector3 target = Vector3Scale(rig.back, -game->camera.offset);
  target.y = 0.65f;
  Vector3 eye = Vector3Scale(Vector3RotateByQuaternion(back, orientation), 60);
  rig.view = (Camera3D){Vector3Add(target, eye), target,
                        Vector3RotateByQuaternion(up, orientation),
                        game->camera.height, CAMERA_ORTHOGRAPHIC};
  return rig;
}

void zoom_camera(CameraRig *rig, float wheel, float dt) {
  // Orthographic fovy is the visible height in world units.
  if (wheel != 0)
    rig->target_height =
        Clamp(rig->target_height * powf(rig->zoom_step, -wheel),
              rig->min_height, rig->max_height);
  rig->view.fovy = Lerp(rig->view.fovy, rig->target_height, 1 - expf(-16 * dt));
  if (fabsf(rig->view.fovy - rig->target_height) < .001f)
    rig->view.fovy = rig->target_height;
}

Vector3 camera_movement(const CameraRig *rig, Vector2 input) {
  return Vector3Normalize(Vector3Add(Vector3Scale(rig->right, input.x),
                                     Vector3Scale(rig->back, input.y)));
}

Camera3D follow_camera(const CameraRig *rig, Vector3 position) {
  // The caller supplies floor height, excluding jump motion.
  Camera3D camera = rig->view;
  camera.target = Vector3Add(camera.target, position);
  camera.position = Vector3Add(camera.position, position);
  return camera;
}

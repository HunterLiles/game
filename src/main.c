#include "camera.h"
#include "editor.h"
#include "renderer.h"
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define chdir _chdir
#else
#include <unistd.h>
#endif

static bool check_assets(const EngineConfig *e) {
  const char *files[] = {e->vertex,       e->fragment,      e->skybox,
                         e->grass_vertex, e->outline,       e->inventory,
                         e->hotbar,       e->shield_shader, e->depth};
  for (size_t i = 0; i < sizeof files / sizeof *files; ++i) {
    if (!FileExists(files[i])) {
      fprintf(stderr, "Missing asset: %s\n", files[i]);
      return false;
    }
  }
  return true;
}

static Camera3D player_camera(const CameraRig *rig, const Player *p) {
  Vector3 anchor = p->rig.position;
  anchor.y = p->rig.ground;
  return follow_camera(rig, anchor);
}

static int run_scene(const EngineConfig *e, const GameConfig *g, Scene *scene,
                     bool bake_only) {
  Renderer renderer = {0};
  Layout layout = {0};
  Spells spells = {0};
  UI ui = {0};
  int result = 1;

  if (!load_world(&layout, scene, g))
    goto cleanup;
  Player player = create_player(g, &layout.start);
  if (!load_renderer(&renderer, &layout, &spells, e, g) ||
      !load_ui(&ui, &renderer.textures, e, player.rig.equipped)) {
    fprintf(stderr, "Could not load scene or UI resources\n");
    goto cleanup;
  }
  if (bake_only) {
    result = 0;
    goto cleanup;
  }
  CameraRig rig = create_camera(g);
  // The first timed frame includes loading the scene.
  bool warming_up = true;
  while (!WindowShouldClose()) {
    float frame_time = GetFrameTime();
    if (!warming_up)
      record_frame(&ui.frames, frame_time);
    else if (frame_time > 0)
      warming_up = false;
    float dt = fminf(frame_time, .05f);
    bool captured = update_ui(&ui, &player);
    if (!resize_renderer(&renderer, e->resolution_percent))
      goto cleanup;
    Vector2 axes = {IsKeyDown(KEY_D) - IsKeyDown(KEY_A),
                    IsKeyDown(KEY_S) - IsKeyDown(KEY_W)};
    PlayerInput input = {.direction = camera_movement(&rig, axes),
                         .health_potion = potion_equipped(&ui, HEALTH_POTION) &&
                                          IsKeyPressed(KEY_Q),
                         .mana_potion = potion_equipped(&ui, MANA_POTION) &&
                                        IsKeyPressed(KEY_E),
                         .jump = IsKeyPressed(KEY_SPACE),
                         .roll = IsKeyPressed(KEY_Z),
                         .sprint = IsKeyDown(KEY_LEFT_SHIFT),
                         .crouch = IsKeyDown(KEY_LEFT_CONTROL)};
    if (captured)
      input = (PlayerInput){0};
    Ability cast = captured ? ABILITY_NONE : hotbar_input(&ui, &input.shield);
    if (!captured)
      zoom_camera(&rig, GetMouseWheelMove(), dt);
    // The camera follows the player, so their relative aim survives movement.
    if (input.shield)
      input.shield_aim =
          GetScreenToWorldRay(GetMousePosition(), player_camera(&rig, &player));
    Vector3 previous = player.rig.position;
    Area *was = layout.active;
    update_player(&player, &layout, g, input, dt);
    if (was != layout.active) {
      spells = (Spells){0};
      player.rig.cast_phase = 0;
      was->following = true;
      layout.active->following = false;
    }
    float elapsed = was == layout.active
                        ? dt
                        : player.rig.elapsed - layout.active->last_active;
    update_status(&spells, layout.active, &g->spell, elapsed);
    update_enemies(layout.active, &player, g, dt);
    update_followers(&layout, &player, g, dt);
    Camera3D camera = player_camera(&rig, &player);
    if (cast && player.rig.cast_phase == 0)
      player.casting = cast;
    Ray aim = cast ? GetScreenToWorldRay(GetMousePosition(), camera) : (Ray){0};
    update_spells(&spells, &player, &layout, g, cast ? &aim : NULL, dt);

    Vector2 travel = {player.rig.position.x - previous.x,
                      player.rig.position.z - previous.z};
    BeginDrawing();
    draw_scene(&renderer, g, camera, &player, travel, dt);
    draw_status_bars(camera, &player, layout.active);
    bool leave = false;
    if (ui.open == UI_PAUSE || ui.open == UI_SETTINGS)
      leave = draw_pause_menu(&ui);
    else
      draw_ui(&ui, &renderer.textures, &player);
    EndDrawing();
    if (leave)
      break;
  }
  result = 0;
cleanup:
  unload_renderer(&renderer);
  unload_world(&layout);
  return result;
}

int main(int argc, char **argv) {
  bool check = argc == 2 && !strcmp(argv[1], "--check");
  bool editor = argc == 2 && !strcmp(argv[1], "--editor");
  if (chdir(editor ? PROJECT_DIR : GetApplicationDirectory()) != 0) {
    perror("Cannot enter executable directory");
    return 1;
  }
  EngineConfig engine;
  GameConfig game;
  if (!load_config(&engine, &game) || !check_assets(&engine))
    return 1;
  Scene scene = {0};
  char error[256];
  if (!read_scene(&scene, game.scene, editor || check, error)) {
    fprintf(stderr, "%s\n", error);
    free_scene(&scene);
    return 1;
  }
  if (check) {
    free_scene(&scene);
    return 0;
  }
  if (argc > 1 && !editor) {
    fprintf(stderr, "Usage: game [--check|--editor]\n");
    free_scene(&scene);
    return 1;
  }
  SetConfigFlags(FLAG_WINDOW_RESIZABLE | (engine.msaa ? FLAG_MSAA_4X_HINT : 0));
  InitWindow(engine.width, engine.height, "");
  if (!IsWindowReady()) {
    free_scene(&scene);
    return 1;
  }
  SetTargetFPS(engine.fps);
  SetExitKey(KEY_NULL);
  int result = editor ? edit_scene(&engine, &game, &scene, run_scene)
                      : run_scene(&engine, &game, &scene, false);
  free_scene(&scene);
  CloseWindow();
  return result;
}

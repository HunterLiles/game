#pragma once
#include "mist.h"
#include "spells.h"
#include "textures.h"

typedef struct {
  CharacterModels models;
  CharacterModels skeleton;
  struct {
    TextureId mask;
    RenderTexture2D shadow;
    Matrix vp;
  } caves[MAX_LEVELS];
  Area *bound;
  RenderTexture2D buffer;
  Layout *layout;
  const Spells *spells;
  Model sword, shield, mace, barrier;
  Mist mist;
  TextureId terrain;
  Model ground, entrance, modules, fir, trees, flower, rock, fireball;
  Shader shader, sky, grass, outline, depth;
  RenderTexture2D exterior_shadow, interior_shadow;
  Textures textures;
  TextureId gusts, ripples, canopy;
  Image gust_field;
  unsigned int grass_vao, grass_indices;
  int grass_density;
  unsigned int grass_cells;
  Vector2 *cells;
  int cell_count;
  int coverage[4];
  float wind_strength, day_phase;
} Renderer;

bool load_renderer(Renderer *renderer, Layout *layout, const Spells *spells,
                   const EngineConfig *engine, const GameConfig *game);
void unload_renderer(Renderer *renderer);
bool resize_renderer(Renderer *renderer, float percent);
void draw_scene(Renderer *renderer, const GameConfig *game, Camera3D camera,
                const Player *player, Vector2 travel, float dt);

bool load_vegetation(Renderer *f, const GameConfig *g);
void draw_grass(Renderer *f, const Player *player, float time,
                const ViewBounds *outdoors);
void draw_props(const Renderer *f, const Area *a, const ViewBounds *bounds,
                float time);
void highlight(Shader shader, int enabled);
void activate_area(Renderer *f);
Matrix bake_shadow(Renderer *f, Area *a, RenderTexture2D target);

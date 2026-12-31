#pragma once
#include "player.h"
#include "textures.h"

enum {
  SLOT_HEAD,
  SLOT_CHEST,
  MAIN_HAND,
  OFFHAND,
  FEET,
  SLOT_POTION,
  SLOT_COUNT = SLOT_POTION + POTION_COUNT
};
enum { COLUMNS = 6, ROWS = 4, CELL_COUNT = SLOT_COUNT + COLUMNS * ROWS };
typedef struct {
  int slot, sprite; // Sprite zero means empty.
} Item;
enum { HOTBAR_SIZE = 6 };
enum { FRAME_HISTORY = 10000 };
typedef struct {
  float samples[FRAME_HISTORY];
  int count, next;
  float refresh, current, average, low;
} FrameStats;

enum { SKILL_NOTICE_LIMIT = 10 };
typedef struct {
  int attribute;
  double expires;
} SkillNotice;

typedef struct {
  FrameStats frames;
  int last_attributes[ATTRIBUTE_COUNT];
  SkillNotice notices[SKILL_NOTICE_LIMIT];
  Ability slots[HOTBAR_SIZE];
  int menu_slot; // One-based, zero closes the menu.
  bool mouse_blocked;
  TextureId sheet, hotbar;
  Item items[CELL_COUNT]; // Equipment first, then storage in row order.
  Rectangle panel, cells[CELL_COUNT], inventory_tabs[2];
  bool show_attributes;
  Vector2 anchor, grab;
  enum { UI_CLOSED, UI_INVENTORY, UI_SKILLS, UI_PAUSE, UI_SETTINGS } open;
  enum { SKILL_FIRE, SKILL_ICE, SKILL_DEFENCE, SKILL_TAB_COUNT } skill_tab;
  bool metrics;
  bool dragging;
  int hovered, selected;
} UI;

bool potion_equipped(const UI *ui, Potion potion);
void style_ui(void);
bool load_ui(UI *ui, Textures *textures, const EngineConfig *engine,
             const Player *player);
void record_frame(FrameStats *frames, float seconds);
Ability hotbar_input(UI *ui, bool *shield);
bool update_ui(UI *ui, Player *player);
void draw_status_bars(Camera3D camera, const Player *player, const Area *area);
bool draw_pause_menu(UI *ui);
void draw_ui(UI *ui, const Textures *textures, const Player *player);

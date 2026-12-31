#include "ui.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

static const Color cell = {85, 85, 85, 255}, frame = {136, 136, 136, 255},
                   hover = {187, 187, 187, 255};

void style_ui(void) {
  GuiLoadStyleDefault();
  GuiSetStyle(DEFAULT, BORDER_WIDTH, 1);
  GuiSetStyle(DEFAULT, BACKGROUND_COLOR, ColorToInt(BLACK));
  GuiSetStyle(DEFAULT, LINE_COLOR, ColorToInt(frame));
  GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, ColorToInt(cell));
  GuiSetStyle(DEFAULT, BORDER_COLOR_FOCUSED, ColorToInt(hover));
  GuiSetStyle(DEFAULT, BORDER_COLOR_PRESSED, ColorToInt(WHITE));
  for (int state = 0; state < 4; state++) {
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL + 3 * state, ColorToInt(BLACK));
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL + 3 * state, ColorToInt(WHITE));
  }
  GuiSetStyle(LABEL, TEXT_ALIGNMENT, TEXT_ALIGN_RIGHT);
}

static void init_inventory(UI *ui, Equipment equipped) {
  *ui = (UI){.slots = {FIREBALL, SHIELD, ICE_SPIKE},
             .anchor = {.5f, .5f},
             .selected = -1,
             .hovered = -1};
  bool worn[] = {equipped.hat, equipped.trimmed_robe, equipped.staff};
  int next = SLOT_COUNT;
  for (int i = 0; i < 3; i++)
    ui->items[worn[i] ? i : next++] = (Item){i, i + 1};
  for (int i = SLOT_POTION; i < SLOT_COUNT; i++)
    ui->items[i] = (Item){i, i + 1};
}

bool potion_equipped(const UI *ui, Potion potion) {
  return ui->items[SLOT_POTION + potion].sprite != 0;
}

bool load_ui(UI *ui, Textures *textures, const EngineConfig *engine,
             const Player *player) {
  init_inventory(ui, player->rig.equipped);
  for (int i = 0; i < ATTRIBUTE_COUNT; i++)
    ui->last_attributes[i] = player->attributes[i];
  ui->metrics = engine->metrics;
  style_ui();
  if (!store_texture(textures, LoadTexture(engine->inventory), &ui->sheet) ||
      !store_texture(textures, LoadTexture(engine->hotbar), &ui->hotbar))
    return false;
  Texture2D sheet = textures->items[ui->sheet];
  SetTextureFilter(sheet, TEXTURE_FILTER_POINT);
  Texture2D hotbar = textures->items[ui->hotbar];
  SetTextureFilter(hotbar, TEXTURE_FILTER_POINT);
  return sheet.width == 16 * SLOT_COUNT && sheet.height == 32 &&
         hotbar.width == 16 * (ABILITY_COUNT - 1) && hotbar.height == 32;
}

static void transfer(UI *ui, Player *player, int from) {
  Item item = ui->items[from];
  if (!item.sprite)
    return;
  int to = item.slot;
  if (from < SLOT_COUNT) {
    to = SLOT_COUNT;
    while (to < CELL_COUNT && ui->items[to].sprite)
      to++;
    if (to == CELL_COUNT)
      return;
  }
  // The source cell always has space for the displaced item.
  ui->items[from] = ui->items[to];
  ui->items[to] = item;
  ui->selected = to;
  if (item.slot >= SLOT_POTION)
    return;
  equip_player(player,
               (Equipment){.hat = ui->items[SLOT_HEAD].sprite != 0,
                           .trimmed_robe = ui->items[SLOT_CHEST].sprite != 0,
                           .staff = ui->items[MAIN_HAND].sprite != 0});
}

static void layout_panel(UI *ui, int w, int h, Vector2 mouse) {
  float size = floorf(fminf(w * .05f, h * .11f));
  if (size < 1)
    size = fminf(w / 11.f, h / 5.f);
  float width = 11 * size, height = 5 * size;
  // Store fractions of the available travel so docked edges survive resizing.
  if (ui->dragging) {
    ui->anchor.x =
        Clamp((mouse.x - ui->grab.x * width) / fmaxf(1, w - width), 0, 1);
    ui->anchor.y =
        Clamp((mouse.y - ui->grab.y * height) / fmaxf(1, h - height), 0, 1);
  }
  float x = roundf(ui->anchor.x * (w - width)),
        y = roundf(ui->anchor.y * (h - height));
  ui->panel = (Rectangle){x, y, width, height};
  for (int i = 0; i < 2; i++)
    ui->inventory_tabs[i] = (Rectangle){
        x + roundf((.125f + 2 * i) * size), y + roundf(.125f * size),
        roundf(1.75f * size), roundf(.5f * size)};
  const Vector2 offsets[SLOT_COUNT] = {
      {1.5f, .75f},
      {1.5f, 2},
      {.25f, 2},
      {2.75f, 2},
      {1.5f, 3.25f},
      [SLOT_POTION + HEALTH_POTION] = {.25f, 3.25f},
      [SLOT_POTION + MANA_POTION] = {2.75f, 3.25f}};
  ui->hovered = -1;
  for (int i = 0; i < CELL_COUNT; i++) {
    int j = i - SLOT_COUNT;
    Vector2 offset = i < SLOT_COUNT
                         ? offsets[i]
                         : (Vector2){4.5f + j % COLUMNS, .5f + j / COLUMNS};
    ui->cells[i] = (Rectangle){x + roundf(offset.x * size),
                               y + roundf(offset.y * size), size, size};
    if (!ui->dragging && (i >= SLOT_COUNT || !ui->show_attributes) &&
        CheckCollisionPointRec(mouse, ui->cells[i]))
      ui->hovered = i;
  }
}

bool update_ui(UI *ui, Player *player) {
  if (!ui->menu_slot && IsKeyPressed(KEY_ESCAPE)) {
    if (ui->open == UI_SETTINGS)
      ui->open = UI_PAUSE;
    else
      ui->open = ui->open == UI_CLOSED ? UI_PAUSE : UI_CLOSED;
  } else if (ui->open == UI_PAUSE || ui->open == UI_SETTINGS)
    return true;
  else if (IsKeyPressed(KEY_K))
    ui->open = ui->open == UI_SKILLS ? UI_CLOSED : UI_SKILLS;
  else if (IsKeyPressed(KEY_C))
    ui->open = ui->open == UI_INVENTORY ? UI_CLOSED : UI_INVENTORY;
  else if (!ui->open)
    return false;

  ui->menu_slot = 0;
  ui->mouse_blocked = IsMouseButtonDown(MOUSE_BUTTON_LEFT) ||
                      IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
  if (ui->open != UI_INVENTORY) {
    ui->dragging = false;
    ui->selected = -1;
    return true;
  }
  Vector2 mouse = GetMousePosition();
  if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
    ui->dragging = false;
  layout_panel(ui, GetScreenWidth(), GetScreenHeight(), mouse);
  if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
    ui->selected = -1;
    if (CheckCollisionPointRec(mouse, ui->inventory_tabs[0]) ||
        CheckCollisionPointRec(mouse, ui->inventory_tabs[1]))
      return true;
    if (ui->hovered >= 0)
      transfer(ui, player, ui->hovered);
    else if (CheckCollisionPointRec(mouse, ui->panel)) {
      ui->dragging = true;
      ui->grab = (Vector2){(mouse.x - ui->panel.x) / ui->panel.width,
                           (mouse.y - ui->panel.y) / ui->panel.height};
    }
  }
  return true;
}

// Adjacent storage cells share one border pixel.
static Rectangle outline(const UI *ui, int index) {
  Rectangle rect = ui->cells[index];
  if (index >= SLOT_COUNT) {
    rect.width++;
    rect.height++;
  }
  return rect;
}

static void draw_attributes(Rectangle panel, float size, const Player *player) {
  static const char *names[ATTRIBUTE_COUNT] = {
      [STRENGTH] = "Strength",   [ENDURANCE] = "Endurance",
      [DEXTERITY] = "Dexterity", [INTELLIGENCE] = "Intelligence",
      [WISDOM] = "Wisdom",       [CHARISMA] = "Charisma"};
  Font font = GuiGetFont();
  int height = GuiGetStyle(DEFAULT, TEXT_SIZE);
  for (int i = 0; i < ATTRIBUTE_COUNT; i++) {
    float y = panel.y + roundf((1.125f + i * .625f) * size - height * .5f);
    float pad = roundf(size * .3f);
    DrawTextEx(font, names[i], (Vector2){panel.x + pad, y}, height, 1, WHITE);
    const char *value = TextFormat("%d", player->attributes[i]);
    float right = panel.x + 4 * size - pad;
    float x = roundf(right - MeasureTextEx(font, value, height, 1).x);
    DrawTextEx(font, value, (Vector2){x, y}, height, 1, WHITE);
  }
}

static void draw_inventory(UI *ui, const Textures *textures,
                           const Player *player) {
  Rectangle panel = ui->panel;
  float size = ui->cells[0].width;
  DrawRectangleRec(panel, BLACK);
  DrawRectangleLinesEx(panel, 1, ui->dragging ? WHITE : frame);
  DrawRectangle(panel.x + 4 * size, panel.y + 1, 1, panel.height - 2, frame);
  GuiSetStyle(DEFAULT, TEXT_SIZE, 10 * (int)fmaxf(1, floorf(size / 32)));
  if (GuiButton(ui->inventory_tabs[0], "Equipment"))
    ui->show_attributes = false;
  if (GuiButton(ui->inventory_tabs[1], "Skills"))
    ui->show_attributes = true;
  DrawRectangleLinesEx(ui->inventory_tabs[ui->show_attributes], 1, WHITE);
  if (ui->show_attributes)
    draw_attributes(panel, size, player);
  int first = ui->show_attributes ? SLOT_COUNT : 0;
  for (int i = first; i < CELL_COUNT; i++) {
    Rectangle rect = ui->cells[i];
    DrawRectangleLinesEx(outline(ui, i), 1, cell);
    int sprite = ui->items[i].sprite;
    if (!sprite && i >= SLOT_COUNT)
      continue;
    Texture2D sheet = textures->items[ui->sheet];
    Rectangle src = {(sprite ? sprite - 1 : i) * 16, sprite ? 0 : 16, 16, 16};
    if (sprite && ui->items[i].slot >= SLOT_POTION) {
      sheet = textures->items[ui->hotbar];
      src = (Rectangle){16 * (ui->items[i].slot - SLOT_POTION), 16, 16, 16};
    }
    float side =
        size >= 32 ? roundf(size * .8f / 16) * 16 : floorf(size * .85f);
    float inset = floorf((size - side) / 2);
    Rectangle dest = {rect.x + inset, rect.y + inset, side, side};
    DrawTexturePro(sheet, src, dest, (Vector2){0}, 0, WHITE);
  }
  if (ui->hovered >= first)
    DrawRectangleLinesEx(outline(ui, ui->hovered), 1, hover);
  if (ui->selected >= first)
    DrawRectangleLinesEx(outline(ui, ui->selected), 1, WHITE);
}

static Rectangle bar_bounds(Camera3D camera, const Character *actor) {
  int w = GetScreenWidth(), h = GetScreenHeight();
  // Keep the stack above the whole body while the head rotates under it.
  Vector3 anchor = actor->roll_remaining > 0
                       ? Vector3Add(actor->position, (Vector3){0, 1.35f, 0})
                       : head_position(actor);
  Vector2 head = GetWorldToScreenEx(anchor, camera, w, h);
  float width = fmaxf(24, roundf(h * .055f));
  float height = fmaxf(4, roundf(h * .008f));
  // Leave room for the crown and brim at any orthographic zoom.
  float clearance = (actor->carries_book   ? .67f
                     : actor->equipped.hat ? .53f
                                           : .16f) *
                    h / camera.fovy;
  float gap = fmaxf(3, roundf(.007f * h));
  return (Rectangle){roundf(head.x - width / 2),
                     roundf(head.y - clearance - gap - height), width, height};
}

static void draw_bar(Rectangle bar, float value, Color color) {
  DrawRectangleRec(bar, BLACK);
  int fill = roundf((bar.width - 2) * Clamp(value, 0, 100) / 100);
  if (fill > 0)
    DrawRectangle(bar.x + 1, bar.y + 1, fill, bar.height - 2, color);
}

static void draw_level(const Player *player) {
  int w = GetScreenWidth(), h = GetScreenHeight();
  Font font = GuiGetFont();
  int size = 10 * (int)fmaxf(1, roundf(h * .0022f));
  const char *level = TextFormat("%d", player->level);
  float width = MeasureTextEx(font, level, size, 1).x;
  Vector2 pos = {roundf((w - width) / 2), h - size - roundf(h * .012f) - 4};
  DrawTextEx(font, level, Vector2Add(pos, (Vector2){1, 1}), size, 1, BLACK);
  DrawTextEx(font, level, pos, size, 1, WHITE);
}

static void draw_skill_notices(UI *ui, const Player *player, int margin) {
  static const char *labels[ATTRIBUTE_COUNT] = {
      [STRENGTH] = "str++",     [ENDURANCE] = "end++", [DEXTERITY] = "dex++",
      [INTELLIGENCE] = "int++", [WISDOM] = "wis++",    [CHARISMA] = "cha++"};
  double now = GetTime();
  for (int i = 0; i < ATTRIBUTE_COUNT; i++) {
    if (player->attributes[i] > ui->last_attributes[i]) {
      for (int j = SKILL_NOTICE_LIMIT - 1; j > 0; j--)
        ui->notices[j] = ui->notices[j - 1];
      ui->notices[0] = (SkillNotice){i, now + 2.5};
    }
    ui->last_attributes[i] = player->attributes[i];
  }

  int h = GetScreenHeight();
  int size = 10 * (int)fmaxf(1, roundf(h * .0022f));
  int right = GetScreenWidth() - margin;
  Font font = GuiGetFont();
  for (int i = 0; i < SKILL_NOTICE_LIMIT; i++) {
    SkillNotice notice = ui->notices[i];
    if (notice.expires <= now)
      break;
    float alpha = fminf(1, (notice.expires - now) / .75);
    const char *text = labels[notice.attribute];
    Vector2 pos = {right - roundf(MeasureTextEx(font, text, size, 1).x),
                   h - margin - size - i * (size + size / 2)};
    DrawTextEx(font, text, Vector2Add(pos, (Vector2){1, 1}), size, 1,
               Fade(BLACK, alpha));
    DrawTextEx(font, text, pos, size, 1, Fade(WHITE, alpha));
  }
}

static void draw_damage(const DamageNumber *numbers, Rectangle bar) {
  static const Color colors[] = {
      [DAMAGE_PHYSICAL] = {255, 255, 255, 255},
      [DAMAGE_FIRE] = {255, 65, 54, 255},
      [DAMAGE_ICE] = {77, 179, 255, 255},
      [DAMAGE_BLOCKED] = {230, 234, 240, 255},
  };
  Font font = GuiGetFont();
  int size = 10 * (int)fmaxf(1, roundf(GetScreenHeight() * .0022f));
  float bottom = bar.y - 3;
  for (int i = 0; i < DAMAGE_SLOTS; i++) {
    DamageNumber hit = numbers[i];
    if (hit.life <= 0)
      break;
    const char *text = hit.type == DAMAGE_BLOCKED ? "BLOCKED"
                       : hit.amount < .5f
                           ? "<1"
                           : TextFormat("%.0f", roundf(hit.amount));
    float width = MeasureTextEx(font, text, size, 1).x;
    float rise = size * 1.5f * (1 - hit.life * hit.life);
    Vector2 pos = {roundf(bar.x + (bar.width - width) / 2),
                   roundf(fminf(bottom, bar.y - 3 - rise) - size)};
    bottom = pos.y - 2;
    float alpha = fminf(1, hit.life * 1.8f);
    DrawTextEx(font, text, Vector2Add(pos, (Vector2){1, 1}), size, 1,
               Fade(BLACK, alpha));
    DrawTextEx(font, text, pos, size, 1, Fade(colors[hit.type], alpha));
  }
}

void draw_status_bars(Camera3D camera, const Player *player, const Area *area) {
  const Color health = {188, 49, 58, 255};
  const Color mana = {47, 104, 194, 255};
  const Color stamina = {53, 151, 81, 255};
  Rectangle bar = bar_bounds(camera, &player->rig);
  // Grow upward so the bottom bar always clears the head or hat.
  Rectangle stack = bar;
  stack.y -= 2 * bar.height;
  stack.height *= 3;
  for (int i = 0; i < area->count; i++) {
    const Enemy *enemy = &area->enemies[i];
    if ((enemy->health <= 0 && enemy->numbers[0].life <= 0) ||
        (area->cave &&
         (player->passage < 1 ||
          Vector3Distance(player->rig.position, enemy->rig.position) >=
              CAVE_VISIBILITY)))
      continue;
    Rectangle foe = bar_bounds(camera, &enemy->rig);
    if (CheckCollisionRecs(stack, foe))
      foe.y = stack.y - foe.height - 2;
    if (enemy->health > 0)
      draw_bar(foe, 100 * enemy->health / enemy->maximum, health);
    if (enemy->numbers[0].life > 0)
      draw_damage(enemy->numbers, foe);
  }
  draw_bar(bar, player->stats.stamina, stamina);
  bar.y -= bar.height;
  draw_bar(bar, player->stats.mana, mana);
  bar.y -= bar.height;
  draw_bar(bar, player->stats.health, health);
  if (player->numbers[0].life > 0)
    draw_damage(player->numbers, bar);
}

void record_frame(FrameStats *frames, float seconds) {
  if (seconds <= 0 || !isfinite(seconds))
    return;
  frames->samples[frames->next] = seconds;
  frames->next = (frames->next + 1) % FRAME_HISTORY;
  if (frames->count < FRAME_HISTORY)
    frames->count++;
  frames->refresh += seconds;
  if (frames->current > 0 && frames->refresh < .25f)
    return;
  frames->refresh = 0;
  frames->current = seconds;

  // Keep the slowest 0.1% in descending order without sorting the history.
  float worst[FRAME_HISTORY / 1000] = {0};
  int n = (frames->count + 999) / 1000;
  double total = 0;
  for (int i = 0; i < frames->count; ++i) {
    float sample = frames->samples[i];
    total += sample;
    if (sample <= worst[n - 1])
      continue;
    int j = n - 1;
    while (j > 0 && sample > worst[j - 1]) {
      worst[j] = worst[j - 1];
      --j;
    }
    worst[j] = sample;
  }
  frames->average = total / frames->count;
  float slow = 0;
  for (int i = 0; i < n; ++i)
    slow += worst[i];
  frames->low = slow / n;
}

static void draw_potions(const UI *ui, Texture2D sheet, int x, int y,
                         int height, const float remaining[POTION_COUNT]) {
  int size = (height - 2) / 2;
  int font = size >= 40 ? 20 : 10;
  int side = size - font / 2;
  Font face = GuiGetFont();
  for (int i = 0; i < POTION_COUNT; i++) {
    int top = y + i * (height - size);
    Rectangle slot = {x, top, size, size};
    DrawRectangleRec(slot, BLACK);
    Rectangle src = {16 * i, 16, 16, 16};
    Rectangle dest = {x + size - side - 1, top + size - side - 1, side, side};
    bool equipped = potion_equipped(ui, i);
    if (equipped)
      DrawTexturePro(sheet, src, dest, (Vector2){0}, 0, WHITE);
    if (equipped && remaining[i] > 0) {
      DrawRectangleRec(slot, Fade(BLACK, .58f));
      const char *seconds = TextFormat("%d", (int)ceilf(remaining[i]));
      float width = MeasureTextEx(face, seconds, font, 1).x;
      DrawTextEx(
          face, seconds,
          (Vector2){x + floorf((size - width) / 2), top + (size - font) / 2},
          font, 1, WHITE);
    } else {
      DrawTextEx(face, i == HEALTH_POTION ? "Q" : "E",
                 (Vector2){x + 2, top + 2}, font, 1, equipped ? WHITE : frame);
    }
    DrawRectangleLinesEx(slot, 1, cell);
  }
}

typedef struct {
  int size, pad, margin, font;
} Hotbar;

static Hotbar hotbar_layout(void) {
  int w = GetScreenWidth(), h = GetScreenHeight();
  int margin = 10 * (int)fmaxf(1, roundf(fminf(h * .018f, w * .014f) / 10));
  int size = fmaxf(40, floorf(fminf(w * .045f, h * .08f)));
  int pad = fmaxf(2, roundf(size * .07f));
  return (Hotbar){size, pad, margin, 10 * (int)fmaxf(1, roundf(size * .025f))};
}

static Rectangle slot_rect(Hotbar bar, int key) {
  return (Rectangle){bar.margin + (key - 1) * (bar.size + bar.pad), bar.margin,
                     bar.size, bar.size};
}

static const char *ability_names[ABILITY_COUNT] = {"Clear", "Fireball",
                                                   "Shield", "Ice Spike"};

static void skill_node(Vector2 center, int size) {
  Rectangle box = {center.x - size / 2, center.y - size / 2, size, size};
  DrawRectangleRec(box, BLACK);
  DrawRectangleLinesEx(
      box, 1, CheckCollisionPointRec(GetMousePosition(), box) ? hover : cell);
}

// Paths use local coordinates in units of the spacing between skills.
static void skill_path(Vector2 origin, int unit, const Vector2 *points,
                       int count, float angle) {
  int size = 2 * roundf(unit * .35f);
  Vector2 previous = origin;
  for (int i = 0; i < count; i++) {
    Vector2 offset = Vector2Scale(Vector2Rotate(points[i], angle), unit);
    Vector2 next = {origin.x + roundf(offset.x), origin.y + roundf(offset.y)};
    if (i) {
      DrawLineV(previous, next, frame);
      skill_node(previous, size);
    }
    previous = next;
  }
  skill_node(previous, size);
}

static void draw_skill_tree(UI *ui, Texture2D sheet) {
  static const char *tabs[SKILL_TAB_COUNT] = {"Fire", "Ice", "Defence"};
  static const Ability spells[SKILL_TAB_COUNT] = {FIREBALL, ICE_SPIKE, SHIELD};
  int w = GetScreenWidth(), h = GetScreenHeight();
  int unit = fmaxf(1, floorf(fminf(w * .03f, h * .045f)));
  Rectangle panel = {w / 2 - 9 * unit, h / 2 - 6 * unit, 18 * unit, 12 * unit};
  DrawRectangleRec(panel, BLACK);
  DrawRectangleLinesEx(panel, 1, frame);
  GuiSetStyle(DEFAULT, TEXT_SIZE, 10 * (int)fmaxf(1, roundf(unit / 20.f)));
  Rectangle tabs_rect[SKILL_TAB_COUNT];
  for (int i = 0; i < SKILL_TAB_COUNT; i++) {
    tabs_rect[i] = (Rectangle){panel.x + unit, panel.y + unit + i * 2 * unit,
                               4 * unit, floorf(1.5f * unit)};
    if (GuiButton(tabs_rect[i], tabs[i]))
      ui->skill_tab = i;
  }
  DrawRectangleLinesEx(tabs_rect[ui->skill_tab], 1, WHITE);

  Vector2 center = {w / 2 + 2 * unit, h / 2};
  Vector2 root = center;
  if (ui->skill_tab == SKILL_FIRE) {
    const Vector2 flame[] = {
        {0, 5},     {-1.6, 4.6}, {-3, 3.5},    {-3.8, 2},  {-3.8, .3},
        {-3, -1.6}, {-2.3, .2},  {-1.3, -1.6}, {-1, -3.3}, {-1.6, -5},
        {.2, -4},   {1.5, -2.5}, {2, -.6},     {3, -2},    {3.8, 0},
        {3.8, 2},   {3, 3.5},    {1.6, 4.6},   {0, 5},     {-1.4, 3.2},
        {-.8, 1.7}, {0, 0},      {1.3, 1.9},   {1.6, 3.4}, {0, 5}};
    skill_path(center, unit, flame, sizeof flame / sizeof *flame, 0);
    root.y += 5 * unit;
  } else if (ui->skill_tab == SKILL_ICE) {
    const Vector2 arm[] = {{0, 0}, {0, -1.6}, {0, -3.2}, {0, -5}};
    const Vector2 fork[] = {{-1.2, -4.1}, {0, -3.2}, {1.2, -4.1}};
    for (int i = 0; i < 6; i++) {
      skill_path(center, unit, arm, 4, i * PI / 3);
      skill_path(center, unit, fork, 3, i * PI / 3);
    }
  } else {
    const Vector2 rim[] = {{0, -5}, {-2, -4.2},  {-4, -3.8},  {-4, -2},
                           {-4, 0}, {-3.5, 1.8}, {-2.6, 3.2}, {-1.4, 4.2},
                           {0, 5},  {1.4, 4.2},  {2.6, 3.2},  {3.5, 1.8},
                           {4, 0},  {4, -2},     {4, -3.8},   {2, -4.2},
                           {0, -5}};
    const Vector2 spine[] = {{0, -5},  {0, -3.5}, {0, -2}, {0, 0},
                             {0, 1.7}, {0, 3.4},  {0, 5}};
    const Vector2 cross[] = {{-4, -2}, {-2, -2}, {0, -2}, {2, -2}, {4, -2}};
    skill_path(center, unit, rim, sizeof rim / sizeof *rim, 0);
    skill_path(center, unit, spine, 7, 0);
    skill_path(center, unit, cross, 5, 0);
  }
  int side = 2 * roundf(unit * .3f);
  Rectangle src = {(spells[ui->skill_tab] - 1) * 16, 0, 16, 16};
  Rectangle dest = {root.x - side / 2, root.y - side / 2, side, side};
  DrawTexturePro(sheet, src, dest, (Vector2){0}, 0, WHITE);
}

static const Ability choices[] = {FIREBALL, SHIELD, ICE_SPIKE, ABILITY_NONE};

static Rectangle option_rect(Hotbar bar, int key, int row) {
  Rectangle r = slot_rect(bar, key);
  int height = bar.font + bar.pad * 3 + 4;
  return (Rectangle){r.x, r.y + r.height + bar.pad + row * height,
                     bar.font * 7 + bar.pad * 2 + height, height};
}

// Clicks in the menu never double as casts, even for a held shield.
Ability hotbar_input(UI *ui, bool *shield) {
  Hotbar bar = hotbar_layout();
  Vector2 mouse = GetMousePosition();
  bool left = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
  bool right = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
  if (!IsMouseButtonDown(0) && !IsMouseButtonDown(1))
    ui->mouse_blocked = false;
  int hovered = 0;
  for (int key = 1; key <= HOTBAR_SIZE; key++)
    if (CheckCollisionPointRec(mouse, slot_rect(bar, key)))
      hovered = key;
  if (ui->menu_slot && IsKeyPressed(KEY_ESCAPE)) {
    ui->menu_slot = 0;
    return ABILITY_NONE;
  }
  if ((left || right) && (hovered || ui->menu_slot)) {
    if (left && ui->menu_slot)
      for (int i = 0; i < ABILITY_COUNT; i++)
        if (CheckCollisionPointRec(mouse, option_rect(bar, ui->menu_slot, i)))
          ui->slots[ui->menu_slot - 1] = choices[i];
    ui->menu_slot = left && hovered != ui->menu_slot ? hovered : 0;
    ui->mouse_blocked = true;
    return ABILITY_NONE;
  }
  if (ui->menu_slot)
    return ABILITY_NONE;
  Ability cast = ABILITY_NONE;
  for (int key = 1; key <= HOTBAR_SIZE; key++) {
    Ability choice = ui->slots[key - 1];
    bool mouse_key = key <= 2 && !ui->mouse_blocked && !hovered;
    if (choice == SHIELD)
      *shield |= IsKeyDown(KEY_ZERO + key) ||
                 (mouse_key && IsMouseButtonDown(key - 1));
    else if (choice && (IsKeyPressed(KEY_ZERO + key) ||
                        (mouse_key && IsMouseButtonPressed(key - 1))))
      cast = choice;
  }
  return cast;
}

static void draw_hotbar(const UI *ui, const Player *player, Texture2D sheet,
                        Hotbar bar) {
  int size = bar.size, pad = bar.pad, margin = bar.margin, font = bar.font;
  Font face = GuiGetFont();
  float width = MeasureTextEx(face, "2/RMB", font, 1).x;
  if (width > size - 2 * pad)
    font = floorf(font * (size - 2 * pad) / width);
  int room = size - font - 2 * pad;
  int side = room >= 16 ? room / 16 * 16 : room;
  for (int key = 1; key <= HOTBAR_SIZE; key++) {
    Rectangle rect = slot_rect(bar, key);
    int x = rect.x;
    Ability choice = ui->slots[key - 1];
    bool active = ui->menu_slot == key ||
                  (player->rig.cast_phase > 0 && choice == player->casting) ||
                  (choice == SHIELD && player->rig.shield_time > 0);
    DrawRectangleRec(rect, BLACK);
    bool over = !ui->open && CheckCollisionPointRec(GetMousePosition(), rect);
    DrawRectangleLinesEx(rect, 1, active ? WHITE : over ? hover : cell);
    if (choice) {
      Rectangle src = {(choice - 1) * 16, 0, 16, 16};
      Rectangle dest = {x + (size - side) / 2,
                        margin + pad + font + (room - side) / 2, side, side};
      DrawTexturePro(sheet, src, dest, (Vector2){0}, 0, WHITE);
    }
    const char *label = key == 1   ? "1/LMB"
                        : key == 2 ? "2/RMB"
                                   : TextFormat("%d", key);
    DrawTextEx(face, label, (Vector2){x + pad, margin + pad}, font, 1, WHITE);
  }
  draw_potions(ui, sheet, margin + HOTBAR_SIZE * (size + pad), margin, size,
               player->potion_remaining);
  if (ui->menu_slot) {
    GuiSetStyle(DEFAULT, TEXT_SIZE, bar.font);
    GuiSetStyle(LABEL, TEXT_ALIGNMENT, TEXT_ALIGN_LEFT);
    for (int i = 0; i < ABILITY_COUNT; i++) {
      Ability choice = choices[i];
      Rectangle row = option_rect(bar, ui->menu_slot, i);
      bool over = CheckCollisionPointRec(GetMousePosition(), row);
      DrawRectangleRec(row, BLACK);
      DrawRectangleLinesEx(row, 1,
                           ui->slots[ui->menu_slot - 1] == choice ? WHITE
                           : over                                 ? hover
                                                                  : cell);
      if (choice) {
        int side = row.height >= 36 ? 32 : 16;
        float inset = floorf((row.height - side) / 2);
        Rectangle icon = {row.x + inset, row.y + inset, side, side};
        DrawTexturePro(sheet, (Rectangle){16 * (choice - 1), 0, 16, 16}, icon,
                       (Vector2){0}, 0, WHITE);
      }
      row.x += row.height;
      row.width -= row.height;
      GuiLabel(row, ability_names[choice]);
    }
    GuiSetStyle(LABEL, TEXT_ALIGNMENT, TEXT_ALIGN_RIGHT);
    GuiSetStyle(DEFAULT, TEXT_SIZE, bar.margin);
  }
}

static void draw_performance(const FrameStats *frames, int font) {
  int w = GetScreenWidth();
  GuiSetStyle(DEFAULT, TEXT_SIZE, font);
  int row = font + 4, width = 17 * font;
  int x = w - font - width;
  DrawRectangle(x, font, width, 3 * row + 4, BLACK);
  const char *labels[] = {"Current", "Average", "0.1% low"};
  const float times[] = {frames->current, frames->average, frames->low};
  for (int i = 0; i < 3; i++) {
    int y = font + 2 + i * row;
    GuiLabel((Rectangle){x, y, 5 * font, row}, labels[i]);
    GuiLabel((Rectangle){x + 5 * font, y, 5 * font, row},
             times[i] > 0 ? TextFormat("%.0f FPS", 1.0 / times[i]) : "-- FPS");
    GuiLabel((Rectangle){x + 10 * font, y, 6.5f * font, row},
             times[i] > 0 ? TextFormat("%.2f ms", 1000.0 * times[i]) : "-- ms");
  }
}

// Return true to leave the game or end the current editor playtest.
bool draw_pause_menu(UI *ui) {
  int w = GetScreenWidth(), h = GetScreenHeight();
  int height = roundf(fminf(w * .05f, h * .07f));
  int width = 5 * height, gap = roundf(height * .15f);
  int rows = ui->open == UI_SETTINGS ? 2 : 3;
  Rectangle button = {(w - width) / 2,
                      (h - rows * height - (rows - 1) * gap) / 2, width,
                      height};
  DrawRectangle(0, 0, w, h, Fade(BLACK, .55f));
  GuiSetStyle(DEFAULT, TEXT_SIZE, 10 * (int)fmaxf(1, roundf(height * .04f)));
  bool exit = false;
  if (ui->open == UI_SETTINGS) {
    if (GuiButton(button, ui->metrics ? "Metrics  ON" : "Metrics  OFF"))
      ui->metrics = !ui->metrics;
    button.y += height + gap;
    if (GuiButton(button, "Back"))
      ui->open = UI_PAUSE;
  } else {
    if (GuiButton(button, "Resume"))
      ui->open = UI_CLOSED;
    button.y += height + gap;
    if (GuiButton(button, "Settings"))
      ui->open = UI_SETTINGS;
    button.y += height + gap;
    exit = GuiButton(button, "Exit");
  }
  if (ui->metrics)
    draw_performance(&ui->frames, hotbar_layout().margin);
  return exit;
}

void draw_ui(UI *ui, const Textures *textures, const Player *player) {
  Hotbar bar = hotbar_layout();
  GuiSetStyle(DEFAULT, TEXT_SIZE, bar.margin);
  if (ui->metrics)
    draw_performance(&ui->frames, bar.margin);
  draw_hotbar(ui, player, textures->items[ui->hotbar], bar);
  draw_level(player);
  draw_skill_notices(ui, player, bar.margin);
  if (ui->open == UI_SKILLS)
    draw_skill_tree(ui, textures->items[ui->hotbar]);
  else if (ui->open == UI_INVENTORY)
    draw_inventory(ui, textures, player);
}

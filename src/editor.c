#include "editor.h"
#include "raygui.h"
#include "raymath.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HISTORY = 20, SELECT = -1, OBJECT = 5 };
typedef enum {
  NONE,
  NEW,
  OPEN,
  SAVE,
  COPY,
  PLAY,
  QUIT,
  SWITCH,
  ADD_CAVE,
  ADD_SURFACE,
  UNDO,
  REDO
} Action;
typedef struct {
  Scene scene;
  int level;
} Snapshot;
typedef struct {
  Snapshot items[HISTORY];
  int count;
} Stack;
typedef enum { CLOSED, SCENES, LEVELS, BRUSHES, VARIANTS, LINKS } Menu;
typedef struct {
  Menu type;
  Rectangle anchor;
  int scroll, count, current, kind;
  int ids[9999];
} Dropdown;
typedef struct {
  Scene *scene;
  Stack undo, redo;
  int level, next, tool, variant, brush, link, number;
  uint32_t selected;
  bool dirty, rectangle, painting, erase, dragging;
  Vector2 origin, anchor, last;
  float zoom;
  Action confirm;
  bool resume, armed;
  Dropdown menu;
  Texture2D terrain, marker;
  int first_row, end_row;
  Interior *preview;
  Texture2D footprint;
  uint16_t previous[31 * 31];
  uint32_t previous_id;
  char path[512], message[256];
} Editor;

static const char *names[] = {"Tree",     "Rock",     "Flower", "Player",
                              "Skeleton", "Entrance", "Return"};
static const int variants[] = {
    4, ROCK_VARIANTS, FLOWER_VARIANTS, 1, LOADOUT_COUNT, 1, 1};
static const Color markers[] = {{32, 134, 85, 255},
                                {142, 151, 160, 255},
                                {246, 183, 84, 255},
                                SKYBLUE,
                                PINK,
                                VIOLET,
                                VIOLET};
static const Color tiles[] = {{17, 17, 20, 255},
                              {39, 74, 53, 255},
                              {149, 100, 67, 255},
                              {81, 84, 94, 255},
                              {119, 119, 119, 255}};

static bool clone(Scene *dest, const Scene *src) {
  *dest = *src;
  dest->detached = NULL;
  dest->detached_count = 0;
  dest->count = 0;
  for (int i = 0; i < src->count; i++) {
    if (!copy_level(dest->levels + i, src->levels + i)) {
      free_scene(dest);
      return false;
    }
    dest->count++;
  }
  if (src->detached_count) {
    dest->detached = calloc(src->detached_count, sizeof(Level));
    if (!dest->detached) {
      free_scene(dest);
      return false;
    }
    for (int i = 0; i < src->detached_count; i++) {
      if (!copy_level(dest->detached + i, src->detached + i)) {
        free_scene(dest);
        return false;
      }
      dest->detached_count++;
    }
  }
  return true;
}
static void clear_stack(Stack *s) {
  while (s->count)
    free_scene(&s->items[--s->count].scene);
}
static void push(Stack *stack, Snapshot snap) {
  if (stack->count == HISTORY) {
    free_scene(&stack->items[0].scene);
    memmove(stack->items, stack->items + 1, (HISTORY - 1) * sizeof snap);
    stack->count--;
  }
  stack->items[stack->count++] = snap;
}
static bool checkpoint(Editor *e) {
  Snapshot snap = {.level = e->level};
  if (!clone(&snap.scene, e->scene)) {
    strcpy(e->message, "Out of memory");
    return false;
  }
  push(&e->undo, snap);
  clear_stack(&e->redo);
  e->dirty = true;
  e->message[0] = 0;
  return true;
}
static void focus(Editor *e, int index) {
  e->menu.type = CLOSED;
  e->first_row = 0;
  e->end_row = e->scene->levels[index].side;
  e->previous_id = 0;
  e->armed = false;
  e->level = index;
  e->selected = 0;
  e->tool = SELECT;
  e->variant = 0;
  e->painting = e->dragging = false;
  Level *l = e->scene->levels + index;
  e->zoom =
      l->type == SURFACE ? 12 : floorf(GetScreenHeight() * .78f / l->side);
  e->origin = (Vector2){GetScreenWidth() * .61f - e->zoom * l->side / 2,
                        GetScreenHeight() * .52f - e->zoom * l->side / 2};
}
static void restore(Editor *e, Stack *from, Stack *to) {
  if (!from->count)
    return;
  uint32_t previous = e->scene->levels[e->level].id;
  push(to, (Snapshot){*e->scene, e->level});
  Snapshot s = from->items[--from->count];
  *e->scene = s.scene;
  e->first_row = 0;
  e->end_row = e->scene->levels[s.level].side;
  e->link = 0;
  if (s.level != e->level || s.scene.levels[s.level].id != previous)
    focus(e, s.level);
  e->dirty = true;
  e->selected = 0;
  e->message[0] = 0;
}
static Level *detached_cave(Scene *s, uint32_t id) {
  for (int i = 0; i < s->detached_count; i++)
    if (s->detached[i].id == id)
      return s->detached + i;
  return NULL;
}
static int next_id(Scene *s) {
  for (int i = 1; i <= 9999; i++)
    if (!find_level(s, i) && !detached_cave(s, i) &&
        !FileExists(TextFormat("assets/levels/%04d.level", i)))
      return i;
  return 0;
}
static Prop placement(int kind, Vector3 pos) {
  return (Prop){.kind = kind, .position = pos, .size = 1, .height = 1};
}
static bool append_level(Scene *s, LevelType type) {
  if (s->count == MAX_LEVELS)
    return false;
  Level *l = s->levels + s->count;
  if (!new_level(l, next_id(s), type, type == SURFACE ? 512 : 9))
    return false;
  if (type == SURFACE) {
    for (int k = 0; k < l->side * l->side; k++)
      l->cells[k] = 1;
  } else
    l->cells[l->side / 2] = 1;
  if (!add_object(l, placement(type == SURFACE ? START : EXIT, (Vector3){0}))) {
    free_level(l);
    return false;
  }
  s->count++;
  if (type == SURFACE)
    s->start = l->id;
  return true;
}
static void replace(Editor *e, Scene *next, const char *path) {
  clear_stack(&e->undo);
  clear_stack(&e->redo);
  free_scene(e->scene);
  *e->scene = *next;
  if (e->preview)
    e->preview->side = 0;
  snprintf(e->path, sizeof e->path, "%s", path);
  e->dirty = !path[0];
  e->message[0] = 0;
  e->link = 0;
  focus(e, find_level(e->scene, next->start) - e->scene->levels);
}
// Save As gets independent level IDs, including both ends of every link.
static bool renumber(Scene *s) {
  for (int i = 0; i < s->count + s->detached_count; i++) {
    Level *level = stored_level(s, i);
    unsigned old = level->id, id = next_id(s);
    if (!id)
      return false;
    level->id = id;
    if (s->start == old)
      s->start = id;
    for (int j = 0; j < s->links; j++) {
      Link *b = s->link + j;
      if (b->from == old)
        b->from = id;
      if (b->to == old)
        b->to = id;
    }
  }
  return true;
}
static void remove_cave(Editor *e, Level *cave) {
  Scene *s = e->scene;
  if (!cave || cave->type != INTERIOR)
    return;
  Level *layouts =
      realloc(s->detached, (s->detached_count + 1) * sizeof(Level));
  if (!layouts) {
    strcpy(e->message, "Cannot retain cave layout");
    return;
  }
  s->detached = layouts;
  layouts[s->detached_count++] = *cave;
  uint32_t id = cave->id, surface = s->start;
  for (int i = 0; i < s->links; i++) {
    Link link = s->link[i];
    if (link.to != id)
      continue;
    surface = link.from;
    Level *from = find_level(s, surface);
    Prop *door = find_object(from, link.door);
    if (door)
      *door = from->objects[--from->count];
    s->link[i] = s->link[--s->links];
    break;
  }
  int index = cave - s->levels;
  s->count--;
  memmove(cave, cave + 1, (s->count - index) * sizeof(Level));
  s->levels[s->count] = (Level){0};
  if (e->level == index)
    focus(e, find_level(s, surface) - s->levels);
  else if (e->level > index)
    e->level--;
  e->selected = 0;
  e->link = 0;
  snprintf(e->message, sizeof e->message,
           "Cave %04u removed. Layout available under Entrance.", id);
}
static void remove_object(Editor *e, Level *l, Prop *p) {
  if (!p || p->kind == START)
    return;
  if (p->kind == EXIT) {
    remove_cave(e, l);
    return;
  }
  Scene *s = e->scene;
  if (p->kind == ENTRANCE)
    for (int i = 0; i < s->links; i++)
      if (s->link[i].from == l->id && s->link[i].door == p->id) {
        remove_cave(e, find_level(s, s->link[i].to));
        return;
      }
  *p = l->objects[--l->count];
}
static Prop *by_kind(Level *l, int kind) {
  for (int i = 0; i < l->count; i++)
    if (l->objects[i].kind == kind)
      return &l->objects[i];
  return NULL;
}
static bool available(Scene *s, Level *l) {
  if (!l || l->type != INTERIOR)
    return false;
  for (int i = 0; i < s->links; i++)
    if (s->link[i].to == l->id)
      return false;
  return true;
}

static void place(Editor *e, Vector3 pos) {
  Scene *s = e->scene;
  Level *l = s->levels + e->level;
  int kind = e->tool - OBJECT;
  if (kind == START) {
    by_kind(l, START)->position = pos;
    return;
  }
  Prop item = placement(kind, pos);
  item.variant = e->variant;
  Prop *p = add_object(l, item);
  if (!p) {
    strcpy(e->message, "Cannot add object");
    return;
  }
  if (kind != ENTRANCE)
    return;

  Level *to = find_level(s, e->link);
  if (!available(s, to)) {
    Level *saved = detached_cave(s, e->link);
    if (saved && s->count < MAX_LEVELS) {
      s->levels[s->count++] = *saved;
      *saved = s->detached[--s->detached_count];
    } else if (!append_level(s, INTERIOR)) {
      l->count--;
      strcpy(e->message, "Cannot add cave. Check the scene level limit.");
      return;
    }
    to = s->levels + s->count - 1;
  }
  s->link[s->links++] = (Link){l->id, p->id, to->id, by_kind(to, EXIT)->id};
  e->link = 0;
  snprintf(e->message, sizeof e->message, "Linked to Cave %04u", to->id);
}

static Vector3 position(Level *l, Vector2 point) {
  float half = l->side * l->cell / 2;
  return (Vector3){point.x * l->cell - half, 0,
                   (l->type == SURFACE ? half : .5f) - point.y * l->cell};
}
static Vector2 project(Editor *e, Level *l, Prop *p) {
  Vector3 start = position(l, (Vector2){0});
  return Vector2Add(e->origin, Vector2Scale((Vector2){p->position.x - start.x,
                                                      start.z - p->position.z},
                                            e->zoom / l->cell));
}
static void paint(Editor *e, Level *l, Vector2 a, Vector2 b) {
  int margin = e->rectangle ? 0 : e->brush - 1;
  int x0 = fmaxf(0, fminf(a.x, b.x) - margin);
  int y0 = fmaxf(0, fminf(a.y, b.y) - margin);
  int x1 = fminf(l->side - 1, fmaxf(a.x, b.x) + margin);
  int y1 = fminf(l->side - 1, fmaxf(a.y, b.y) + margin);
  int value = e->erase ? 0 : e->tool;
  for (int y = y0; y <= y1; y++) {
    bool changed = false;
    for (int x = x0; x <= x1; x++) {
      uint16_t *cell = &l->cells[y * l->side + x];
      if (*cell != value) {
        *cell = value;
        changed = true;
      }
    }
    if (changed && l->type == SURFACE) {
      e->first_row = fminf(e->first_row, y);
      e->end_row = fmaxf(e->end_row, y + 1);
    }
  }
}
static Rectangle rect(Editor *e, Vector2 a, Vector2 b, int m) {
  return (Rectangle){e->origin.x + (fminf(a.x, b.x) - m) * e->zoom,
                     e->origin.y + (fminf(a.y, b.y) - m) * e->zoom,
                     (fabsf(a.x - b.x) + 1 + 2 * m) * e->zoom,
                     (fabsf(a.y - b.y) + 1 + 2 * m) * e->zoom};
}
static bool linked(Scene *s, Level *l, Prop *p) {
  if (p->kind != EXIT && p->kind != ENTRANCE)
    return true;
  for (int i = 0; i < s->links; i++) {
    Link b = s->link[i];
    if ((p->kind == EXIT && b.to == l->id) ||
        (b.from == l->id && b.door == p->id))
      return true;
  }
  return false;
}
// A cave cell is nine metres wide. Show the actual half-metre floor
// squares so spawns can be placed clear of walls and barrels.
static void preview(Editor *e, Level *l, bool connected_grid) {
  if (!connected_grid) {
    e->previous_id = 0;
    return;
  }
  size_t size = l->side * l->side * sizeof(uint16_t);
  if (e->previous_id == l->id && !memcmp(l->cells, e->previous, size))
    return;
  if (!e->preview)
    e->preview = calloc(1, sizeof(Interior));
  if (!e->preview)
    return;
  if (!preview_interior(e->preview, l, e->scene->assets[MODULE_MODEL])) {
    e->previous_id = 0;
    return;
  }
  if (e->footprint.id)
    UnloadTexture(e->footprint);
  int n = l->side * 18;
  Image mask = GenImageColor(n, n, BLANK);
  for (int z = 0; z < n; z++)
    for (int x = 0; x < n; x++) {
      Vector3 p = position(l, (Vector2){(x + .5f) / 18, (z + .5f) / 18});
      if (!floor_at(e->preview, p.x, p.z))
        ImageDrawPixel(&mask, x, z, Fade(BLACK, .65f));
      else if (!fits(e->preview, p))
        ImageDrawPixel(&mask, x, z, Fade(BLACK, .25f));
      else if (l->model[0]) {
        float h = floor_height(e->preview, p.x, p.z);
        ImageDrawPixel(
            &mask, x, z,
            Fade(h > 0 ? WHITE : BLACK, fminf(.4f, fabsf(h) * .33f)));
      }
    }
  e->footprint = LoadTextureFromImage(mask);
  UnloadImage(mask);
  e->previous_id = l->id;
  memcpy(e->previous, l->cells, size);
}
// One nearest-filtered texel per surface cell. Panning and zooming reuse it.
static void surface(Editor *e, Level *l) {
  int n = l->side;
  if (e->terrain.width != n) {
    if (e->terrain.id)
      UnloadTexture(e->terrain);
    e->terrain = (Texture2D){0};
    e->first_row = 0;
    e->end_row = n;
  }
  // Coalesce a brush stroke into one upload of the affected rows per frame.
  if (e->first_row < e->end_row) {
    int rows = e->end_row - e->first_row;
    Image image = GenImageColor(n, rows, BLANK);
    Color *pixels = image.data;
    for (int i = 0; i < n * rows; i++)
      pixels[i] = tiles[l->cells[e->first_row * n + i]];
    if (!e->terrain.id) {
      e->terrain = LoadTextureFromImage(image);
      SetTextureFilter(e->terrain, TEXTURE_FILTER_POINT);
    } else
      UpdateTextureRec(e->terrain, (Rectangle){0, e->first_row, n, rows},
                       pixels);
    UnloadImage(image);
    e->first_row = n;
    e->end_row = 0;
  }
  DrawTextureEx(e->terrain, e->origin, 0, e->zoom, WHITE);
  if (e->zoom <= 7)
    return;
  float span = n * e->zoom;
  Color line = Fade(BLACK, .32f);
  for (int i = 0; i <= n; i++) {
    float offset = i * e->zoom;
    DrawRectangle(roundf(e->origin.x + offset), roundf(e->origin.y), 1, span,
                  line);
    DrawRectangle(roundf(e->origin.x), roundf(e->origin.y + offset), span, 1,
                  line);
  }
}
static void draw_marker(Texture2D disk, Vector2 center, float radius,
                        Color tint) {
  Vector2 corner = {center.x - radius, center.y - radius};
  DrawTextureEx(disk, corner, 0, 2 * radius / disk.width, tint);
}

static void canvas(Editor *e, Rectangle bounds, bool enabled) {
  Level *l = e->scene->levels + e->level;
  bool cave = l->type == INTERIOR;
  Vector2 mouse = GetMousePosition();
  bool over = enabled && CheckCollisionPointRec(mouse, bounds);
  if (over) {
    if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE))
      e->origin = Vector2Add(e->origin, GetMouseDelta());
    float zoom = Clamp(e->zoom * powf(1.22f, GetMouseWheelMove()), 2, 360);
    e->origin = Vector2Add(
        mouse, Vector2Scale(Vector2Subtract(e->origin, mouse), zoom / e->zoom));
    e->zoom = zoom;
  }
  Vector2 point = Vector2Scale(Vector2Subtract(mouse, e->origin), 1 / e->zoom);
  Vector2 cell = {floorf(point.x), floorf(point.y)};
  Vector3 pos = position(l, point);
  int k = cell_at(l, pos);
  over = over && k >= 0;
  BeginScissorMode(bounds.x, bounds.y, bounds.width, bounds.height);
  int n = l->side;
  bool valid[31 * 31] = {0};
  if (!cave)
    surface(e, l);
  else {
    preview(e, l, l->model[0] || connected(l, valid));
    for (int y = fmaxf(0, (bounds.y - e->origin.y) / e->zoom);
         y < n && e->origin.y + y * e->zoom < bounds.y + bounds.height; y++)
      for (int x = fmaxf(0, (bounds.x - e->origin.x) / e->zoom);
           x < n && e->origin.x + x * e->zoom < bounds.x + bounds.width; x++) {
        int i = y * n + x, id = l->cells[i];
        Color c = l->model[0] ? tiles[2]
                  : id        ? (!valid[i] ? MAROON
                                 : id == 1 ? tiles[3]
                                           : tiles[2])
                              : tiles[id];
        Vector2 v = {x, y};
        Rectangle r = rect(e, v, v, 0);
        DrawRectangleRec(r, c);
        if (!l->model[0] && e->zoom > 7)
          DrawRectangleLinesEx(r, 1, Fade(BLACK, .32f));
      }
    if (e->previous_id && e->footprint.id)
      DrawTextureEx(e->footprint, e->origin, 0, e->zoom / 18, WHITE);
  }
  // Reuse one disk instead of tessellating two circles for every placement.
  if (!e->marker.id) {
    Image disk = GenImageColor(49, 49, BLANK);
    ImageDrawCircle(&disk, 24, 24, 24, WHITE);
    e->marker = LoadTextureFromImage(disk);
    UnloadImage(disk);
  }
  Prop *near = NULL;
  float distance = 12;
  for (int i = 0; i < l->count; i++) {
    Prop *p = l->objects + i;
    Vector2 v = project(e, l, p);
    if (!CheckCollisionPointRec(v, bounds))
      continue;
    float d = Vector2Distance(v, mouse);
    if (d <= distance) {
      near = p;
      distance = d;
    }
    float radius = Clamp(e->zoom * p->size * .38f, 3, 10);
    bool invalid = !valid_placement(l, p) || !linked(e->scene, l, p);
    if (cave && e->previous_id &&
        ((p->kind == SKELETON && !fits(e->preview, p->position)) ||
         (l->model[0] && !floor_at(e->preview, p->position.x, p->position.z))))
      invalid = true;
    draw_marker(e->marker, v, radius + 2,
                invalid                ? RED
                : e->selected == p->id ? WHITE
                                       : BLACK);
    draw_marker(e->marker, v, radius,
                p->kind == SKELETON && p->variant == MAGE
                    ? (Color){98, 240, 213, 255}
                    : markers[p->kind]);
    if (p->kind >= START || p->id == e->selected) {
      float t = p->rotation * DEG2RAD;
      DrawLineV(v,
                Vector2Add(v, (Vector2){-sinf(t) * (radius + 6),
                                        cosf(t) * (radius + 6)}),
                WHITE);
    }
  }
  if (over) {
    bool left = IsMouseButtonPressed(0), right = IsMouseButtonPressed(1);
    if (IsKeyPressed(KEY_E) && !e->painting) {
      e->tool = near ? OBJECT + near->kind : l->model[0] ? SELECT : l->cells[k];
      e->variant = near ? near->variant : 0;
      if (e->tool == OBJECT + EXIT)
        e->tool = SELECT;
      e->selected = 0;
    } else if (left || right) {
      if (e->tool == SELECT && left) {
        e->selected = near ? near->id : 0;
        e->armed = true;
        e->dragging = false;
        e->anchor = mouse;
      } else if (e->tool >= OBJECT || e->tool == SELECT) {
        if (right && near && checkpoint(e)) {
          remove_object(e, l, near);
          e->selected = 0;
        } else if (left && checkpoint(e))
          place(e, pos);
      } else if (checkpoint(e)) {
        e->anchor = e->last = cell;
        e->rectangle = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        e->painting = true;
        e->erase = right;
      }
    }
    if (e->armed && e->tool == SELECT && e->selected && !e->dragging &&
        IsMouseButtonDown(0) && Vector2Distance(e->anchor, mouse) > 2) {
      Prop *p = find_object(l, e->selected);
      e->dragging = p && p->kind != EXIT && checkpoint(e);
    }
    if (e->dragging && IsMouseButtonDown(0)) {
      Prop *p = find_object(l, e->selected);
      if (p)
        p->position = pos;
    }
    if (e->tool >= 0 && e->tool < OBJECT) {
      bool filling = e->painting && e->rectangle;
      DrawRectangleLinesEx(
          rect(e, filling ? e->anchor : cell, cell, filling ? 0 : e->brush - 1),
          2, WHITE);
      if (e->painting) {
        if (!e->rectangle) {
          int steps = 1 + (int)Vector2Distance(e->last, cell);
          for (int i = 0; i <= steps; i++) {
            Vector2 v = Vector2Lerp(e->last, cell, (float)i / steps);
            v = (Vector2){roundf(v.x), roundf(v.y)};
            paint(e, l, v, v);
          }
        } else if (IsMouseButtonReleased(e->erase ? 1 : 0))
          paint(e, l, e->anchor, cell);
        e->last = cell;
      }
    }
  }
  if (!IsMouseButtonDown(0))
    e->armed = e->dragging = false;
  if (!IsMouseButtonDown(e->erase ? 1 : 0))
    e->painting = false;
  EndScissorMode();
}

static bool button(Rectangle r, const char *text, bool selected) {
  bool result = GuiButton(r, text);
  if (selected)
    DrawRectangleLinesEx(r, 2, WHITE);
  return result;
}
static Rectangle box(float x, float y, float w, float h) {
  return (Rectangle){roundf(x) + 2, roundf(y) + 2, roundf(w) - 4,
                     roundf(h) - 4};
}
static const char *variant_name(int kind, int v) {
  static const char *gear[] = {"Unarmed",      "Sword", "Sword + shield",
                               "Random gear",  "Mage",  "Mace",
                               "Mace + shield"};
  static const char *trees[] = {"Fir", "Broadleaf", "Tall broadleaf",
                                "Dead tree"};
  if (kind == SKELETON)
    return gear[v];
  if (kind == TREE)
    return trees[v];
  return TextFormat("%s %d", names[kind], v + 1);
}

static const char *level_name(Scene *s, int i) {
  Level *l = s->levels + i;
  return TextFormat("%s %04u%s", l->type == SURFACE ? "Surface" : "Cave", l->id,
                    l->id == s->start ? " *" : "");
}

static void list_scenes(Dropdown *menu) {
  bool found[10000] = {0};
  FilePathList files = LoadDirectoryFilesEx("assets/scenes", ".scene", false);
  for (unsigned i = 0; i < files.count; i++) {
    const char *name = GetFileName(files.paths[i]);
    if (strspn(name, "0123456789") == 4 && !strcmp(name + 4, ".scene"))
      found[atoi(name)] = true;
  }
  UnloadDirectoryFiles(files);
  for (int i = 1; i <= 9999; i++)
    if (found[i])
      menu->ids[menu->count++] = i;
}

static void open_menu(Editor *e, Rectangle r, Menu type, int current,
                      int kind) {
  Dropdown *m = &e->menu;
  m->type = type;
  m->anchor = r;
  m->current = current;
  m->kind = kind;
  m->count = 0;
  if (type == SCENES)
    list_scenes(m);
  else if (type == LINKS) {
    m->ids[m->count++] = 0;
    for (int i = 0; i < e->scene->count + e->scene->detached_count; i++) {
      Level *l = stored_level(e->scene, i);
      if (available(e->scene, l))
        m->ids[m->count++] = l->id;
    }
  } else {
    m->count = type == LEVELS    ? e->scene->count
               : type == BRUSHES ? 6
                                 : variants[kind];
    for (int i = 0; i < m->count; i++)
      m->ids[i] = i;
  }
  m->scroll = 0;
  for (int i = 0; i < m->count; i++)
    if (m->ids[i] == current)
      m->scroll = i - 3;
  if (!m->count)
    m->type = CLOSED;
}

static void dropdown(Editor *e, Rectangle r, Menu type, const char *label,
                     int current, int kind, bool selected) {
  Dropdown *m = &e->menu;
  bool open = button(r, label, selected || m->type == type);
  float x = r.x + r.width - 11, y = r.y + r.height / 2;
  DrawTriangle((Vector2){x - 4, y - 2}, (Vector2){x, y + 2},
               (Vector2){x + 4, y - 2}, WHITE);
  if (m->type == type)
    m->anchor = r;
  if (open)
    open_menu(e, r, type, current, kind);
}

static const char *option(Editor *e, int id) {
  switch (e->menu.type) {
  case LEVELS:
    return level_name(e->scene, id);
  case SCENES:
    return TextFormat("Scene %04d", id);
  case BRUSHES:
    return TextFormat("Brush %d", 2 * id + 1);
  case VARIANTS:
    return variant_name(e->menu.kind, id);
  case LINKS:
    return id ? TextFormat("Cave %04d", id) : "New cave";
  default:
    return "";
  }
}

static Action choose(Editor *e, int id) {
  Dropdown *m = &e->menu;
  Menu type = m->type;
  m->type = CLOSED;
  switch (type) {
  case SCENES:
    if (id == e->number && e->path[0])
      break;
    e->next = id;
    return OPEN;
  case LEVELS:
    e->next = id;
    return id == e->level ? NONE : SWITCH;
  case LINKS:
    e->link = id;
    break;
  case BRUSHES:
    e->brush = id + 1;
    break;
  case VARIANTS: {
    Prop *p = find_object(e->scene->levels + e->level, e->selected);
    if (!p)
      e->variant = id;
    else if (p->variant != id && checkpoint(e))
      p->variant = id;
    break;
  }
  default:
    break;
  }
  return NONE;
}

// Render last, with the canvas and all underlying controls locked.
static Action popup(Editor *e, float h) {
  Dropdown *m = &e->menu;
  Rectangle r = m->anchor;
  int rows = m->count < 12 ? m->count : 12;
  float y = fminf(r.y + r.height + 2, GetScreenHeight() - (rows + 1) * h);
  Rectangle bounds = {r.x, y, r.width, rows * h};
  if (IsKeyPressed(KEY_ESCAPE) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
      (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) &&
       !CheckCollisionPointRec(GetMousePosition(), bounds))) {
    m->type = CLOSED;
    return NONE;
  }
  int limit = m->count - rows;
  m->scroll = Clamp(m->scroll - GetMouseWheelMove(), 0, limit);
  DrawRectangleRec(bounds, BLACK);
  if (limit) {
    float track = bounds.height;
    float thumb = fmaxf(8, track * rows / m->count);
    r.width -= 12;
    float x = r.x + r.width;
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && GetMouseX() >= x &&
        GetMouseX() < x + 12)
      m->scroll = roundf(
          Clamp((GetMouseY() - y - thumb / 2) / (track - thumb), 0, 1) * limit);
    DrawRectangle(x + 2, y, 8, track, DARKGRAY);
    DrawRectangle(x + 2, y + (track - thumb) * m->scroll / limit, 8, thumb,
                  LIGHTGRAY);
  }
  for (int i = 0; i < rows; i++) {
    int id = m->ids[m->scroll + i];
    r.y = y + i * h + 1;
    if (button(r, option(e, id), id == m->current))
      return choose(e, id);
  }
  return NONE;
}

static Action toolbar(Editor *e, float w, float h, float sidebar) {
  const char *actions[] = {"New",      "Open", "Save", "Save as",
                           "Playtest", "Undo", "Redo"};
  Action codes[] = {NEW, OPEN, SAVE, COPY, PLAY, UNDO, REDO};
  Action result = NONE;
  Rectangle scene = box(0, 0, sidebar + 2, h);
  int current = e->path[0] ? e->number : 0;
  dropdown(e, scene, SCENES,
           e->path[0] ? TextFormat("Scene %04d", e->number) : "New scene",
           current, 0, false);
  float start = sidebar + 2;
  float width = (w - start) / 7;
  for (int i = 0; i < 7; i++) {
    float left = roundf(start + i * width);
    float right = roundf(start + (i + 1) * width);
    if (button(box(left, 0, right - left, h), actions[i], false))
      result = codes[i];
  }
  if (result == OPEN) {
    open_menu(e, scene, SCENES, current, 0);
    return NONE;
  }
  return result;
}
static Action panel(Editor *e, float w, float h) {
  Scene *s = e->scene;
  Level *l = s->levels + e->level;
  float y = h;
  Action action = NONE;
  dropdown(e, box(0, y, w, h), LEVELS, level_name(s, e->level), e->level, 0,
           false);
  y += h;
  if (button(box(0, y, w / 2, h), "+ Surface", false))
    action = ADD_SURFACE;
  if (button(box(w / 2, y, w / 2, h), "+ Cave", false))
    action = ADD_CAVE;
  y += h;
  if (button(box(0, y, w, h), "Select / move", e->tool == SELECT))
    e->tool = SELECT;
  y += h;
  if (l->model[0]) {
    GuiLabel(box(0, y, w, h), "Authored cave");
    y += h;
  } else {
    const char *labels[] = {"Empty", "Grass", "Path", "Stone", "Gray"};
    if (l->type == INTERIOR) {
      labels[1] = "Passage";
      labels[2] = "Room";
    }
    int count = l->type == INTERIOR ? 3 : 5;
    for (int i = 0; i < count; i++) {
      if (button(box(i % 2 * w / 2, y + i / 2 * h, w / 2, h), labels[i],
                 e->tool == i)) {
        e->tool = i;
        e->selected = 0;
      }
    }
    y += ((count + 1) / 2) * h;
    dropdown(e, box(0, y, w, h), BRUSHES,
             TextFormat("Brush %d", 2 * e->brush - 1), e->brush - 1, 0, false);
    y += h;
  }
  for (int i = 0; i < EXIT; i++) {
    if (l->type == INTERIOR && (i == START || i == ENTRANCE))
      continue;
    Rectangle r = box(i % 2 * w / 2, y + i / 2 * h, w / 2, h);
    if (button(r, names[i], e->tool == OBJECT + i)) {
      e->selected = 0;
      e->tool = OBJECT + i;
      e->variant = 0;
    }
    DrawCircle(r.x + h * .25f, r.y + r.height / 2, 3, markers[i]);
  }
  y += 3 * h;
  Prop *p = find_object(l, e->selected);
  int kind = p ? p->kind : e->tool - OBJECT;
  if (kind == ENTRANCE) {
    if (!p)
      dropdown(e, box(0, y, w, h), LINKS,
               e->link ? TextFormat("Cave %04d", e->link) : "New cave", e->link,
               0, false);
    else
      for (int j = 0; j < s->links; j++)
        if (s->link[j].door == p->id && s->link[j].from == l->id) {
          Level *to = find_level(s, s->link[j].to);
          if (to && button(box(0, y, w, h),
                           TextFormat("Edit cave %04u", to->id), false)) {
            e->next = to - s->levels;
            action = SWITCH;
          }
        }
    y += h;
  }
  if (kind >= 0 && variants[kind] > 1) {
    int v = p ? p->variant : e->variant;
    dropdown(e, box(0, y, w, h), VARIANTS, variant_name(kind, v), v, kind,
             false);
    y += h;
  }
  if (p && kind != EXIT) {
    if (button(box(0, y, w, h), TextFormat("Rotate  %.0f deg", p->rotation),
               false) &&
        checkpoint(e))
      p->rotation = fmodf(p->rotation + 15, 360);
    y += h;
    if (kind <= FLOWER) {
      if (button(box(0, y, w / 2, h), "- Scale", false) && checkpoint(e))
        p->size = fmaxf(.1f, p->size - .1f);
      if (button(box(w / 2, y, w / 2, h), "+ Scale", false) && checkpoint(e))
        p->size = fminf(8, p->size + .1f);
      y += h;
      if (button(box(0, y, w, h), "Interactable", p->interactable) &&
          checkpoint(e))
        p->interactable = !p->interactable;
      y += h;
    }
  }
  if (l->type == SURFACE && l->id != s->start &&
      button(box(0, 17 * h, w, h), "Set as starting level", false) &&
      checkpoint(e))
    s->start = l->id;
  return action;
}

static Action interface(Editor *e) {
  int w = GetScreenWidth(), height = GetScreenHeight();
  float h = floorf(height / 20.f), sidebar = roundf(w * .21f);
  int font = Clamp(floorf(fminf(w / 80.f, h * .48f)), 10, 24);
  GuiSetStyle(DEFAULT, TEXT_SIZE, font);
  bool modal = e->confirm != NONE;
  bool listing = e->menu.type != CLOSED;
  if (modal || listing)
    GuiLock();
  Rectangle grid = {sidebar, h, w - sidebar, height - 2 * h};
  canvas(e, grid, !modal && !listing);
  DrawRectangleLinesEx(grid, 1, GRAY);
  Action a = toolbar(e, w, h, sidebar), b = panel(e, sidebar, h);
  if (b)
    a = b;
  const char *status = TextFormat(
      "%s%s    Level %d / %d", e->path[0] ? GetFileName(e->path) : "New scene",
      e->dirty ? " *" : "", e->level + 1, e->scene->count);
  int y = height - (h + font) / 2;
  DrawText(status, 10, y, font, WHITE);
  if (e->message[0])
    DrawText(e->message, 30 + MeasureText(status, font), y, font, GOLD);
  if (listing) {
    GuiUnlock();
    a = popup(e, h);
    if (a == OPEN && e->dirty) {
      e->confirm = OPEN;
      return NONE;
    }
    return a;
  }
  if (e->menu.type)
    return NONE;
  if (modal) {
    GuiUnlock();
    DrawRectangle(0, 0, w, height, Fade(BLACK, .72f));
    Rectangle r = {w * .22f, height * .38f, w * .56f, height * .24f};
    DrawRectangleRec(r, BLACK);
    DrawRectangleLinesEx(r, 1, GRAY);
    DrawText("Discard unsaved changes?", r.x + 15, r.y + 15, font, WHITE);
    a = NONE;
    if (button(box(r.x + 10, r.y + r.height - h - 10, r.width / 2 - 10, h),
               "Discard", false))
      a = e->confirm;
    if (a ||
        button(box(r.x + r.width / 2, r.y + r.height - h - 10, r.width / 2 - 10,
                   h),
               "Cancel", false) ||
        IsKeyPressed(KEY_ESCAPE))
      e->confirm = NONE;
    return a;
  }
  if ((!e->resume && IsKeyPressed(KEY_ESCAPE)) || WindowShouldClose())
    a = QUIT;
  e->resume = false;
  if (IsKeyDown(KEY_LEFT_CONTROL)) {
    if (IsKeyPressed(KEY_S))
      a = SAVE;
    if (IsKeyPressed(KEY_Z))
      a = UNDO;
    if (IsKeyPressed(KEY_Y))
      a = REDO;
  }
  if (IsKeyPressed(KEY_F5))
    a = PLAY;
  if (e->dirty && (a == QUIT || a == NEW)) {
    e->confirm = a;
    return NONE;
  }
  return a;
}

static void execute(Editor *e, Action a, const EngineConfig *engine,
                    const GameConfig *game, Playtest run) {
  Scene *s = e->scene, next = {0};
  char path[512];

  switch (a) {
  case OPEN:
    snprintf(path, sizeof path, "assets/scenes/%04d.scene", e->next);
    if (read_scene(&next, path, true, e->message)) {
      e->number = e->next;
      replace(e, &next, path);
    } else
      free_scene(&next);
    break;
  case NEW:
    memcpy(next.assets, s->assets, sizeof next.assets);
    if (append_level(&next, SURFACE))
      replace(e, &next, "");
    else
      strcpy(e->message, "Cannot allocate surface");
    break;
  case ADD_CAVE:
  case ADD_SURFACE:
    if (checkpoint(e) && append_level(s, a == ADD_CAVE ? INTERIOR : SURFACE)) {
      focus(e, s->count - 1);
      if (a == ADD_CAVE) {
        e->link = s->levels[e->level].id;
        strcpy(e->message,
               "Return to a surface and place the entrance for this cave.");
      }
    } else
      strcpy(e->message, "Cannot add level");
    break;
  case SWITCH:
    focus(e, e->next);
    break;
  case UNDO:
    restore(e, &e->undo, &e->redo);
    break;
  case REDO:
    restore(e, &e->redo, &e->undo);
    break;
  case PLAY:
  case SAVE:
  case COPY: {
    if (!validate_scene(s, e->message))
      break;
    if (a == PLAY) {
      e->resume = true;
      unsigned start = s->start;
      Level *level = s->levels + e->level;
      if (level->type == SURFACE)
        s->start = level->id;
      else
        for (int i = 0; i < s->links; i++)
          if (s->link[i].to == level->id)
            s->start = s->link[i].from;
      int result = run(engine, game, s, false);
      s->start = start;
      if (result)
        strcpy(e->message,
               "Playtest failed. Check models and spawn locations.");
      break;
    }
    int number = e->number;
    if (a == SAVE && e->path[0])
      snprintf(path, sizeof path, "%s", e->path);
    else {
      for (number = 1; number <= 9999; number++) {
        snprintf(path, sizeof path, "assets/scenes/%04d.scene", number);
        if (!FileExists(path))
          break;
      }
      if (number > 9999) {
        strcpy(e->message, "No free scene numbers");
        break;
      }
    }
    if (a == COPY) {
      if (!clone(&next, s) || !renumber(&next)) {
        free_scene(&next);
        strcpy(e->message, "Cannot allocate copy");
        break;
      }
      s = &next;
    }
    // Validate and bake every surface with its own linked interiors.
    unsigned start = s->start;
    bool ok = true;
    for (int i = 0; i < s->count && ok; i++) {
      Level *l = s->levels + i;
      if (l->type == SURFACE) {
        s->start = l->id;
        ok = run(engine, game, s, true) == 0;
      }
    }
    s->start = start;
    if (!ok)
      strcpy(e->message, "Bake failed. Check models and spawn locations.");
    else if (save_scene(s, path, e->message)) {
      e->number = number;
      if (a == COPY)
        replace(e, &next, path);
      else
        snprintf(e->path, sizeof e->path, "%s", path);
      e->dirty = false;
      strcpy(e->message, "Saved");
      break;
    }
    free_scene(&next);
    break;
  }
  default:
    break;
  }
}
int edit_scene(const EngineConfig *engine, const GameConfig *game, Scene *scene,
               Playtest run) {
  Editor e = {.scene = scene, .brush = 1, .number = 1};
  snprintf(e.path, sizeof e.path, "%s", game->scene);
  e.number = Clamp(atoi(GetFileName(e.path)), 1, 9999);
  SetWindowMinSize(880, 560);
  style_ui();
  focus(&e, find_level(scene, scene->start) - scene->levels);
  for (;;) {
    BeginDrawing();
    ClearBackground(BLACK);
    Action action = interface(&e);
    EndDrawing();
    if (action == QUIT)
      break;
    if (action != NONE)
      execute(&e, action, engine, game, run);
  }
  if (e.marker.id)
    UnloadTexture(e.marker);
  if (e.terrain.id)
    UnloadTexture(e.terrain);
  if (e.footprint.id)
    UnloadTexture(e.footprint);
  if (e.preview)
    unload_cavern(e.preview);
  free(e.preview);
  clear_stack(&e.undo);
  clear_stack(&e.redo);
  return 0;
}

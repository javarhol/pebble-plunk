// Plunk: a pebble drops into still water once a minute, and the ripples
// tell the time.
//
// Every pixel follows one rule: rings spread from the pebble, thin lines
// outside the hour numeral and the reverse inside it. The pebble sits where a minute hand
// would point and carries the minute. A white stone floats opposite with the
// date, and its rim fills up with steps.

#include <pebble.h>
#include "glyphs.h"

#define W 144
#define H 168
#define ROW (W / 8)

// ---------- settings --------------------------------------------------------

typedef struct {
  bool minute, date, steps, dark;
  int32_t goal;
} Settings;

#define KEY_SETTINGS 1
static Settings s_set = {.minute = true, .date = true, .steps = true, .dark = false, .goal = 10000};

// ---------- scenes ----------------------------------------------------------

#define MAX_EDGES 40

// Everything needed to draw one moment.
typedef struct {
  uint8_t mask[ROW * H];      // 1 = inside the numeral
  GPoint pebble, stone;
  char minute[3], day[4];     // empty = not shown
  bool has_stone, has_steps;
  int32_t rim;                // how far round the steps go, as an angle
  // Squared distances, in half pixels: the pebble's edge, then where each ring starts.
  int32_t edge[MAX_EDGES];
} Scene;

static Window *s_window;
static Layer *s_canvas;
static Scene s_scene[2];
static int s_cur;             // the scene being shown or arriving
static bool s_ready, s_has_old;
static bool s_peek;           // showing the minute in place of the hour
static AppTimer *s_anim, *s_peek_timer;
static int32_t s_front = -1;  // ripple radius in pixels, -1 when still
static time_t s_t0;
static uint16_t s_t0_ms;

#define FRAME_MS 40
#define FRONT_END 232         // past the far corner
#define PEEK_MS 2600

// Squared distance in half pixels, from tenths of a pixel.
static int32_t sq10(int32_t tenths) { return tenths * tenths / 25; }

// Rings are 8 pixels apart, give or take half a pixel. Evenly spaced, their
// stair-steps line up from ring to ring and look like spokes.
static void build_edges(Scene *s, int32_t r) {
  s->edge[0] = sq10(r * 10);
  for (int32_t n = 0; n < MAX_EDGES - 2; n++) {
    int32_t nudge = n ? (n * 618 % 1000 - 500) / 100 : 0;
    s->edge[n + 1] = sq10((r + 4) * 10 + n * 80 + nudge);
  }
  s->edge[MAX_EDGES - 1] = INT32_MAX;
}

static void build_mask(Scene *s, const char *text) {
  memset(s->mask, 0, sizeof s->mask);
  bool two = text[1] != 0;
  const Glyph *set = GLYPHS[two];
  int32_t width = -7;
  for (const char *c = text; *c; c++) width += set[*c - '0'].w - 2 * GLYPH_PAD + 7;
  int32_t x0 = (W - width) / 2 - GLYPH_PAD;
  for (const char *c = text; *c; c++) {
    const Glyph *g = &set[*c - '0'];
    int32_t y0 = (H - g->h) / 2, stride = (g->w + 7) / 8;
    for (int32_t y = 0; y < g->h; y++) {
      for (int32_t x = 0; x < g->w; x++) {
        int32_t px = x0 + x, py = y0 + y;
        if ((g->bits[y * stride + x / 8] >> (x & 7) & 1) && px >= 0 && px < W) {
          s->mask[py * ROW + px / 8] |= 1 << (px & 7);
        }
      }
    }
    x0 += g->w - 2 * GLYPH_PAD + 7;
  }
}

// Where a minute hand would meet a box ax by ay around the centre.
static GPoint on_edge(int32_t minute, int32_t ax, int32_t ay) {
  int32_t a = minute % 60 * TRIG_MAX_ANGLE / 60;
  int32_t sn = sin_lookup(a), cs = -cos_lookup(a);
  int32_t as = abs(sn), ac = abs(cs), x, y;
  if (ax * ac <= ay * as) {
    x = sn > 0 ? ax : -ax;
    y = ax * cs / as;
  } else {
    y = cs > 0 ? ay : -ay;
    x = ay * sn / ac;
  }
  return GPoint(W / 2 + x, H / 2 + y);
}

static void build_scene(Scene *s) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int hour = t->tm_hour;
  if (!clock_is_24h_style()) hour = (hour + 11) % 12 + 1;

  char text[4], mm[4];
  snprintf(mm, sizeof mm, "%02d", t->tm_min % 60);
  if (s_peek) strncpy(text, mm, sizeof text);
  else snprintf(text, sizeof text, "%d", hour % 24);
  build_mask(s, text);

  s->minute[0] = s->day[0] = 0;
  if (s_set.minute) memcpy(s->minute, mm, 3);
  if (s_set.date) snprintf(s->day, sizeof s->day, "%d", t->tm_mday % 32);
  s->pebble = s_set.minute ? on_edge(t->tm_min, 53, 65) : on_edge(t->tm_min, 60, 72);
  build_edges(s, s_set.minute ? 17 : 8);

  s->has_stone = s_set.date || s_set.steps;
  s->has_steps = s_set.steps;
  s->stone = s_set.date ? on_edge(t->tm_min + 30, 54, 66) : on_edge(t->tm_min + 30, 60, 72);
  s->rim = 0;
#if defined(PBL_HEALTH)
  if (s_set.steps) {
    int32_t steps = health_service_sum_today(HealthMetricStepCount);
    if (steps > s_set.goal) steps = s_set.goal;
    if (steps > 0) s->rim = steps * 100 / s_set.goal * TRIG_MAX_ANGLE / 100;
  }
#endif
}

// ---------- drawing ---------------------------------------------------------

// 3 x 5 digits for the pebble and the stone, one octal digit per row.
static const uint16_t TINY[] = {075557, 026227, 071747, 071717, 055711,
                                074717, 074757, 071111, 075757, 075717};

// Which part of the screen a scene may draw on while a ripple passes.
typedef enum { ALL, INSIDE, OUTSIDE } Region;

static void set_pixel(GBitmap *fb, int32_t x, int32_t y, bool ink) {
  if (x < 0 || x >= W || y < 0 || y >= H) return;
  uint8_t *row = gbitmap_get_data_row_info(fb, y).data;
  if (ink != s_set.dark) row[x / 8] &= ~(1 << (x & 7));
  else row[x / 8] |= 1 << (x & 7);
}

static bool in_region(Region r, int32_t x, int32_t y) {
  if (r == ALL) return true;
  GPoint c = s_scene[s_cur].pebble;
  int32_t dx = 2 * (x - c.x) + 1, dy = 2 * (y - c.y) + 1, d = dx * dx + dy * dy;
  if (r == INSIDE) return s_front > 5 && d < 4 * (s_front - 5) * (s_front - 5);
  return d >= 4 * (s_front + 4) * (s_front + 4);
}

// Digits 15 pixels tall, centred on c; each font dot is dot pixels wide.
static void draw_tiny(GBitmap *fb, const char *text, GPoint c, int32_t dot, bool ink, Region r) {
  int32_t n = strlen(text), x0 = c.x - (n * (3 * dot + 2) - 2) / 2;
  for (int32_t i = 0; i < n; i++, x0 += 3 * dot + 2) {
    for (int32_t y = 0; y < 15; y++) {
      int32_t bits = TINY[text[i] - '0'] >> (12 - y / 3 * 3) & 7;
      for (int32_t x = 0; x < 3 * dot; x++) {
        if ((bits >> (2 - x / dot) & 1) && in_region(r, x0 + x, c.y - 7 + y)) {
          set_pixel(fb, x0 + x, c.y - 7 + y, ink);
        }
      }
    }
  }
}

static void draw_stone(GBitmap *fb, const Scene *s, Region r) {
  int32_t q = s->day[0] ? 15 : 9;
  int32_t halo = sq10(q * 10 + 20), outer = sq10(q * 10), line = sq10(q * 10 - 12), rim = sq10(q * 10 - 36);
  for (int32_t y = -q - 2; y < q + 2; y++) {
    for (int32_t x = -q - 2; x < q + 2; x++) {
      int32_t dx = 2 * x + 1, dy = 2 * y + 1, d = dx * dx + dy * dy;
      if (d > halo || !in_region(r, s->stone.x + x, s->stone.y + y)) continue;
      bool ink = d <= outer && d > line;
      if (!ink && d <= line && d > rim && s->has_steps) {
        ink = ((atan2_lookup(dx, -dy) + TRIG_MAX_ANGLE) % TRIG_MAX_ANGLE) < s->rim;
      }
      set_pixel(fb, s->stone.x + x, s->stone.y + y, ink);
    }
  }
  if (s->day[0]) draw_tiny(fb, s->day, s->stone, 2, true, r);
}

static void draw_extras(GBitmap *fb, const Scene *s, Region r) {
  if (s->minute[0]) draw_tiny(fb, s->minute, s->pebble, 3, false, r);
  if (s->has_stone) draw_stone(fb, s, r);
}

// Follows one scene's rings along a row. Neighbouring pixels are nearly the
// same distance away, so stepping between edges avoids any square roots.
typedef struct { const Scene *s; int32_t k; } Walker;

// A line is exactly 2 pixels thick, counted along whichever axis is longer:
// the pixel is past the ring's start, but 2 pixels closer in is not.
static inline bool ring_ink(Walker *w, int32_t dx, int32_t dy, int32_t d, bool inside) {
  const int32_t *edge = w->s->edge;
  while (d >= edge[w->k]) w->k++;
  while (w->k > 0 && d < edge[w->k - 1]) w->k--;
  if (w->k < 2) return w->k == 0;
  int32_t ax = abs(dx), ay = abs(dy), longer = ax > ay ? ax : ay;
  bool line = d - (8 * longer - 16) < edge[w->k - 1];
  return line != inside;
}

static void canvas_update(Layer *layer, GContext *ctx) {
  if (!s_ready) return;
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  if (!fb) return;
  const Scene *b = &s_scene[s_cur], *a = &s_scene[!s_cur];
  bool moving = s_front >= 0;
  int32_t f_in = s_front > 5 ? 4 * (s_front - 5) * (s_front - 5) : 0;
  int32_t f_crest = 4 * s_front * s_front, f_out = 4 * (s_front + 4) * (s_front + 4);
  Walker wb = {b, 0}, wa = {a, 0};

  for (int32_t y = 0; y < H; y++) {
    uint8_t *row = gbitmap_get_data_row_info(fb, y).data;
    int32_t by = 2 * (y - b->pebble.y) + 1, ay = 2 * (y - a->pebble.y) + 1;
    for (int32_t i = 0; i < ROW; i++) {
      uint8_t mb = b->mask[y * ROW + i], ma = a->mask[y * ROW + i], out = 0;
      for (int32_t k = 0; k < 8; k++) {
        int32_t x = i * 8 + k, bx = 2 * (x - b->pebble.x) + 1;
        int32_t d = bx * bx + by * by;
        bool ink;
        if (!moving || d < f_in) {
          ink = ring_ink(&wb, bx, by, d, mb >> k & 1);
        } else if (d < f_crest) {
          ink = true;
        } else if (d < f_out || !s_has_old) {
          ink = false;
        } else {
          int32_t ax = 2 * (x - a->pebble.x) + 1;
          ink = ring_ink(&wa, ax, ay, ax * ax + ay * ay, ma >> k & 1);
        }
        if (ink) out |= 1 << k;
      }
      row[i] = s_set.dark ? out : (uint8_t)~out;
    }
  }
  if (moving && s_has_old) draw_extras(fb, a, OUTSIDE);
  draw_extras(fb, b, moving ? INSIDE : ALL);
  graphics_release_frame_buffer(ctx, fb);
}

// ---------- motion ----------------------------------------------------------

static void step(void *data) {
  time_t t;
  uint16_t ms;
  time_ms(&t, &ms);
  int32_t gone = (int32_t)(t - s_t0) * 1000 + ms - s_t0_ms;
  s_front = gone * 24 / 100;
  if (gone < 0 || s_front >= FRONT_END) {
    s_front = -1;
    s_anim = NULL;
  } else {
    s_anim = app_timer_register(FRAME_MS, step, NULL);
  }
  layer_mark_dirty(s_canvas);
}

// Drops a pebble: the new scene washes over the old one.
static void plunk(void) {
  if (s_anim) app_timer_cancel(s_anim);
  s_has_old = s_ready;
  s_cur = !s_cur;
  build_scene(&s_scene[s_cur]);
  s_ready = true;
  time_ms(&s_t0, &s_t0_ms);
  s_front = 0;
  s_anim = app_timer_register(FRAME_MS, step, NULL);
  layer_mark_dirty(s_canvas);
}

static void peek_end(void *data) {
  s_peek_timer = NULL;
  s_peek = false;
  plunk();
}

static void stop_peek(void) {
  if (s_peek_timer) app_timer_cancel(s_peek_timer);
  s_peek_timer = NULL;
  s_peek = false;
}

// ---------- events ----------------------------------------------------------

static void tick(struct tm *t, TimeUnits changed) {
  stop_peek();
  plunk();
}

static void tap(AccelAxisType axis, int32_t dir) {
  if (s_peek) return;
  s_peek = true;
  s_peek_timer = app_timer_register(PEEK_MS, peek_end, NULL);
  plunk();
}

// The wrist flick is only needed, and only listened for, when the pebble is blank.
static void listen_for_taps(void) {
  accel_tap_service_unsubscribe();
  if (!s_set.minute) accel_tap_service_subscribe(tap);
}

static void inbox(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_Minute))) s_set.minute = t->value->uint8 != 0;
  if ((t = dict_find(it, MESSAGE_KEY_Date))) s_set.date = t->value->uint8 != 0;
  if ((t = dict_find(it, MESSAGE_KEY_Steps))) s_set.steps = t->value->uint8 != 0;
  if ((t = dict_find(it, MESSAGE_KEY_Dark))) s_set.dark = t->value->uint8 != 0;
  if ((t = dict_find(it, MESSAGE_KEY_Goal)) && t->type != TUPLE_CSTRING && t->length == 4 && t->value->int32 > 0) {
    s_set.goal = t->value->int32;
  }
  persist_write_data(KEY_SETTINGS, &s_set, sizeof s_set);
  listen_for_taps();
  stop_peek();
  plunk();
}

static void window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
  plunk();
}

static void window_unload(Window *w) {
  if (s_anim) app_timer_cancel(s_anim);
  s_anim = NULL;
  stop_peek();
  layer_destroy(s_canvas);
}

static void init(void) {
  if (persist_get_size(KEY_SETTINGS) == sizeof s_set) persist_read_data(KEY_SETTINGS, &s_set, sizeof s_set);
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
  tick_timer_service_subscribe(MINUTE_UNIT, tick);
  listen_for_taps();
  app_message_register_inbox_received(inbox);
  app_message_open(128, 64);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  accel_tap_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}

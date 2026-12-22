/*
 * test_ui.c — headless interaction and zero-drift tests for the graft UI layer.
 *
 * Usage:
 *   Run via ctest or ./build/graft_tests. Simulates touch input outside/inside the
 *   panel, header dragging with safe-area clamping, button taps, theme switching,
 *   floating logo bubble tap & push-to-edge tuck, rotation/DPI changes via
 *   gf_set_display(), and 1,000 consecutive frames with flat arena.used.
 */

#include "graft/graft.h"
#include "test_main.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* load_font_for_ui(size_t* out_sz)
{
  const char* paths[] = {
    "/usr/share/fonts/noto/NotoSans-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", NULL
  };
  for (int i = 0; paths[i]; ++i) {
    FILE* f = fopen(paths[i], "rb");
    if (!f) {
      continue;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
      fclose(f);
      continue;
    }
    uint8_t* buf = (uint8_t*) malloc((size_t) sz);
    if (!buf) {
      fclose(f);
      return NULL;
    }
    size_t got = fread(buf, 1, (size_t) sz, f);
    fclose(f);
    if (got == (size_t) sz) {
      *out_sz = (size_t) sz;
      return buf;
    }
    free(buf);
  }
  return NULL;
}

typedef struct demo_state
{
  float    px, py;
  bool     toggle_a;
  bool     check_b;
  int      radio_c;
  int      step_d;
  float    slider_f;
  int      slider_i;
  int      tab;
  int      combo_idx;
  gf_color tint;
  char     name[32];
  int      btn_clicks;
} demo_state;

static void run_demo_frame(gf_context* ctx, demo_state* st, float dt)
{
  gf_begin_frame(ctx, dt);
  if (gf_begin_panel(ctx, "graft menu", &st->px, &st->py, 300.0f, 520.0f)) {
    const char* tabs[] = {"Main", "Style"};
    gf_tabs(ctx, tabs, 2, &st->tab);
    if (gf_button(ctx, "Action")) {
      st->btn_clicks++;
      gf_toast_push(ctx, "Clicked!", 1.0f);
    }
    gf_toggle(ctx, "Toggle", &st->toggle_a);
    gf_checkbox(ctx, "Check", &st->check_b);
    gf_radio(ctx, "Mode 0", &st->radio_c, 0);
    gf_radio(ctx, "Mode 1", &st->radio_c, 1);
    gf_stepper_int(ctx, "Step", &st->step_d, 2, 0, 10);
    gf_slider_float(ctx, "Speed", &st->slider_f, 0.0f, 10.0f);
    gf_slider_int(ctx, "FOV", &st->slider_i, 60, 120);
    const char* items[] = {"Low", "Medium", "High"};
    gf_combo(ctx, "Quality", items, 3, &st->combo_idx);
    gf_color_edit(ctx, "Tint", &st->tint);
    gf_input_text(ctx, "Tag", st->name, sizeof(st->name));
    gf_end_panel(ctx);
  }
  gf_end_frame(ctx);
}

static int test_ui_interactions_and_zero_drift(void)
{
  static uint8_t mem[2 * 1024 * 1024];
  size_t         font_sz   = 0;
  uint8_t*       font_data = load_font_for_ui(&font_sz);
  GF_CHECK(font_data != NULL);

  gf_config cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.mem                = mem;
  cfg.mem_size           = sizeof(mem);
  cfg.display_width      = 400.0f;
  cfg.display_height     = 800.0f;
  cfg.dpi_scale          = 1.0f;
  cfg.safe_insets.top    = 24.0f;
  cfg.safe_insets.bottom = 16.0f;
  cfg.ttf_data           = font_data;
  cfg.ttf_size           = font_sz;

  gf_context* ctx        = NULL;
  GF_CHECK(gf_init(&ctx, &cfg) == GF_OK);
  GF_CHECK(ctx != NULL);

  demo_state st;
  memset(&st, 0, sizeof(st));
  st.px       = 20.0f;
  st.py       = 40.0f;
  st.slider_f = 5.0f;
  st.slider_i = 90;
  st.tint     = gf_rgb_hex(0xF5B53Fu, 255);
  strcpy(st.name, "hi");

  /* Warmup frame & record steady arena usage. */
  run_demo_frame(ctx, &st, 0.016f);
  size_t base_used = gf_get_arena(ctx)->used;

  /* 1. Tap outside panel -> wants_capture == false, no click. */
  gf_input_pointer(ctx, 0, 380.0f, 750.0f, true);
  run_demo_frame(ctx, &st, 0.016f);
  GF_CHECK(!gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, 380.0f, 750.0f, false);
  run_demo_frame(ctx, &st, 0.016f);
  GF_CHECK(st.btn_clicks == 0);

  /* 2. Drag panel header -> moves and clamps inside safe_insets. */
  gf_input_pointer(ctx, 0, 100.0f, 60.0f, true);
  run_demo_frame(ctx, &st, 0.016f);
  GF_CHECK(gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, 150.0f, -50.0f, true);
  run_demo_frame(ctx, &st, 0.016f);
  GF_CHECK(st.px > 60.0f);
  GF_CHECK(st.py == 24.0f); /* clamped to safe_insets.top! */
  gf_input_pointer(ctx, 0, 150.0f, -50.0f, false);
  run_demo_frame(ctx, &st, 0.016f);

  /* 3. Tap "Action" button (below header + tabs). */
  float btn_x = st.px + 150.0f;
  float btn_y = st.py + 42.0f + 12.0f + 32.0f + 8.0f + 18.0f;
  gf_input_pointer(ctx, 0, btn_x, btn_y, true);
  run_demo_frame(ctx, &st, 0.016f);
  gf_input_pointer(ctx, 0, btn_x, btn_y, false);
  run_demo_frame(ctx, &st, 0.016f);
  GF_CHECK(st.btn_clicks == 1);

  /* 6. Theme switching works. */
  gf_theme lt = gf_theme_light();
  gf_set_theme(ctx, &lt);
  GF_CHECK(gf_get_theme(ctx)->panel_bg == lt.panel_bg);
  gf_theme dk = gf_theme_dark();
  gf_set_theme(ctx, &dk);

  /* 7. 1,000 consecutive frames -> zero arena memory drift! */
  for (int i = 0; i < 1000; ++i) {
    run_demo_frame(ctx, &st, 0.016f);
  }
  GF_CHECK(gf_get_arena(ctx)->used == base_used);

  /* 8. Floating bubble tap, push-to-edge tuck, and peeking wake tap. */
  gf_set_visible(ctx, false);
  GF_CHECK(!gf_is_visible(ctx));
  float bx = 10.0f, by = 100.0f;
  gf_begin_frame(ctx, 0.016f);
  bool bubble_hit = gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  GF_CHECK(!bubble_hit);
  gf_input_pointer(ctx, 0, 26.0f, by + 24.0f, true);
  gf_begin_frame(ctx, 0.016f);
  gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  gf_input_pointer(ctx, 0, 26.0f, by + 24.0f, false);
  gf_begin_frame(ctx, 0.016f);
  bubble_hit = gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  GF_CHECK(bubble_hit);

  /* Push bubble past left edge -> tucks partially off-screen. */
  gf_input_pointer(ctx, 0, 26.0f, by + 24.0f, true);
  gf_begin_frame(ctx, 0.016f);
  gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  gf_input_pointer(ctx, 0, -20.0f, by + 24.0f, true);
  gf_begin_frame(ctx, 0.016f);
  gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  gf_input_pointer(ctx, 0, -20.0f, by + 24.0f, false);
  gf_begin_frame(ctx, 0.016f);
  gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  GF_CHECK(bx < 0.0f);

  /* Tap wake at left bezel, leave lifted pointer inside rect -> must auto-tuck again after 1.8s idle. */
  gf_input_pointer(ctx, 0, bx + 32.0f, by + 24.0f, true);
  gf_begin_frame(ctx, 0.016f);
  gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  gf_input_pointer(ctx, 0, bx + 32.0f, by + 24.0f, false);
  gf_begin_frame(ctx, 0.016f);
  bubble_hit = gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
  gf_end_frame(ctx);
  GF_CHECK(bubble_hit);
  for (int i = 0; i < 45; ++i) {
    gf_begin_frame(ctx, 0.05f);
    gf_floating_bubble(ctx, "g", &bx, &by, 48.0f, NULL);
    gf_end_frame(ctx);
  }
  GF_CHECK(bx < 0.0f);

  /* With horizontal safe inset (cutout), tuck must still hide half off the physical screen edge. */
  gf_insets cutout_insets = {24.0f, 0.0f, 0.0f, 93.0f};
  gf_set_display(ctx, 400.0f, 800.0f, 1.0f, cutout_insets);
  float cbx = 100.0f, cby = 120.0f;
  for (int i = 0; i < 45; ++i) {
    gf_begin_frame(ctx, 0.05f);
    gf_floating_bubble(ctx, "g_cutout", &cbx, &cby, 48.0f, NULL);
    gf_end_frame(ctx);
  }
  GF_CHECK(cbx == -24.0f);
  gf_set_display(ctx, 400.0f, 800.0f, 1.0f, cfg.safe_insets);

  /* 9. Oversized panel is clamped to safe area height/width. */
  gf_set_visible(ctx, true);
  float tall_x = 10.0f, tall_y = 200.0f;
  gf_begin_frame(ctx, 0.016f);
  bool tall_open = gf_begin_panel(ctx, "tall panel", &tall_x, &tall_y, 900.0f, 1200.0f);
  GF_CHECK(tall_open);
  gf_end_panel(ctx);
  gf_end_frame(ctx);
  GF_CHECK(tall_x == 0.0f);
  GF_CHECK(tall_y == 24.0f);

  /* 10. Immediate touch-down capture (no prior hover frame needed, Android style). */
  run_demo_frame(ctx, &st, 0.016f);
  gf_input_pointer(ctx, 0, st.px + 10.0f, st.py + 10.0f, true);
  GF_CHECK(gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, st.px + 10.0f, st.py + 10.0f, false);
  run_demo_frame(ctx, &st, 0.016f);

  /* Game->GUI switch: uncaptured press+release followed immediately by GUI press must capture & register. */
  gf_input_pointer(ctx, 0, 5.0f, 5.0f, true);
  GF_CHECK(!gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, 5.0f, 5.0f, false);
  gf_input_pointer(ctx, 0, st.px + 10.0f, st.py + 10.0f, true);
  GF_CHECK(gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, st.px + 10.0f, st.py + 10.0f, false);
  run_demo_frame(ctx, &st, 0.016f);
  gf_input_pointer(ctx, 0, 390.0f, 770.0f, true);
  GF_CHECK(!gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, 390.0f, 770.0f, false);
  run_demo_frame(ctx, &st, 0.016f);

  /* 11. Scroll region clamps to remaining panel height and stays armed when drag leaves rect. */
  float sc_x = 20.0f, sc_y = 40.0f;
  for (int i = 0; i < 2; ++i) {
    gf_begin_frame(ctx, 0.016f);
    if (gf_begin_panel(ctx, "scroll panel", &sc_x, &sc_y, 260.0f, 160.0f)) {
      if (gf_begin_scroll(ctx, "list", 400.0f)) {
        for (int j = 0; j < 12; ++j) {
          gf_label(ctx, "Row");
        }
        gf_end_scroll(ctx);
      }
      gf_end_panel(ctx);
    }
    gf_end_frame(ctx);
  }
  /* Press inside scroll area, then drag past the right/top edge — should still scroll cleanly. */
  gf_input_pointer(ctx, 0, sc_x + 40.0f, sc_y + 100.0f, true);
  gf_begin_frame(ctx, 0.016f);
  if (gf_begin_panel(ctx, "scroll panel", &sc_x, &sc_y, 260.0f, 160.0f)) {
    if (gf_begin_scroll(ctx, "list", 0.0f)) {
      for (int j = 0; j < 12; ++j) {
        gf_label(ctx, "Row");
      }
      gf_end_scroll(ctx);
    }
    gf_end_panel(ctx);
  }
  gf_end_frame(ctx);
  gf_input_pointer(ctx, 0, sc_x + 50.0f, sc_y - 30.0f, true);
  gf_begin_frame(ctx, 0.016f);
  if (gf_begin_panel(ctx, "scroll panel", &sc_x, &sc_y, 260.0f, 160.0f)) {
    if (gf_begin_scroll(ctx, "list", 0.0f)) {
      for (int j = 0; j < 12; ++j) {
        gf_label(ctx, "Row");
      }
      gf_end_scroll(ctx);
    }
    gf_end_panel(ctx);
  }
  gf_end_frame(ctx);
  GF_CHECK(gf_ui_wants_capture(ctx));
  gf_input_pointer(ctx, 0, sc_x + 50.0f, sc_y - 30.0f, false);
  gf_begin_frame(ctx, 0.016f);
  if (gf_begin_panel(ctx, "scroll panel", &sc_x, &sc_y, 260.0f, 160.0f)) {
    if (gf_begin_scroll(ctx, "list", 0.0f)) {
      for (int j = 0; j < 12; ++j) {
        gf_label(ctx, "Row");
      }
      gf_end_scroll(ctx);
    }
    gf_end_panel(ctx);
  }
  gf_end_frame(ctx);

  /* 12. Dynamic rotation + DPI change keeps arena flat (zero drift). */
  gf_insets rot_insets = {0.0f, 24.0f, 16.0f, 24.0f};
  gf_set_display(ctx, 800.0f, 400.0f, 1.25f, rot_insets);
  GF_CHECK(gf_get_arena(ctx)->used == base_used);

  free(font_data);
  return 0;
}

int test_ui_all(void)
{
  GF_RUN(test_ui_interactions_and_zero_drift);
  return g_tests_failed ? 1 : 0;
}

/*
 * gf_ui.h — immediate-mode floating overlay GUI API (themes, input, layout, widgets).
 *
 * Usage:
 *   1. Fill gf_config with a caller-owned memory buffer (e.g. 2 MB), display size,
 *      dpi_scale, safe_insets, and optional TTF bytes, then call gf_init().
 *   2. Forward touch/pointer events via gf_input_pointer() and optional soft-keyboard
 *      input via gf_input_char() / gf_input_key(). Check gf_ui_wants_capture() and
 *      gf_ui_wants_keyboard() to decide whether to pass events to the host app.
 *   3. Call gf_begin_frame(ctx, dt_sec), emit gf_floating_bubble() (NULL label draws
 *      the graft logo; snaps to edges, tucks on push or after 1.8s idle) and
 *      gf_begin_panel()..gf_end_panel(), then call gf_end_frame().
 *   4. Call gf_set_display() on resize/rotation/DPI changes; switch themes anytime
 *      with gf_theme_dark() / gf_theme_light() + gf_set_theme().
 *
 * Note: gf_begin_panel() intentionally has no collapse arrow; show/hide is toggled
 * via gf_floating_bubble() or gf_set_visible().
 */

#ifndef GRAFT_UI_H
#define GRAFT_UI_H

#include "graft/gf_atlas.h"
#include "graft/gf_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gf_context gf_context;

typedef enum gf_key
{
  GF_KEY_NONE      = 0,
  GF_KEY_BACKSPACE = 1,
  GF_KEY_ENTER     = 2,
  GF_KEY_ESCAPE    = 3,
  GF_KEY_TAB       = 4
} gf_key;

typedef struct gf_theme
{
  /* Surface & chrome colors */
  gf_color panel_bg;
  gf_color panel_header_bg;
  gf_color panel_border;
  gf_color group_bg;
  gf_color popup_bg;
  gf_color shadow;

  /* Control colors */
  gf_color control_bg;
  gf_color control_hover;
  gf_color control_active;
  gf_color accent;
  gf_color accent_hover;
  gf_color accent_text; /* text drawn over accent fills */

  /* Text & separators */
  gf_color text;
  gf_color text_muted;
  gf_color separator;
  gf_color scrollbar;
  gf_color toast_bg;
  gf_color bubble_bg;

  /* Metrics in logical dp/sp */
  float font_size_sp;
  float header_height_dp;
  float control_height_dp;
  float small_height_dp;
  float pad_dp;
  float item_spacing_dp;
  float rounding_dp;
  float border_width_dp;
} gf_theme;

typedef struct gf_config
{
  void*     mem;
  size_t    mem_size;
  float     display_width;
  float     display_height;
  float     dpi_scale; /* 1.0 = mdpi baseline, 2.0-3.5 typical Android */
  gf_insets safe_insets;

  /* Font atlas buffer (single-channel 8-bit alpha).
     If atlas_pixels == NULL, allocated from mem using atlas_width * atlas_height. */
  uint8_t* atlas_pixels;
  int      atlas_width;      /* default 512 if 0 */
  int      atlas_height;     /* default 512 if 0 */
  uint32_t atlas_max_glyphs; /* default 256 if 0 */

  /* Optional zero-copy TTF bytes (caller keeps alive). */
  const uint8_t* ttf_data;
  size_t         ttf_size;

  /* Optional draw buffer capacities (0 = sensible defaults). */
  uint32_t max_vertices;
  uint32_t max_indices;
  uint32_t max_cmds;

  /* Optional logger (defaults to NULL = silent, no disk writes). */
  gf_log_fn log_fn;
  void*     log_user;
} gf_config;

/* Built-in themes (both accented with the graft logo palette). */
GF_API gf_theme        gf_theme_dark(void);
GF_API gf_theme        gf_theme_light(void);
GF_API void            gf_set_theme(gf_context* ctx, const gf_theme* theme);
GF_API const gf_theme* gf_get_theme(const gf_context* ctx);

/* Lifecycle & frame management. Zero malloc; context lives inside cfg->mem. */
GF_API gf_result gf_init(gf_context** out_ctx, const gf_config* cfg);
GF_API gf_result gf_set_font(gf_context* ctx, const uint8_t* ttf_data, size_t ttf_size);
GF_API void      gf_set_display(gf_context* ctx, float width, float height, float dpi_scale, gf_insets safe_insets);
GF_API const gf_arena*     gf_get_arena(const gf_context* ctx);
GF_API gf_atlas*           gf_get_atlas(gf_context* ctx);
GF_API const gf_draw_list* gf_begin_frame(gf_context* ctx, float dt_sec);
GF_API const gf_draw_list* gf_end_frame(gf_context* ctx);

/* Visibility (floating / hidden state helper). */
GF_API void gf_set_visible(gf_context* ctx, bool visible);
GF_API bool gf_is_visible(const gf_context* ctx);

/* Input handling (touch / pointer + soft-keyboard hook). */
GF_API void gf_input_pointer(gf_context* ctx, int32_t pointer_id, float x, float y, bool pressed);
GF_API void gf_input_scroll(gf_context* ctx, float dx, float dy);
GF_API void gf_input_char(gf_context* ctx, uint32_t codepoint);
GF_API void gf_input_key(gf_context* ctx, gf_key key);
GF_API bool gf_ui_wants_capture(const gf_context* ctx);
GF_API bool gf_ui_wants_keyboard(const gf_context* ctx);

/* ID stack. */
GF_API void gf_push_id(gf_context* ctx, uint32_t id);
GF_API void gf_push_id_str(gf_context* ctx, const char* str);
GF_API void gf_pop_id(gf_context* ctx);

/* Containers & chrome. */
GF_API bool gf_floating_bubble(gf_context* ctx, const char* id, float* x, float* y, float size_dp, const char* label);
GF_API bool gf_begin_panel(gf_context* ctx, const char* title, float* x, float* y, float width_dp, float height_dp);
GF_API void gf_end_panel(gf_context* ctx);
GF_API void gf_group_begin(gf_context* ctx, const char* title);
GF_API void gf_group_end(gf_context* ctx);
GF_API void gf_row_begin(gf_context* ctx, int cols);
GF_API void gf_row_end(gf_context* ctx);
GF_API bool gf_begin_scroll(gf_context* ctx, const char* id, float height_dp);
GF_API void gf_end_scroll(gf_context* ctx);
GF_API bool gf_tabs(gf_context* ctx, const char* const* names, int count, int* active_index);

/* Display & layout helpers (stdio-free). */
GF_API void gf_label(gf_context* ctx, const char* text);
GF_API void gf_label_len(gf_context* ctx, const char* text, size_t len);
GF_API void gf_label_i32(gf_context* ctx, const char* prefix, int32_t value);
GF_API void gf_label_f32(gf_context* ctx, const char* prefix, float value, int decimals);
GF_API void gf_text_wrapped(gf_context* ctx, const char* text);
GF_API void gf_section(gf_context* ctx, const char* title);
GF_API void gf_separator(gf_context* ctx);
GF_API void gf_spacing(gf_context* ctx, float dp);
GF_API void gf_badge(gf_context* ctx, const char* text, gf_color bg, gf_color fg);
GF_API void gf_progress_bar(gf_context* ctx, float fraction, const char* label);

/* Interactive widgets. */
GF_API bool gf_button(gf_context* ctx, const char* label);
GF_API bool gf_button_small(gf_context* ctx, const char* label);
GF_API bool gf_selectable(gf_context* ctx, const char* label, bool selected);
GF_API bool gf_toggle(gf_context* ctx, const char* label, bool* value);
GF_API bool gf_checkbox(gf_context* ctx, const char* label, bool* value);
GF_API bool gf_radio(gf_context* ctx, const char* label, int* current, int value);
GF_API bool gf_slider_float(gf_context* ctx, const char* label, float* value, float min_v, float max_v);
GF_API bool gf_slider_int(gf_context* ctx, const char* label, int* value, int min_v, int max_v);
GF_API bool gf_stepper_int(gf_context* ctx, const char* label, int* value, int step, int min_v, int max_v);
GF_API bool gf_combo(gf_context* ctx, const char* label, const char* const* items, int count, int* selected_index);
GF_API bool gf_color_edit(gf_context* ctx, const char* label, gf_color* color);
GF_API bool gf_input_text(gf_context* ctx, const char* label, char* buf, size_t buf_cap);

/* Non-blocking overlay notification banner. */
GF_API void gf_toast_push(gf_context* ctx, const char* text, float duration_sec);

#ifdef __cplusplus
}
#endif

#endif /* GRAFT_UI_H */

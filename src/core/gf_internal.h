/*
 * gf_internal.h — private shared declarations for graft core and UI sources.
 *
 * Usage:
 *   Internal to graft only (do not install or include from host applications).
 *   Declares gf_context, gf_draw_buf, stdio-free UTF-8/format helpers, and layout
 *   helpers without GF_API exports so libgraft.so exposes only public symbols.
 */

#ifndef GRAFT_INTERNAL_H
#define GRAFT_INTERNAL_H

#include "graft/gf_ui.h"

#define GF_PI                3.14159265358979323846f
#define GF_CLIP_STACK_MAX    32
#define GF_ID_STACK_MAX      32
#define GF_MAX_PANELS        16
#define GF_MAX_SCROLLS       32
#define GF_MAX_GROUPS        16
#define GF_MAX_ROWS          8
#define GF_MAX_TOASTS        4
#define GF_MAX_ANIMS         64
#define GF_MAX_CAPTURE_RECTS 16
#define GF_MAX_POINTERS      8
#define GF_MAX_CHAR_QUEUE    32
#define GF_MAX_KEY_QUEUE     16
#define GF_MAX_LABEL_BUF     128

static inline float gf_clampf(float v, float lo, float hi)
{
  if (v < lo) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

static inline int gf_clampi(int v, int lo, int hi)
{
  if (v < lo) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

static inline float gf_minf(float a, float b) { return a < b ? a : b; }
static inline float gf_maxf(float a, float b) { return a > b ? a : b; }
static inline int   gf_mini(int a, int b) { return a < b ? a : b; }
static inline int   gf_maxi(int a, int b) { return a > b ? a : b; }

/* Minimal stdio-free UTF-8 decoder (returns codepoint, advances *p up to end). */
uint32_t gf_utf8_next(const char** p, const char* end);
/* Returns index to safely erase the last UTF-8 codepoint in buf[0..len]. */
size_t gf_utf8_prev(const char* buf, size_t len);
/* Encodes codepoint into out[0..4]; returns bytes written (0 if out_cap too small). */
size_t gf_utf8_encode(uint32_t cp, char* out, size_t out_cap);

/* Stdio-free integer & float formatters. */
size_t gf_fmt_i32(int32_t value, char* buf, size_t cap);
size_t gf_fmt_f32(float value, int decimals, char* buf, size_t cap);
size_t gf_cstr_len(const char* s);
void   gf_cstr_copy(char* dst, size_t dst_cap, const char* src);

/* Draw buffer (base layer or foreground popup layer). */
typedef struct gf_draw_buf
{
  gf_vertex* verts;
  uint32_t   vert_cap;
  uint32_t   vert_count;

  uint32_t* indices;
  uint32_t  idx_cap;
  uint32_t  idx_count;

  gf_draw_cmd* cmds;
  uint32_t     cmd_cap;
  uint32_t     cmd_count;

  gf_rect   clip_stack[GF_CLIP_STACK_MAX];
  int       clip_top;
  uintptr_t texture;
  gf_vec2   white_uv;
  bool      overflowed;
} gf_draw_buf;

gf_result gf_draw_init(gf_draw_buf* buf, gf_arena* arena, uint32_t vert_cap, uint32_t idx_cap, uint32_t cmd_cap);
void      gf_draw_reset(gf_draw_buf* buf, gf_rect root_clip, gf_vec2 white_uv);
void      gf_draw_push_clip(gf_draw_buf* buf, gf_rect clip);
void      gf_draw_pop_clip(gf_draw_buf* buf);
gf_rect   gf_draw_current_clip(const gf_draw_buf* buf);
void      gf_draw_set_texture(gf_draw_buf* buf, uintptr_t tex);
void      gf_draw_merge(gf_draw_buf* dst, const gf_draw_buf* src);

void gf_draw_triangle(gf_draw_buf* buf, gf_vec2 a, gf_vec2 b, gf_vec2 c, gf_color col);
void gf_draw_rect(gf_draw_buf* buf, gf_rect r, gf_color col);
void gf_draw_rect_outline(gf_draw_buf* buf, gf_rect r, float thickness, gf_color col);
void gf_draw_rounded_rect(gf_draw_buf* buf, gf_rect r, float radius, gf_color col);
void gf_draw_rounded_rect_outline(gf_draw_buf* buf, gf_rect r, float radius, float thickness, gf_color col);
void gf_draw_circle(gf_draw_buf* buf, gf_vec2 center, float radius, gf_color col);
void gf_draw_circle_outline(gf_draw_buf* buf, gf_vec2 center, float radius, float thickness, gf_color col);
void gf_draw_line(gf_draw_buf* buf, gf_vec2 a, gf_vec2 b, float thickness, gf_color col);
void gf_draw_chevron(gf_draw_buf* buf, gf_vec2 center, float size, bool down, gf_color col);
void gf_draw_logo(gf_draw_buf* buf, gf_vec2 center, float diameter, bool with_bg_circle);
void gf_draw_logo_alpha(gf_draw_buf* buf, gf_vec2 center, float diameter, bool with_bg_circle, uint8_t alpha);
void gf_draw_text_len(
  gf_draw_buf* buf,
  gf_atlas*    atlas,
  float        x,
  float        y,
  float        px_height,
  const char*  text,
  size_t       len,
  gf_color     col,
  gf_arena*    scratch
);
void gf_draw_text(
  gf_draw_buf* buf,
  gf_atlas*    atlas,
  float        x,
  float        y,
  float        px_height,
  const char*  text,
  gf_color     col,
  gf_arena*    scratch
);

/* UI state records (fixed tables inside gf_context — zero heap). */
typedef struct gf_panel_state
{
  uint32_t id;
  bool     used;
  bool     dragging;
  bool     bubble_init;
  bool     tucked;
  bool     snapped_right;
  float    idle_sec;
  gf_vec2  drag_offset;
  gf_rect  last_rect;
} gf_panel_state;

typedef struct gf_scroll_state
{
  uint32_t id;
  bool     used;
  float    offset_y;
  float    content_h;
  float    vel_y;
  bool     dragging;
  bool     drag_armed;
  float    drag_start_x;
  float    drag_start_y;
  float    last_drag_y;
  float    drag_start_offset;
} gf_scroll_state;

typedef struct gf_pointer_state
{
  int32_t id;
  bool    active;
  bool    down;
  float   x;
  float   y;
} gf_pointer_state;

typedef struct gf_row_state
{
  bool  active;
  int   cols;
  int   index;
  float start_x;
  float start_y;
  float total_w;
  float max_row_h;
} gf_row_state;

typedef struct gf_group_state
{
  bool  active;
  float x;
  float y;
  float w;
  float header_h;
} gf_group_state;

typedef struct gf_toast_entry
{
  char  text[GF_MAX_LABEL_BUF];
  float remaining;
  float duration;
} gf_toast_entry;

typedef struct gf_anim_state
{
  uint32_t id;
  bool     used;
  float    value;
} gf_anim_state;

typedef enum gf_popup_kind
{
  GF_POPUP_NONE  = 0,
  GF_POPUP_COMBO = 1,
  GF_POPUP_COLOR = 2
} gf_popup_kind;

typedef struct gf_scroll_frame
{
  gf_scroll_state* state;
  gf_rect          rect;
  float            saved_x;
  float            saved_w;
  float            start_cursor_y;
  float            saved_max_y;
} gf_scroll_frame;

struct gf_context
{
  gf_arena     arena;
  size_t       frame_mark;
  gf_draw_buf  base_draw;
  gf_draw_buf  fg_draw;
  gf_draw_list out_list;

  gf_atlas    atlas;
  gf_ttf_font font;
  bool        has_font;
  gf_theme    theme;

  float     display_w;
  float     display_h;
  float     dpi_scale;
  gf_insets safe_insets;
  float     dt;
  bool      visible;
  bool      in_frame;

  gf_log_fn log_fn;
  void*     log_user;

  /* ID stack */
  uint32_t id_stack[GF_ID_STACK_MAX];
  int      id_top;

  /* Input state */
  gf_pointer_state pointers[GF_MAX_POINTERS];
  int32_t          primary_ptr_id;
  gf_vec2          ptr_pos;
  gf_vec2          ptr_prev;
  bool             ptr_down;
  bool             ptr_pressed;
  bool             ptr_released;
  float            scroll_dx;
  float            scroll_dy;

  uint32_t char_queue[GF_MAX_CHAR_QUEUE];
  int      char_count;
  gf_key   key_queue[GF_MAX_KEY_QUEUE];
  int      key_count;

  /* Interaction state */
  uint32_t      hot_id;
  uint32_t      active_id;
  uint32_t      focus_id;
  uint32_t      open_popup_id;
  gf_popup_kind open_popup_kind;
  gf_rect       open_popup_anchor;
  gf_rect       open_popup_rect;
  bool          popup_clicked_inside;
  bool          popup_wants_close;
  bool          wants_capture;
  bool          prev_wants_capture;
  bool          wants_keyboard;
  bool          consumed_press;
  bool          any_hovered;
  gf_rect       capture_rects[GF_MAX_CAPTURE_RECTS];
  int           capture_rect_count;
  gf_rect       prev_capture_rects[GF_MAX_CAPTURE_RECTS];
  int           prev_capture_rect_count;

  /* Persistent panel/scroll/anim tables */
  gf_panel_state  panels[GF_MAX_PANELS];
  gf_scroll_state scrolls[GF_MAX_SCROLLS];
  gf_toast_entry  toasts[GF_MAX_TOASTS];
  gf_anim_state   anims[GF_MAX_ANIMS];

  /* Active panel layout cursor */
  bool            in_panel;
  gf_rect         panel_rect;
  bool            panel_collapsed;
  gf_panel_state* cur_panel;
  float           cursor_x;
  float           cursor_y;
  float           content_x;
  float           content_w;
  float           content_max_y;
  bool            panel_has_body;

  gf_row_state    row_stack[GF_MAX_ROWS];
  int             row_top;
  gf_group_state  group_stack[GF_MAX_GROUPS];
  int             group_top;
  gf_scroll_frame scroll_stack[4];
  int             scroll_top;
};

/* Internal helpers shared across UI sources */
void     gf_log(const gf_context* ctx, int level, const char* msg);
uint32_t gf_id_seed(const gf_context* ctx);
uint32_t gf_id_from_str(const gf_context* ctx, const char* s);
uint32_t gf_id_from_u32(const gf_context* ctx, uint32_t v);

static inline float gf_dp(const gf_context* ctx, float dp) { return dp * ctx->dpi_scale; }
static inline float gf_sp(const gf_context* ctx, float sp) { return sp * ctx->dpi_scale; }
static inline float gf_font_px(const gf_context* ctx) { return gf_sp(ctx, ctx->theme.font_size_sp); }

static inline void gf_record_capture_rect(gf_context* ctx, gf_rect r)
{
  if (ctx && ctx->capture_rect_count < GF_MAX_CAPTURE_RECTS) {
    ctx->capture_rects[ctx->capture_rect_count++] = r;
  }
}

gf_rect gf_layout_next_rect(gf_context* ctx, float height_px);
void    gf_layout_advance(gf_context* ctx, gf_rect r);
gf_rect gf_safe_area(const gf_context* ctx);
void    gf_clamp_to_safe_area(const gf_context* ctx, float* x, float* y, float w, float h);
bool    gf_pointer_hit(const gf_context* ctx, gf_rect r);
bool    gf_widget_button_behavior(gf_context* ctx, uint32_t id, gf_rect r, bool* hovered, bool* held);

#endif /* GRAFT_INTERNAL_H */

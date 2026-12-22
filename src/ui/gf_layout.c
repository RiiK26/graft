/*
 * gf_layout.c — safe-area clamping, row splits, layout cursor, and hit testing.
 *
 * Usage:
 *   Internal layout helpers used by gf_widgets.c. Scales all spacing by dpi_scale,
 *   clamps draggable panels/bubbles inside Android safe_insets, and blocks pointer
 *   hits behind open deferred popups via gf_pointer_hit().
 */

#include "gf_internal.h"

gf_rect gf_safe_area(const gf_context* ctx)
{
  gf_rect r;
  r.x = ctx->safe_insets.left;
  r.y = ctx->safe_insets.top;
  r.w = gf_maxf(0.0f, ctx->display_w - ctx->safe_insets.left - ctx->safe_insets.right);
  r.h = gf_maxf(0.0f, ctx->display_h - ctx->safe_insets.top - ctx->safe_insets.bottom);
  return r;
}

void gf_clamp_to_safe_area(const gf_context* ctx, float* x, float* y, float w, float h)
{
  if (!ctx || !x || !y) {
    return;
  }
  gf_rect sa    = gf_safe_area(ctx);
  float   max_x = sa.x + gf_maxf(0.0f, sa.w - w);
  float   max_y = sa.y + gf_maxf(0.0f, sa.h - h);
  *x            = gf_clampf(*x, sa.x, max_x);
  *y            = gf_clampf(*y, sa.y, max_y);
}

void gf_row_begin(gf_context* ctx, int cols)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || cols < 1) {
    return;
  }
  if (ctx->row_top >= GF_MAX_ROWS) {
    return;
  }
  gf_row_state* rs = &ctx->row_stack[ctx->row_top++];
  rs->active       = true;
  rs->cols         = cols;
  rs->index        = 0;
  rs->start_x      = ctx->content_x;
  rs->start_y      = ctx->cursor_y;
  rs->total_w      = ctx->content_w;
  rs->max_row_h    = 0.0f;
}

void gf_row_end(gf_context* ctx)
{
  if (!ctx || ctx->row_top <= 0) {
    return;
  }
  gf_row_state rs = ctx->row_stack[--ctx->row_top];
  if (rs.index > 0) {
    ctx->cursor_y = rs.start_y + rs.max_row_h + gf_dp(ctx, ctx->theme.item_spacing_dp);
    if (ctx->cursor_y > ctx->content_max_y) {
      ctx->content_max_y = ctx->cursor_y;
    }
  }
  ctx->cursor_x = ctx->content_x;
}

gf_rect gf_layout_next_rect(gf_context* ctx, float height_px)
{
  gf_rect r = {0, 0, 0, 0};
  if (!ctx || !ctx->in_panel) {
    return r;
  }
  float sp = gf_dp(ctx, ctx->theme.item_spacing_dp);
  if (ctx->row_top > 0 && ctx->row_stack[ctx->row_top - 1].active) {
    gf_row_state* rs = &ctx->row_stack[ctx->row_top - 1];
    if (rs->index >= rs->cols) {
      rs->index = 0;
      rs->start_y += rs->max_row_h + sp;
      rs->max_row_h = 0.0f;
    }
    float gap = sp * (float) (rs->cols - 1);
    float cw  = (rs->total_w - gap) / (float) rs->cols;
    r.x       = rs->start_x + (float) rs->index * (cw + sp);
    r.y       = rs->start_y;
    r.w       = gf_maxf(1.0f, cw);
    r.h       = height_px;
    return r;
  }
  r.x = ctx->content_x;
  r.y = ctx->cursor_y;
  r.w = gf_maxf(1.0f, ctx->content_w);
  r.h = height_px;
  return r;
}

void gf_layout_advance(gf_context* ctx, gf_rect r)
{
  if (!ctx || !ctx->in_panel) {
    return;
  }
  float sp = gf_dp(ctx, ctx->theme.item_spacing_dp);
  if (ctx->row_top > 0 && ctx->row_stack[ctx->row_top - 1].active) {
    gf_row_state* rs = &ctx->row_stack[ctx->row_top - 1];
    if (r.h > rs->max_row_h) {
      rs->max_row_h = r.h;
    }
    rs->index++;
    float bottom = rs->start_y + rs->max_row_h + sp;
    if (bottom > ctx->content_max_y) {
      ctx->content_max_y = bottom;
    }
    return;
  }
  ctx->cursor_y = r.y + r.h + sp;
  if (ctx->cursor_y > ctx->content_max_y) {
    ctx->content_max_y = ctx->cursor_y;
  }
}

bool gf_pointer_hit(const gf_context* ctx, gf_rect r)
{
  if (!ctx) {
    return false;
  }
  /* Respect open popup blocking clicks on underlying panel controls. */
  if (ctx->open_popup_id != 0u && gf_rect_contains(ctx->open_popup_rect, ctx->ptr_pos.x, ctx->ptr_pos.y)) {
    return false;
  }
  gf_rect clip = gf_draw_current_clip(&ctx->base_draw);
  gf_rect eff  = gf_rect_intersect(r, clip);
  return gf_rect_contains(eff, ctx->ptr_pos.x, ctx->ptr_pos.y);
}

bool gf_widget_button_behavior(gf_context* ctx, uint32_t id, gf_rect r, bool* hovered, bool* held)
{
  bool hov = gf_pointer_hit(ctx, r);
  if (hov) {
    ctx->hot_id        = id;
    ctx->any_hovered   = true;
    ctx->wants_capture = true;
  }
  if (ctx->ptr_pressed && hov && ctx->active_id == 0u && !ctx->consumed_press) {
    ctx->active_id      = id;
    ctx->consumed_press = true;
  }
  bool is_held = (ctx->active_id == id) && ctx->ptr_down;
  bool clicked = false;
  if (ctx->active_id == id && ctx->ptr_released && hov) {
    clicked = true;
  }
  if (hovered) {
    *hovered = hov;
  }
  if (held) {
    *held = is_held;
  }
  return clicked;
}

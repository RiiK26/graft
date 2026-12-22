/*
 * gf_context.c — context initialization, input routing, frame lifecycle, and toasts.
 *
 * Usage:
 *   Carves gf_context, atlas metadata, and both draw layers (base + foreground
 *   popup/toast layer; defaults 24576 verts / 65536 indices) out of cfg->mem.
 *   gf_set_display() handles rotation/resize cleanup and re-bakes ASCII on DPI
 *   changes. Restores the frame scratch mark every frame for zero memory drift.
 */

#include "gf_internal.h"

#include <string.h>

void gf_log(const gf_context* ctx, int level, const char* msg)
{
  if (ctx && ctx->log_fn && msg) {
    ctx->log_fn(level, msg, ctx->log_user);
  }
}

uint32_t gf_id_seed(const gf_context* ctx)
{
  if (!ctx || ctx->id_top <= 0) {
    return 0u;
  }
  return ctx->id_stack[ctx->id_top - 1];
}

uint32_t gf_id_from_str(const gf_context* ctx, const char* s) { return gf_hash_str(s, gf_id_seed(ctx)); }

uint32_t gf_id_from_u32(const gf_context* ctx, uint32_t v) { return gf_hash_u32(v, gf_id_seed(ctx)); }

void gf_push_id(gf_context* ctx, uint32_t id)
{
  if (!ctx || ctx->id_top >= GF_ID_STACK_MAX) {
    return;
  }
  ctx->id_stack[ctx->id_top++] = gf_hash_u32(id, gf_id_seed(ctx));
}

void gf_push_id_str(gf_context* ctx, const char* str)
{
  if (!ctx || ctx->id_top >= GF_ID_STACK_MAX) {
    return;
  }
  ctx->id_stack[ctx->id_top++] = gf_hash_str(str, gf_id_seed(ctx));
}

void gf_pop_id(gf_context* ctx)
{
  if (!ctx || ctx->id_top <= 0) {
    return;
  }
  ctx->id_top--;
}

gf_result gf_init(gf_context** out_ctx, const gf_config* cfg)
{
  if (!out_ctx || !cfg || !cfg->mem || cfg->mem_size < sizeof(gf_context)) {
    return GF_ERR_INVALID_ARG;
  }
  *out_ctx = NULL;

  gf_arena  temp;
  gf_result r = gf_arena_init(&temp, cfg->mem, cfg->mem_size);
  if (r != GF_OK) {
    return r;
  }
  gf_context* ctx = (gf_context*) gf_arena_alloc(&temp, sizeof(gf_context), 16);
  if (!ctx) {
    return GF_ERR_OOM;
  }
  memset(ctx, 0, sizeof(*ctx));
  ctx->arena          = temp;
  ctx->log_fn         = cfg->log_fn;
  ctx->log_user       = cfg->log_user;
  ctx->theme          = gf_theme_dark();
  ctx->visible        = true;
  ctx->primary_ptr_id = -1;

  ctx->display_w      = cfg->display_width > 0.0f ? cfg->display_width : 1080.0f;
  ctx->display_h      = cfg->display_height > 0.0f ? cfg->display_height : 1920.0f;
  ctx->dpi_scale      = cfg->dpi_scale > 0.0f ? cfg->dpi_scale : 1.0f;
  ctx->safe_insets    = cfg->safe_insets;

  int      aw         = cfg->atlas_width > 0 ? cfg->atlas_width : 512;
  int      ah         = cfg->atlas_height > 0 ? cfg->atlas_height : 512;
  uint32_t max_g      = cfg->atlas_max_glyphs > 0 ? cfg->atlas_max_glyphs : 256u;
  r                   = gf_atlas_init(&ctx->atlas, cfg->atlas_pixels, aw, ah, &ctx->arena, max_g);
  if (r != GF_OK) {
    gf_log(ctx, GF_LOG_ERROR, "gf_atlas_init failed");
    return r;
  }

  uint32_t max_v = cfg->max_vertices > 0 ? cfg->max_vertices : 24576u;
  uint32_t max_i = cfg->max_indices > 0 ? cfg->max_indices : 65536u;
  uint32_t max_c = cfg->max_cmds > 0 ? cfg->max_cmds : 256u;
  r              = gf_draw_init(&ctx->base_draw, &ctx->arena, max_v, max_i, max_c);
  if (r != GF_OK) {
    gf_log(ctx, GF_LOG_ERROR, "gf_draw_init(base) failed");
    return r;
  }
  r = gf_draw_init(&ctx->fg_draw, &ctx->arena, max_v / 4u + 256u, max_i / 4u + 512u, max_c / 4u + 16u);
  if (r != GF_OK) {
    gf_log(ctx, GF_LOG_ERROR, "gf_draw_init(fg) failed");
    return r;
  }

  ctx->frame_mark = gf_arena_mark(&ctx->arena);

  if (cfg->ttf_data && cfg->ttf_size > 0) {
    r = gf_set_font(ctx, cfg->ttf_data, cfg->ttf_size);
    if (r != GF_OK) {
      gf_log(ctx, GF_LOG_WARN, "gf_set_font failed during init");
      return r;
    }
  }

  *out_ctx = ctx;
  return GF_OK;
}

gf_result gf_set_font(gf_context* ctx, const uint8_t* ttf_data, size_t ttf_size)
{
  if (!ctx || !ttf_data || ttf_size == 0) {
    return GF_ERR_INVALID_ARG;
  }
  gf_ttf_font font;
  gf_result   r = gf_ttf_init(&font, ttf_data, ttf_size);
  if (r != GF_OK) {
    return r;
  }
  ctx->font     = font;
  ctx->has_font = true;
  float px      = gf_font_px(ctx);
  r             = gf_atlas_bind_font(&ctx->atlas, &ctx->font, px);
  if (r != GF_OK) {
    return r;
  }
  size_t mark = gf_arena_mark(&ctx->arena);
  gf_atlas_bake_ascii(&ctx->atlas, px, &ctx->arena);
  gf_arena_restore(&ctx->arena, mark);
  return GF_OK;
}

void gf_set_display(gf_context* ctx, float width, float height, float dpi_scale, gf_insets safe_insets)
{
  if (!ctx) {
    return;
  }
  bool  resized     = false;
  bool  dpi_changed = false;
  float prev_w      = ctx->display_w;
  float prev_h      = ctx->display_h;
  float prev_dpi    = ctx->dpi_scale;

  if (width > 0.0f && width != prev_w) {
    ctx->display_w = width;
    resized        = true;
  }
  if (height > 0.0f && height != prev_h) {
    ctx->display_h = height;
    resized        = true;
  }
  if (dpi_scale > 0.0f && dpi_scale != prev_dpi) {
    ctx->dpi_scale = dpi_scale;
    dpi_changed    = true;
  }
  ctx->safe_insets = safe_insets;

  /* Close floating popups and cancel active drags on orientation/size flip. */
  if (resized || dpi_changed) {
    ctx->open_popup_id   = 0u;
    ctx->open_popup_kind = GF_POPUP_NONE;
    ctx->active_id       = 0u;
    for (int i = 0; i < GF_MAX_PANELS; ++i) {
      if (ctx->panels[i].used) {
        ctx->panels[i].dragging = false;
      }
    }
  }

  /* Re-bake ASCII glyphs at the new density when dpi_scale changes. */
  if (dpi_changed && ctx->has_font) {
    float px = gf_font_px(ctx);
    if (gf_atlas_bind_font(&ctx->atlas, &ctx->font, px) == GF_OK) {
      size_t mark = gf_arena_mark(&ctx->arena);
      gf_atlas_bake_ascii(&ctx->atlas, px, &ctx->arena);
      gf_arena_restore(&ctx->arena, mark);
    }
  }
}

const gf_arena* gf_get_arena(const gf_context* ctx) { return ctx ? &ctx->arena : NULL; }

gf_atlas* gf_get_atlas(gf_context* ctx) { return ctx ? &ctx->atlas : NULL; }

void gf_set_visible(gf_context* ctx, bool visible)
{
  if (!ctx) {
    return;
  }
  ctx->visible = visible;
  if (!visible) {
    ctx->open_popup_id   = 0u;
    ctx->open_popup_kind = GF_POPUP_NONE;
    ctx->focus_id        = 0u;
    ctx->active_id       = 0u;
    ctx->wants_keyboard  = false;
  }
}

bool gf_is_visible(const gf_context* ctx) { return ctx ? ctx->visible : false; }

void gf_input_pointer(gf_context* ctx, int32_t pointer_id, float x, float y, bool pressed)
{
  if (!ctx) {
    return;
  }
  gf_pointer_state* slot = NULL;
  for (int i = 0; i < GF_MAX_POINTERS; ++i) {
    if (ctx->pointers[i].active && ctx->pointers[i].id == pointer_id) {
      slot = &ctx->pointers[i];
      break;
    }
  }
  if (!slot && pressed) {
    for (int i = 0; i < GF_MAX_POINTERS; ++i) {
      if (!ctx->pointers[i].active) {
        slot         = &ctx->pointers[i];
        slot->active = true;
        slot->id     = pointer_id;
        slot->down   = false;
        break;
      }
    }
  }
  if (slot) {
    bool was_down = slot->down;
    slot->x       = x;
    slot->y       = y;
    slot->down    = pressed;
    if (!pressed && !was_down) {
      slot->active = false;
    }
  }

  /* Track primary pointer (first pointer pressed wins until lifted). */
  if (ctx->primary_ptr_id == -1 && pressed) {
    ctx->primary_ptr_id = pointer_id;
    ctx->ptr_prev.x     = x;
    ctx->ptr_prev.y     = y;
    ctx->ptr_pos.x      = x;
    ctx->ptr_pos.y      = y;
    ctx->ptr_pressed    = true;
    ctx->ptr_released   = false;
    ctx->ptr_down       = true;
  }
  else if (ctx->primary_ptr_id == pointer_id) {
    ctx->ptr_pos.x = x;
    ctx->ptr_pos.y = y;
    if (!pressed) {
      ctx->ptr_released   = true;
      ctx->ptr_down       = false;
      ctx->primary_ptr_id = -1;
      if (slot) {
        slot->active = false;
      }
    }
  }
  else if (ctx->primary_ptr_id == -1) {
    /* Hover motion when no pointer is pressed (useful for desktop preview). */
    ctx->ptr_pos.x = x;
    ctx->ptr_pos.y = y;
  }
}

void gf_input_scroll(gf_context* ctx, float dx, float dy)
{
  if (!ctx) {
    return;
  }
  ctx->scroll_dx += dx;
  ctx->scroll_dy += dy;
}

void gf_input_char(gf_context* ctx, uint32_t codepoint)
{
  if (!ctx || codepoint < 0x20u || codepoint == 0x7Fu) {
    return;
  }
  if (ctx->char_count < GF_MAX_CHAR_QUEUE) {
    ctx->char_queue[ctx->char_count++] = codepoint;
  }
}

void gf_input_key(gf_context* ctx, gf_key key)
{
  if (!ctx || key == GF_KEY_NONE) {
    return;
  }
  if (ctx->key_count < GF_MAX_KEY_QUEUE) {
    ctx->key_queue[ctx->key_count++] = key;
  }
}

bool gf_ui_wants_capture(const gf_context* ctx)
{
  if (!ctx) {
    return false;
  }
  if (ctx->active_id != 0u || ctx->open_popup_id != 0u) {
    return true;
  }
  /* On a fresh touch-down (no prior hover on Android), hit-test last frame's interactive rects
     immediately so ACTION_DOWN inside a panel/bubble is captured and taps outside pass through. */
  if (ctx->ptr_pressed && !ctx->in_frame) {
    for (int i = 0; i < ctx->prev_capture_rect_count; ++i) {
      if (gf_rect_contains(ctx->prev_capture_rects[i], ctx->ptr_pos.x, ctx->ptr_pos.y)) {
        return true;
      }
    }
    return false;
  }
  return ctx->wants_capture || ctx->prev_wants_capture;
}

bool gf_ui_wants_keyboard(const gf_context* ctx) { return ctx ? ctx->wants_keyboard : false; }

static void gf_render_toasts(gf_context* ctx)
{
  float pad     = gf_dp(ctx, ctx->theme.pad_dp);
  float font_px = gf_font_px(ctx);
  float line_h  = font_px * 1.25f;
  float y       = ctx->display_h - ctx->safe_insets.bottom - pad;
  float max_w =
    gf_maxf(gf_dp(ctx, 160.0f), ctx->display_w - ctx->safe_insets.left - ctx->safe_insets.right - pad * 2.0f);

  for (int i = 0; i < GF_MAX_TOASTS; ++i) {
    gf_toast_entry* t = &ctx->toasts[i];
    if (t->remaining <= 0.0f) {
      continue;
    }
    float alpha = 1.0f;
    if (t->remaining < 0.35f) {
      alpha = gf_clampf(t->remaining / 0.35f, 0.0f, 1.0f);
    }
    size_t len = gf_cstr_len(t->text);
    float  tw  = gf_atlas_measure_text(&ctx->atlas, t->text, len, font_px, &ctx->arena);
    float  bw  = gf_minf(max_w, tw + pad * 2.0f);
    float  bh  = line_h + pad * 1.1f;
    float  bx  = (ctx->display_w - bw) * 0.5f;
    y -= bh;
    gf_rect r    = {bx, y, bw, bh};
    uint8_t bg_a = (uint8_t) ((float) gf_color_a(ctx->theme.toast_bg) * alpha);
    uint8_t tx_a = (uint8_t) (255.0f * alpha);
    gf_draw_rounded_rect(&ctx->fg_draw, r, bh * 0.5f, gf_color_with_alpha(ctx->theme.toast_bg, bg_a));
    gf_draw_rounded_rect_outline(
      &ctx->fg_draw, r, bh * 0.5f, gf_dp(ctx, 1.0f), gf_color_with_alpha(ctx->theme.accent, (uint8_t) (200.0f * alpha))
    );
    float tx = bx + (bw - tw) * 0.5f;
    float ty = y + (bh - line_h) * 0.5f;
    gf_draw_text_len(
      &ctx->fg_draw, &ctx->atlas, tx, ty, font_px, t->text, len, gf_color_with_alpha(gf_rgb_hex(0xFFFFFFu, 255), tx_a),
      &ctx->arena
    );
    y -= gf_dp(ctx, 8.0f);
  }
}

const gf_draw_list* gf_begin_frame(gf_context* ctx, float dt_sec)
{
  if (!ctx) {
    return NULL;
  }
  gf_arena_restore(&ctx->arena, ctx->frame_mark);
  ctx->dt       = dt_sec >= 0.0f ? dt_sec : 0.0f;
  ctx->in_frame = true;

  gf_rect root  = {0.0f, 0.0f, ctx->display_w, ctx->display_h};
  gf_draw_reset(&ctx->base_draw, root, ctx->atlas.white_uv);
  gf_draw_reset(&ctx->fg_draw, root, ctx->atlas.white_uv);

  ctx->id_top               = 0;
  ctx->row_top              = 0;
  ctx->group_top            = 0;
  ctx->scroll_top           = 0;
  ctx->in_panel             = false;
  ctx->cur_panel            = NULL;
  ctx->hot_id               = 0u;
  ctx->any_hovered          = false;
  ctx->popup_clicked_inside = false;
  ctx->popup_wants_close    = false;
  ctx->consumed_press       = false;
  ctx->prev_wants_capture   = ctx->wants_capture;
  ctx->wants_capture        = false;
  ctx->capture_rect_count   = 0;
  ctx->wants_keyboard       = (ctx->focus_id != 0u);

  /* Advance toast timers. */
  for (int i = 0; i < GF_MAX_TOASTS; ++i) {
    if (ctx->toasts[i].remaining > 0.0f) {
      ctx->toasts[i].remaining -= ctx->dt;
      if (ctx->toasts[i].remaining < 0.0f) {
        ctx->toasts[i].remaining = 0.0f;
      }
    }
  }

  /* Clear any unvisited focus if Escape was pressed. */
  for (int i = 0; i < ctx->key_count; ++i) {
    if (ctx->key_queue[i] == GF_KEY_ESCAPE) {
      ctx->open_popup_id   = 0u;
      ctx->open_popup_kind = GF_POPUP_NONE;
      ctx->focus_id        = 0u;
      ctx->wants_keyboard  = false;
    }
  }

  if (ctx->open_popup_id != 0u) {
    if (gf_rect_contains(ctx->open_popup_rect, ctx->ptr_pos.x, ctx->ptr_pos.y)) {
      ctx->wants_capture = true;
    }
  }

  ctx->out_list.vertices     = ctx->base_draw.verts;
  ctx->out_list.vertex_count = 0;
  ctx->out_list.indices      = ctx->base_draw.indices;
  ctx->out_list.index_count  = 0;
  ctx->out_list.cmds         = ctx->base_draw.cmds;
  ctx->out_list.cmd_count    = 0;
  ctx->out_list.overflowed   = false;
  return &ctx->out_list;
}

const gf_draw_list* gf_end_frame(gf_context* ctx)
{
  if (!ctx) {
    return NULL;
  }
  while (ctx->in_panel) {
    gf_end_panel(ctx);
  }
  if (ctx->visible) {
    gf_render_toasts(ctx);
  }

  /* Dismiss popup on outside tap or explicit close request. */
  if (ctx->open_popup_id != 0u) {
    bool outside_tap = ctx->ptr_pressed && !ctx->popup_clicked_inside
                    && !gf_rect_contains(ctx->open_popup_rect, ctx->ptr_pos.x, ctx->ptr_pos.y)
                    && !gf_rect_contains(ctx->open_popup_anchor, ctx->ptr_pos.x, ctx->ptr_pos.y);
    if (ctx->popup_wants_close || outside_tap) {
      ctx->open_popup_id   = 0u;
      ctx->open_popup_kind = GF_POPUP_NONE;
    }
  }

  if (ctx->ptr_pressed && !ctx->any_hovered && !ctx->popup_clicked_inside) {
    ctx->focus_id       = 0u;
    ctx->wants_keyboard = false;
  }

  if (ctx->ptr_released) {
    ctx->active_id = 0u;
  }

  gf_draw_merge(&ctx->base_draw, &ctx->fg_draw);
  gf_arena_restore(&ctx->arena, ctx->frame_mark);

  ctx->prev_capture_rect_count = ctx->capture_rect_count;
  for (int i = 0; i < ctx->capture_rect_count; ++i) {
    ctx->prev_capture_rects[i] = ctx->capture_rects[i];
  }

  ctx->ptr_prev              = ctx->ptr_pos;
  ctx->ptr_pressed           = false;
  ctx->ptr_released          = false;
  ctx->scroll_dx             = 0.0f;
  ctx->scroll_dy             = 0.0f;
  ctx->char_count            = 0;
  ctx->key_count             = 0;
  ctx->in_frame              = false;

  ctx->out_list.vertices     = ctx->base_draw.verts;
  ctx->out_list.vertex_count = ctx->base_draw.vert_count;
  ctx->out_list.indices      = ctx->base_draw.indices;
  ctx->out_list.index_count  = ctx->base_draw.idx_count;
  ctx->out_list.cmds         = ctx->base_draw.cmds;
  ctx->out_list.cmd_count    = ctx->base_draw.cmd_count;
  ctx->out_list.overflowed   = ctx->base_draw.overflowed || ctx->fg_draw.overflowed;
  return &ctx->out_list;
}

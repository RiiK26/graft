/*
 * gf_widgets.c — complete immediate-mode overlay menu widget set and animations.
 *
 * Usage:
 *   Implements edge-snapping/auto-tucking gf_floating_bubble, gf_begin_panel /
 *   gf_end_panel, groups, kinetic scroll areas (momentum + vertical drag yield),
 *   sliding tabs, labels, badges, progress bars, animated buttons/toggles/checkboxes/
 *   radios (via fixed ctx->anims[] + gf_anim_step()), soft shadows, float/int sliders,
 *   steppers, deferred fading combo/color popups, UTF-8 text input, and toasts.
 *   Note: sliders inset travel by knob_r + 1dp and snap origins to whole pixels.
 */

#include "gf_internal.h"

#include <math.h>
#include <string.h>

static gf_panel_state* gf_find_panel(gf_context* ctx, uint32_t id)
{
  for (int i = 0; i < GF_MAX_PANELS; ++i) {
    if (ctx->panels[i].used && ctx->panels[i].id == id) {
      return &ctx->panels[i];
    }
  }
  for (int i = 0; i < GF_MAX_PANELS; ++i) {
    if (!ctx->panels[i].used) {
      ctx->panels[i].used     = true;
      ctx->panels[i].id       = id;
      ctx->panels[i].dragging = false;
      return &ctx->panels[i];
    }
  }
  return NULL;
}

static gf_scroll_state* gf_find_scroll(gf_context* ctx, uint32_t id)
{
  for (int i = 0; i < GF_MAX_SCROLLS; ++i) {
    if (ctx->scrolls[i].used && ctx->scrolls[i].id == id) {
      return &ctx->scrolls[i];
    }
  }
  for (int i = 0; i < GF_MAX_SCROLLS; ++i) {
    if (!ctx->scrolls[i].used) {
      ctx->scrolls[i].used      = true;
      ctx->scrolls[i].id        = id;
      ctx->scrolls[i].offset_y  = 0.0f;
      ctx->scrolls[i].content_h = 0.0f;
      ctx->scrolls[i].dragging  = false;
      return &ctx->scrolls[i];
    }
  }
  return NULL;
}

static void gf_draw_soft_shadow(gf_context* ctx, gf_draw_buf* buf, gf_rect r, float radius, float spread_dp)
{
  uint8_t base_a = gf_color_a(ctx->theme.shadow);
  if (base_a == 0) {
    return;
  }
  const float mults[3]  = {1.0f, 0.62f, 0.32f};
  const float alphas[3] = {0.22f, 0.34f, 0.50f};
  float       spread    = gf_dp(ctx, spread_dp);
  for (int i = 0; i < 3; ++i) {
    float   s  = spread * mults[i];
    float   dy = s * 0.45f;
    gf_rect sr = {r.x - s * 0.5f, r.y + dy, r.w + s, r.h + s * 0.5f};
    uint8_t a  = (uint8_t) ((float) base_a * alphas[i]);
    gf_draw_rounded_rect(buf, sr, radius + s * 0.4f, gf_color_with_alpha(ctx->theme.shadow, a));
  }
}

static void gf_anim_reset(gf_context* ctx, uint32_t id)
{
  for (int i = 0; i < GF_MAX_ANIMS; ++i) {
    if (ctx->anims[i].used && ctx->anims[i].id == id) {
      ctx->anims[i].used = false;
      return;
    }
  }
}

static float gf_anim_step_from(gf_context* ctx, uint32_t id, float initial, float target, float speed)
{
  gf_anim_state* slot = NULL;
  for (int i = 0; i < GF_MAX_ANIMS; ++i) {
    if (ctx->anims[i].used && ctx->anims[i].id == id) {
      slot = &ctx->anims[i];
      break;
    }
  }
  if (!slot) {
    for (int i = 0; i < GF_MAX_ANIMS; ++i) {
      if (!ctx->anims[i].used) {
        slot        = &ctx->anims[i];
        slot->used  = true;
        slot->id    = id;
        slot->value = initial;
        return initial;
      }
    }
    return target;
  }
  float dt = gf_clampf(ctx->dt, 0.0f, 0.05f);
  if (dt > 0.0f) {
    float k = 1.0f - expf(-speed * dt);
    slot->value += (target - slot->value) * k;
    if (fabsf(target - slot->value) < 0.002f) {
      slot->value = target;
    }
  }
  return slot->value;
}

static float gf_anim_step(gf_context* ctx, uint32_t id, float target, float speed)
{
  return gf_anim_step_from(ctx, id, target, target, speed);
}

static float gf_text_y_centered(gf_rect r, float font_px) { return r.y + (r.h - font_px) * 0.5f; }

static void
gf_draw_text_vcenter(gf_context* ctx, gf_draw_buf* buf, gf_rect r, float x, const char* text, size_t len, gf_color col)
{
  float fpx = gf_font_px(ctx);
  gf_draw_text_len(buf, &ctx->atlas, x, gf_text_y_centered(r, fpx), fpx, text, len, col, &ctx->arena);
}

static void gf_draw_text_center(gf_context* ctx, gf_draw_buf* buf, gf_rect r, const char* text, gf_color col)
{
  if (!text) {
    return;
  }
  size_t len = gf_cstr_len(text);
  float  fpx = gf_font_px(ctx);
  float  tw  = gf_atlas_measure_text(&ctx->atlas, text, len, fpx, &ctx->arena);
  float  tx  = r.x + (r.w - tw) * 0.5f;
  float  ty  = gf_text_y_centered(r, fpx);
  gf_draw_text_len(buf, &ctx->atlas, tx, ty, fpx, text, len, col, &ctx->arena);
}

/* ---- Floating Bubble (edge-snapping, auto-tuck / push-to-hide logo trigger) ---- */

static void gf_anim_set(gf_context* ctx, uint32_t id, float value)
{
  for (int i = 0; i < GF_MAX_ANIMS; ++i) {
    if (ctx->anims[i].used && ctx->anims[i].id == id) {
      ctx->anims[i].value = value;
      return;
    }
  }
  for (int i = 0; i < GF_MAX_ANIMS; ++i) {
    if (!ctx->anims[i].used) {
      ctx->anims[i].used  = true;
      ctx->anims[i].id    = id;
      ctx->anims[i].value = value;
      return;
    }
  }
}

bool gf_floating_bubble(gf_context* ctx, const char* id, float* x, float* y, float size_dp, const char* label)
{
  if (!ctx || !x || !y) {
    return false;
  }
  uint32_t        bid       = gf_id_from_str(ctx, id ? id : "bubble");
  uint32_t        anim_x_id = gf_hash_u32(0xB0B1u, bid);
  uint32_t        anim_a_id = gf_hash_u32(0xB0B2u, bid);
  gf_panel_state* ps        = gf_find_panel(ctx, bid);
  gf_rect         sa        = gf_safe_area(ctx);
  float           sz        = gf_dp(ctx, size_dp > 0.0f ? size_dp : 48.0f);
  float           edge_gap  = gf_dp(ctx, 6.0f);
  float           left_open = sa.x + edge_gap;
  float           rgt_open  = sa.x + gf_maxf(0.0f, sa.w - sz) - edge_gap;
  if (rgt_open < left_open) {
    rgt_open = left_open;
  }
  /* Tuck half off the physical screen edge even when safe_insets reserve cutout space. */
  float left_tuck = -sz * 0.5f;
  float rgt_tuck  = ctx->display_w - sz * 0.5f;
  float max_y     = sa.y + gf_maxf(0.0f, sa.h - sz);
  *y              = gf_clampf(*y, sa.y, max_y);

  if (ps && !ps->bubble_init) {
    ps->bubble_init   = true;
    ps->snapped_right = ((*x + sz * 0.5f) >= sa.x + sa.w * 0.5f);
    ps->tucked        = false;
    ps->idle_sec      = 0.0f;
  }

  float draw_x = *x;
  if (ps && !ps->dragging) {
    float target_x = ps->snapped_right ? (ps->tucked ? rgt_tuck : rgt_open) : (ps->tucked ? left_tuck : left_open);
    draw_x         = gf_anim_step_from(ctx, anim_x_id, target_x, target_x, 14.0f);
  }
  gf_rect r         = {draw_x, *y, sz, sz};

  bool hov          = gf_pointer_hit(ctx, r);
  bool held_or_down = hov && ctx->ptr_down;
  if (hov) {
    ctx->any_hovered = true;
    if (ctx->ptr_down || ctx->ptr_pressed) {
      ctx->wants_capture = true;
    }
    if (held_or_down && ps) {
      ps->idle_sec = 0.0f;
    }
  }
  if (ctx->ptr_pressed && hov && ctx->active_id == 0u && !ctx->consumed_press) {
    ctx->active_id      = bid;
    ctx->consumed_press = true;
    if (ps) {
      ps->dragging      = false;
      ps->idle_sec      = 0.0f;
      ps->drag_offset.x = ctx->ptr_pos.x - draw_x;
      ps->drag_offset.y = ctx->ptr_pos.y - *y;
    }
  }
  bool clicked = false;
  if (ctx->active_id == bid && ps) {
    ctx->wants_capture = true;
    ps->idle_sec       = 0.0f;
    float nx           = ctx->ptr_pos.x - ps->drag_offset.x;
    float ny           = ctx->ptr_pos.y - ps->drag_offset.y;
    float dx           = nx - draw_x;
    float dy           = ny - *y;
    float thresh       = gf_dp(ctx, 6.0f);
    if (!ps->dragging && (dx * dx + dy * dy) > (thresh * thresh)) {
      ps->dragging = true;
      ps->tucked   = false;
    }
    if (ps->dragging && ctx->ptr_down) {
      /* Allow sliding past physical left/right bezels so user can tuck immediately. */
      *x     = gf_clampf(nx, -sz * 0.55f, ctx->display_w - sz * 0.45f);
      *y     = gf_clampf(ny, sa.y, max_y);
      draw_x = *x;
      r.x    = draw_x;
      r.y    = *y;
      gf_anim_set(ctx, anim_x_id, draw_x);
    }
    if (ctx->ptr_released) {
      if (!ps->dragging && hov) {
        clicked    = true;
        ps->tucked = false;
      }
      else if (ps->dragging) {
        if (*x < sa.x - sz * 0.12f) {
          ps->snapped_right = false;
          ps->tucked        = true;
        }
        else if (*x > sa.x + sa.w - sz * 0.88f) {
          ps->snapped_right = true;
          ps->tucked        = true;
        }
        else {
          ps->snapped_right = ((*x + sz * 0.5f) >= sa.x + sa.w * 0.5f);
          ps->tucked        = false;
        }
        *x = ps->snapped_right ? (ps->tucked ? rgt_tuck : rgt_open) : (ps->tucked ? left_tuck : left_open);
      }
      ps->dragging = false;
      ps->idle_sec = 0.0f;
    }
  }
  else if (ps && !held_or_down && ctx->dt > 0.0f) {
    /* Gently auto-tuck to bezel after 1.8s idle so the target app stays unobstructed. */
    ps->idle_sec += gf_clampf(ctx->dt, 0.0f, 0.05f);
    if (ps->idle_sec >= 1.8f) {
      ps->tucked = true;
      *x         = ps->snapped_right ? rgt_tuck : left_tuck;
    }
  }

  float   target_a = (ps && ps->tucked && !held_or_down && !ps->dragging) ? 0.68f : 1.0f;
  float   alpha_f  = gf_anim_step(ctx, anim_a_id, target_a, 12.0f);
  uint8_t alpha    = (uint8_t) (255.0f * gf_clampf(alpha_f, 0.0f, 1.0f));
  uint8_t sh_a     = (uint8_t) ((float) gf_color_a(ctx->theme.shadow) * alpha_f);
  gf_vec2 c        = {r.x + sz * 0.5f, r.y + sz * 0.5f};
  gf_vec2 sh_c     = {c.x, c.y + gf_dp(ctx, 2.0f)};
  gf_draw_circle(&ctx->base_draw, sh_c, sz * 0.5f, gf_color_with_alpha(ctx->theme.shadow, sh_a));
  if (label && label[0] != '\0') {
    uint8_t bg_a = (uint8_t) ((float) gf_color_a(ctx->theme.bubble_bg) * alpha_f);
    gf_draw_circle(&ctx->base_draw, c, sz * 0.5f, gf_color_with_alpha(ctx->theme.bubble_bg, bg_a));
    gf_draw_text_center(ctx, &ctx->base_draw, r, label, gf_color_with_alpha(ctx->theme.accent, alpha));
  }
  else {
    gf_draw_logo_alpha(&ctx->base_draw, c, sz, true, alpha);
  }
  gf_color ring_col = (held_or_down || ctx->active_id == bid) ? ctx->theme.accent_hover : ctx->theme.accent;
  gf_draw_circle_outline(&ctx->base_draw, c, sz * 0.5f, gf_dp(ctx, 1.8f), gf_color_with_alpha(ring_col, alpha));
  gf_record_capture_rect(ctx, r);
  return clicked;
}

/* ---- Panel / Window ---- */

bool gf_begin_panel(gf_context* ctx, const char* title, float* x, float* y, float width_dp, float height_dp)
{
  if (!ctx || !ctx->visible || !x || !y) {
    return false;
  }
  if (ctx->in_panel) {
    gf_end_panel(ctx);
  }

  uint32_t pid = gf_id_from_str(ctx, title ? title : "panel");
  gf_push_id(ctx, pid);
  gf_panel_state* ps = gf_find_panel(ctx, pid);

  float w            = gf_dp(ctx, width_dp > 0.0f ? width_dp : 300.0f);
  float hdr_h        = gf_dp(ctx, ctx->theme.header_height_dp);
  float h            = gf_dp(ctx, height_dp > 0.0f ? height_dp : 420.0f);
  float rad          = gf_dp(ctx, ctx->theme.rounding_dp);
  float bw           = gf_dp(ctx, ctx->theme.border_width_dp);
  float pad          = gf_dp(ctx, ctx->theme.pad_dp);

  gf_rect sa         = gf_safe_area(ctx);
  if (sa.w > 0.0f && w > sa.w) {
    w = sa.w;
  }
  if (sa.h > 0.0f && h > sa.h) {
    h = sa.h;
  }

  gf_clamp_to_safe_area(ctx, x, y, w, h);

  gf_rect panel_r = {*x, *y, w, h};
  gf_rect hdr_r   = {*x, *y, w, hdr_h};

  if (gf_rect_contains(panel_r, ctx->ptr_pos.x, ctx->ptr_pos.y)) {
    ctx->wants_capture = true;
    ctx->any_hovered   = true;
  }

  /* Header drag across the full title bar (show/hide lives on gf_floating_bubble). */
  uint32_t did      = gf_id_from_str(ctx, "__drag");
  bool     drag_hov = gf_pointer_hit(ctx, hdr_r);
  if (ctx->ptr_pressed && drag_hov && ctx->active_id == 0u && !ctx->consumed_press) {
    ctx->active_id      = did;
    ctx->consumed_press = true;
    if (ps) {
      ps->dragging      = true;
      ps->drag_offset.x = ctx->ptr_pos.x - *x;
      ps->drag_offset.y = ctx->ptr_pos.y - *y;
    }
  }
  if (ctx->active_id == did && ps && ps->dragging) {
    ctx->wants_capture = true;
    if (ctx->ptr_down) {
      *x = ctx->ptr_pos.x - ps->drag_offset.x;
      *y = ctx->ptr_pos.y - ps->drag_offset.y;
      gf_clamp_to_safe_area(ctx, x, y, w, h);
      panel_r.x = *x;
      panel_r.y = *y;
      hdr_r.x   = *x;
      hdr_r.y   = *y;
    }
    if (ctx->ptr_released) {
      ps->dragging = false;
    }
  }

  if (ps) {
    ps->last_rect = panel_r;
  }
  gf_record_capture_rect(ctx, panel_r);

  /* Shadow + body + header chrome. */
  gf_draw_soft_shadow(ctx, &ctx->base_draw, panel_r, rad, 8.0f);
  gf_draw_rounded_rect(&ctx->base_draw, panel_r, rad, ctx->theme.panel_bg);
  gf_draw_rounded_rect(&ctx->base_draw, hdr_r, rad, ctx->theme.panel_header_bg);
  /* Flatten bottom corners of header bar for crisp seam. */
  gf_rect seam = {hdr_r.x, hdr_r.y + hdr_h * 0.5f, hdr_r.w, hdr_h * 0.5f};
  gf_draw_rect(&ctx->base_draw, seam, ctx->theme.panel_header_bg);
  gf_rect rule = {hdr_r.x, hdr_r.y + hdr_h - bw, hdr_r.w, bw};
  gf_draw_rect(&ctx->base_draw, rule, ctx->theme.accent);
  gf_draw_rounded_rect_outline(&ctx->base_draw, panel_r, rad, bw, ctx->theme.panel_border);

  /* graft logo emblem + title text */
  float   logo_d = gf_dp(ctx, 24.0f);
  gf_vec2 logo_c = {hdr_r.x + pad + logo_d * 0.5f, hdr_r.y + hdr_h * 0.5f};
  gf_draw_logo(&ctx->base_draw, logo_c, logo_d, true);
  if (title) {
    gf_draw_text_vcenter(
      ctx, &ctx->base_draw, hdr_r, logo_c.x + logo_d * 0.5f + gf_dp(ctx, 8.0f), title, gf_cstr_len(title),
      ctx->theme.text
    );
  }

  ctx->in_panel        = true;
  ctx->panel_rect      = panel_r;
  ctx->panel_collapsed = false;
  ctx->cur_panel       = ps;
  ctx->content_x       = panel_r.x + pad;
  ctx->content_w       = gf_maxf(1.0f, panel_r.w - pad * 2.0f);
  ctx->cursor_x        = ctx->content_x;
  ctx->cursor_y        = hdr_r.y + hdr_h + pad;
  ctx->content_max_y   = ctx->cursor_y;

  gf_rect body_clip = {panel_r.x + bw, hdr_r.y + hdr_h, panel_r.w - bw * 2.0f, gf_maxf(0.0f, panel_r.h - hdr_h - bw)};
  gf_draw_push_clip(&ctx->base_draw, body_clip);
  ctx->panel_has_body = true;
  return true;
}

void gf_end_panel(gf_context* ctx)
{
  if (!ctx || !ctx->in_panel) {
    return;
  }
  while (ctx->row_top > 0) {
    gf_row_end(ctx);
  }
  while (ctx->scroll_top > 0) {
    gf_end_scroll(ctx);
  }
  while (ctx->group_top > 0) {
    gf_group_end(ctx);
  }
  if (ctx->panel_has_body) {
    gf_draw_pop_clip(&ctx->base_draw);
  }
  gf_pop_id(ctx);
  ctx->in_panel       = false;
  ctx->cur_panel      = NULL;
  ctx->panel_has_body = false;
}

/* ---- Group Box ---- */

void gf_group_begin(gf_context* ctx, const char* title)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || ctx->group_top >= GF_MAX_GROUPS) {
    return;
  }
  float           pad   = gf_dp(ctx, 8.0f);
  float           fpx   = gf_font_px(ctx);
  float           hdr_h = (title && title[0] != '\0') ? (fpx * 1.35f + gf_dp(ctx, 4.0f)) : pad;
  gf_group_state* gs    = &ctx->group_stack[ctx->group_top++];
  gs->active            = true;
  gs->x                 = ctx->content_x;
  gs->y                 = ctx->cursor_y;
  gs->w                 = ctx->content_w;
  gs->header_h          = hdr_h;

  if (title && title[0] != '\0') {
    gf_rect tr = {gs->x + pad, gs->y, gs->w - pad * 2.0f, hdr_h};
    gf_draw_text_vcenter(ctx, &ctx->base_draw, tr, tr.x, title, gf_cstr_len(title), ctx->theme.accent);
  }
  ctx->content_x += pad;
  ctx->content_w = gf_maxf(1.0f, ctx->content_w - pad * 2.0f);
  ctx->cursor_y += hdr_h + gf_dp(ctx, 2.0f);
}

void gf_group_end(gf_context* ctx)
{
  if (!ctx || ctx->group_top <= 0) {
    return;
  }
  float          pad    = gf_dp(ctx, 8.0f);
  gf_group_state gs     = ctx->group_stack[--ctx->group_top];
  float          bottom = ctx->cursor_y + pad * 0.5f;
  gf_rect        box    = {gs.x, gs.y, gs.w, gf_maxf(1.0f, bottom - gs.y)};
  gf_draw_rounded_rect_outline(
    &ctx->base_draw, box, gf_dp(ctx, 6.0f), gf_dp(ctx, ctx->theme.border_width_dp), ctx->theme.separator
  );
  ctx->content_x = gs.x;
  ctx->content_w = gs.w;
  ctx->cursor_y  = bottom + gf_dp(ctx, ctx->theme.item_spacing_dp);
  if (ctx->cursor_y > ctx->content_max_y) {
    ctx->content_max_y = ctx->cursor_y;
  }
}

/* ---- Scroll Region ---- */

bool gf_begin_scroll(gf_context* ctx, const char* id, float height_dp)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || ctx->scroll_top >= 4) {
    return false;
  }
  uint32_t sid = gf_id_from_str(ctx, id ? id : "scroll");
  gf_push_id(ctx, sid);
  gf_scroll_state* st = gf_find_scroll(ctx, sid);
  float            remaining =
    gf_maxf(0.0f, (ctx->panel_rect.y + ctx->panel_rect.h - gf_dp(ctx, ctx->theme.pad_dp)) - ctx->cursor_y);
  float h = height_dp > 0.0f ? gf_dp(ctx, height_dp) : remaining;
  if (ctx->scroll_top == 0 && h > remaining) {
    h = remaining;
  }
  gf_rect r = {ctx->content_x, ctx->cursor_y, ctx->content_w, h};

  bool hov  = gf_pointer_hit(ctx, r);
  if (hov && st) {
    ctx->wants_capture = true;
    st->offset_y -= ctx->scroll_dy * gf_dp(ctx, 28.0f);
  }

  /* Touch drag scrolling with momentum & vertical drag yield over child widgets. */
  if (st && st->content_h > r.h) {
    float dt = gf_clampf(ctx->dt, 0.0f, 0.05f);
    if (ctx->ptr_pressed && hov) {
      st->dragging          = false;
      st->drag_armed        = true;
      st->vel_y             = 0.0f;
      st->drag_start_x      = ctx->ptr_pos.x;
      st->drag_start_y      = ctx->ptr_pos.y;
      st->last_drag_y       = ctx->ptr_pos.y;
      st->drag_start_offset = st->offset_y;
    }
    if (!ctx->ptr_down || ctx->open_popup_id != 0u) {
      st->drag_armed = false;
    }
    if (ctx->ptr_down && st->drag_armed && ctx->active_id != sid) {
      float dx     = fabsf(ctx->ptr_pos.x - st->drag_start_x);
      float dy     = fabsf(ctx->ptr_pos.y - st->drag_start_y);
      float thresh = gf_dp(ctx, 8.0f);
      /* Yield tap to vertical scroll when gesture is clearly vertical (preserves horizontal sliders). */
      if (!st->dragging && dy > thresh && dy > dx * 1.4f) {
        st->dragging    = true;
        ctx->active_id  = sid;
        st->last_drag_y = ctx->ptr_pos.y;
      }
    }
    if (ctx->active_id == sid && st->dragging) {
      float step_dy   = ctx->ptr_pos.y - st->last_drag_y;
      st->last_drag_y = ctx->ptr_pos.y;
      st->offset_y    = st->drag_start_offset - (ctx->ptr_pos.y - st->drag_start_y);
      if (dt > 0.0005f) {
        float inst_v = -step_dy / dt;
        st->vel_y    = st->vel_y * 0.55f + inst_v * 0.45f;
      }
      if (ctx->ptr_released) {
        st->dragging   = false;
        st->drag_armed = false;
      }
    }
    else if (!st->dragging && fabsf(st->vel_y) > 4.0f && dt > 0.0f) {
      st->offset_y += st->vel_y * dt;
      st->vel_y *= expf(-7.5f * dt);
    }
    else if (!st->dragging) {
      st->vel_y = 0.0f;
    }
    float max_off = gf_maxf(0.0f, st->content_h - r.h);
    if (st->offset_y < 0.0f) {
      st->offset_y = 0.0f;
      st->vel_y    = 0.0f;
    }
    else if (st->offset_y > max_off) {
      st->offset_y = max_off;
      st->vel_y    = 0.0f;
    }
  }
  else if (st) {
    st->drag_armed = false;
    st->dragging   = false;
    st->offset_y   = 0.0f;
    st->vel_y      = 0.0f;
  }

  gf_scroll_frame* sf = &ctx->scroll_stack[ctx->scroll_top++];
  sf->state           = st;
  sf->rect            = r;
  sf->saved_x         = ctx->content_x;
  sf->saved_w         = ctx->content_w;
  sf->saved_max_y     = ctx->content_max_y;
  sf->start_cursor_y  = r.y - (st ? st->offset_y : 0.0f);

  gf_draw_push_clip(&ctx->base_draw, r);
  ctx->content_w     = gf_maxf(1.0f, r.w - gf_dp(ctx, 6.0f));
  ctx->cursor_y      = sf->start_cursor_y;
  ctx->content_max_y = sf->start_cursor_y;
  return true;
}

void gf_end_scroll(gf_context* ctx)
{
  if (!ctx || ctx->scroll_top <= 0) {
    return;
  }
  gf_scroll_frame sf        = ctx->scroll_stack[--ctx->scroll_top];
  float           content_h = gf_maxf(0.0f, ctx->content_max_y - sf.start_cursor_y);
  if (sf.state) {
    sf.state->content_h = content_h;
    float max_off       = gf_maxf(0.0f, content_h - sf.rect.h);
    sf.state->offset_y  = gf_clampf(sf.state->offset_y, 0.0f, max_off);
  }
  gf_draw_pop_clip(&ctx->base_draw);

  /* Draw slim scrollbar indicator if overflowing. */
  if (sf.state && content_h > sf.rect.h + 1.0f) {
    float   bar_w   = gf_dp(ctx, 3.0f);
    float   track_h = sf.rect.h;
    float   thumb_h = gf_maxf(gf_dp(ctx, 20.0f), track_h * (track_h / content_h));
    float   max_off = content_h - track_h;
    float   frac    = max_off > 0.0f ? (sf.state->offset_y / max_off) : 0.0f;
    float   thumb_y = sf.rect.y + frac * (track_h - thumb_h);
    gf_rect thumb   = {sf.rect.x + sf.rect.w - bar_w, thumb_y, bar_w, thumb_h};
    gf_draw_rounded_rect(&ctx->base_draw, thumb, bar_w * 0.5f, ctx->theme.scrollbar);
  }

  ctx->content_x     = sf.saved_x;
  ctx->content_w     = sf.saved_w;
  ctx->cursor_y      = sf.rect.y + sf.rect.h + gf_dp(ctx, ctx->theme.item_spacing_dp);
  ctx->content_max_y = gf_maxf(sf.saved_max_y, ctx->cursor_y);
  gf_pop_id(ctx);
}

/* ---- Tabs ---- */

bool gf_tabs(gf_context* ctx, const char* const* names, int count, int* active_index)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !names || count <= 0 || !active_index) {
    return false;
  }
  float   h       = gf_dp(ctx, ctx->theme.small_height_dp + 4.0f);
  gf_rect bar     = gf_layout_next_rect(ctx, h);
  float   tab_w   = bar.w / (float) count;
  bool    changed = false;

  gf_draw_rounded_rect(&ctx->base_draw, bar, gf_dp(ctx, 6.0f), ctx->theme.control_bg);
  gf_push_id_str(ctx, "__tabs");
  uint32_t anim_id = gf_id_from_str(ctx, "__slide");
  float    sel_pos = gf_anim_step(ctx, anim_id, (float) gf_clampi(*active_index, 0, count - 1), 18.0f);
  for (int i = 0; i < count; ++i) {
    gf_rect  tr   = {bar.x + (float) i * tab_w, bar.y, tab_w, h};
    uint32_t tid  = gf_id_from_u32(ctx, (uint32_t) i);
    bool     hov  = false;
    bool     held = false;
    if (gf_widget_button_behavior(ctx, tid, tr, &hov, &held)) {
      if (*active_index != i) {
        *active_index = i;
        changed       = true;
      }
    }
    bool sel = (*active_index == i);
    if (hov && !sel) {
      gf_draw_rounded_rect(&ctx->base_draw, tr, gf_dp(ctx, 6.0f), ctx->theme.control_hover);
    }
    gf_draw_text_center(ctx, &ctx->base_draw, tr, names[i], sel ? ctx->theme.accent : ctx->theme.text_muted);
  }
  float   ul_pad = gf_dp(ctx, 6.0f);
  gf_rect ul     = {
    bar.x + sel_pos * tab_w + ul_pad, bar.y + bar.h - gf_dp(ctx, 3.0f), gf_maxf(1.0f, tab_w - ul_pad * 2.0f),
    gf_dp(ctx, 3.0f)
  };
  gf_draw_rounded_rect(&ctx->base_draw, ul, gf_dp(ctx, 1.5f), ctx->theme.accent);
  gf_pop_id(ctx);
  gf_layout_advance(ctx, bar);
  return changed;
}

/* ---- Display & Layout Helpers ---- */

void gf_label_len(gf_context* ctx, const char* text, size_t len)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !text) {
    return;
  }
  float   fpx = gf_font_px(ctx);
  gf_rect r   = gf_layout_next_rect(ctx, fpx * 1.3f);
  gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, text, len, ctx->theme.text);
  gf_layout_advance(ctx, r);
}

void gf_label(gf_context* ctx, const char* text)
{
  if (!text) {
    return;
  }
  gf_label_len(ctx, text, gf_cstr_len(text));
}

void gf_label_i32(gf_context* ctx, const char* prefix, int32_t value)
{
  char   buf[GF_MAX_LABEL_BUF];
  size_t pos = 0;
  if (prefix) {
    gf_cstr_copy(buf, sizeof(buf), prefix);
    pos = gf_cstr_len(buf);
  }
  if (pos + 1 < sizeof(buf)) {
    pos += gf_fmt_i32(value, buf + pos, sizeof(buf) - pos);
  }
  gf_label_len(ctx, buf, pos);
}

void gf_label_f32(gf_context* ctx, const char* prefix, float value, int decimals)
{
  char   buf[GF_MAX_LABEL_BUF];
  size_t pos = 0;
  if (prefix) {
    gf_cstr_copy(buf, sizeof(buf), prefix);
    pos = gf_cstr_len(buf);
  }
  if (pos + 1 < sizeof(buf)) {
    pos += gf_fmt_f32(value, decimals, buf + pos, sizeof(buf) - pos);
  }
  gf_label_len(ctx, buf, pos);
}

void gf_text_wrapped(gf_context* ctx, const char* text)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !text) {
    return;
  }
  float       fpx    = gf_font_px(ctx);
  float       line_h = fpx * 1.3f;
  float       max_w  = ctx->content_w;
  const char* p      = text;

  while (*p != '\0') {
    const char* line_start = p;
    const char* last_space = NULL;
    const char* cur        = p;
    while (*cur != '\0' && *cur != '\n') {
      if (*cur == ' ') {
        last_space = cur;
      }
      const char* next = cur + 1;
      float       w    = gf_atlas_measure_text(&ctx->atlas, line_start, (size_t) (next - line_start), fpx, &ctx->arena);
      if (w > max_w && cur > line_start) {
        if (last_space && last_space > line_start) {
          cur = last_space;
        }
        break;
      }
      cur = next;
    }
    gf_rect r = gf_layout_next_rect(ctx, line_h);
    gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, line_start, (size_t) (cur - line_start), ctx->theme.text_muted);
    gf_layout_advance(ctx, r);
    p = cur;
    if (*p == ' ' || *p == '\n') {
      p++;
    }
  }
}

void gf_section(gf_context* ctx, const char* title)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !title) {
    return;
  }
  float   fpx = gf_font_px(ctx);
  gf_rect r   = gf_layout_next_rect(ctx, fpx * 1.45f);
  gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, title, gf_cstr_len(title), ctx->theme.accent);
  gf_rect ul = {r.x, r.y + r.h - gf_dp(ctx, 1.5f), r.w, gf_dp(ctx, 1.5f)};
  gf_draw_rect(&ctx->base_draw, ul, ctx->theme.separator);
  gf_layout_advance(ctx, r);
}

void gf_separator(gf_context* ctx)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed) {
    return;
  }
  float   h = gf_dp(ctx, 1.0f);
  gf_rect r = gf_layout_next_rect(ctx, h);
  gf_draw_rect(&ctx->base_draw, r, ctx->theme.separator);
  gf_layout_advance(ctx, r);
}

void gf_spacing(gf_context* ctx, float dp)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || dp <= 0.0f) {
    return;
  }
  ctx->cursor_y += gf_dp(ctx, dp);
  if (ctx->cursor_y > ctx->content_max_y) {
    ctx->content_max_y = ctx->cursor_y;
  }
}

void gf_badge(gf_context* ctx, const char* text, gf_color bg, gf_color fg)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !text) {
    return;
  }
  size_t  len  = gf_cstr_len(text);
  float   fpx  = gf_font_px(ctx);
  float   tw   = gf_atlas_measure_text(&ctx->atlas, text, len, fpx, &ctx->arena);
  float   h    = fpx * 1.45f;
  float   bw   = gf_minf(ctx->content_w, tw + gf_dp(ctx, 16.0f));
  gf_rect row  = gf_layout_next_rect(ctx, h);
  gf_rect pill = {row.x, row.y, bw, h};
  gf_draw_rounded_rect(&ctx->base_draw, pill, h * 0.5f, bg);
  gf_draw_text_center(ctx, &ctx->base_draw, pill, text, fg);
  gf_layout_advance(ctx, row);
}

void gf_progress_bar(gf_context* ctx, float fraction, const char* label)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed) {
    return;
  }
  float   f   = gf_clampf(fraction, 0.0f, 1.0f);
  float   h   = gf_dp(ctx, 20.0f);
  float   rad = gf_dp(ctx, 6.0f);
  gf_rect r   = gf_layout_next_rect(ctx, h);
  gf_draw_rounded_rect(&ctx->base_draw, r, rad, ctx->theme.control_bg);
  if (f > 0.01f) {
    gf_rect fill = {r.x, r.y, gf_maxf(rad * 2.0f, r.w * f), r.h};
    if (fill.w > r.w) {
      fill.w = r.w;
    }
    gf_draw_rounded_rect(&ctx->base_draw, fill, rad, ctx->theme.accent);
  }
  gf_draw_rounded_rect_outline(&ctx->base_draw, r, rad, gf_dp(ctx, 1.0f), ctx->theme.separator);
  if (label && label[0] != '\0') {
    gf_draw_text_center(ctx, &ctx->base_draw, r, label, f > 0.52f ? ctx->theme.accent_text : ctx->theme.text);
  }
  gf_layout_advance(ctx, r);
}

/* ---- Buttons & Selectables ---- */

static bool gf_button_impl(gf_context* ctx, const char* label, float height_dp)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "btn");
  gf_rect  r       = gf_layout_next_rect(ctx, gf_dp(ctx, height_dp));
  bool     hov     = false;
  bool     held    = false;
  bool     clicked = gf_widget_button_behavior(ctx, id, r, &hov, &held);

  float    hov_a   = gf_anim_step(ctx, gf_hash_u32(0xB701u, id), hov ? 1.0f : 0.0f, 18.0f);
  float    hld_a   = gf_anim_step(ctx, gf_hash_u32(0xB702u, id), held ? 1.0f : 0.0f, 24.0f);
  gf_color bg =
    gf_color_lerp(gf_color_lerp(ctx->theme.control_bg, ctx->theme.control_hover, hov_a), ctx->theme.accent, hld_a);
  gf_color fg  = gf_color_lerp(ctx->theme.text, ctx->theme.accent_text, hld_a);
  float    rad = gf_dp(ctx, ctx->theme.rounding_dp);
  gf_draw_rounded_rect(&ctx->base_draw, r, rad, bg);
  gf_draw_rounded_rect_outline(
    &ctx->base_draw, r, rad, gf_dp(ctx, ctx->theme.border_width_dp), hov ? ctx->theme.accent : ctx->theme.separator
  );
  if (label) {
    gf_draw_text_center(ctx, &ctx->base_draw, r, label, fg);
  }
  gf_layout_advance(ctx, r);
  return clicked;
}

bool gf_button(gf_context* ctx, const char* label)
{
  return gf_button_impl(ctx, label, ctx ? ctx->theme.control_height_dp : 36.0f);
}

bool gf_button_small(gf_context* ctx, const char* label)
{
  return gf_button_impl(ctx, label, ctx ? ctx->theme.small_height_dp : 28.0f);
}

bool gf_selectable(gf_context* ctx, const char* label, bool selected)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "sel");
  gf_rect  r       = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.small_height_dp + 4.0f));
  bool     hov     = false;
  bool     held    = false;
  bool     clicked = gf_widget_button_behavior(ctx, id, r, &hov, &held);
  if (selected || hov || held) {
    gf_color bg = selected ? ctx->theme.accent : (held ? ctx->theme.control_active : ctx->theme.control_hover);
    gf_draw_rounded_rect(&ctx->base_draw, r, gf_dp(ctx, 5.0f), bg);
  }
  if (label) {
    gf_draw_text_vcenter(
      ctx, &ctx->base_draw, r, r.x + gf_dp(ctx, 10.0f), label, gf_cstr_len(label),
      selected ? ctx->theme.accent_text : ctx->theme.text
    );
  }
  gf_layout_advance(ctx, r);
  return clicked;
}

/* ---- Boolean Controls ---- */

bool gf_toggle(gf_context* ctx, const char* label, bool* value)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !value) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "toggle");
  gf_rect  r       = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.control_height_dp));
  bool     hov     = false;
  bool     held    = false;
  bool     changed = gf_widget_button_behavior(ctx, id, r, &hov, &held);
  if (changed) {
    *value = !(*value);
  }

  /* Frame-rate-independent smooth slide + color cross-fade. */
  float    anim    = gf_anim_step(ctx, id, *value ? 1.0f : 0.0f, 16.0f);
  float    sw_w    = floorf(gf_dp(ctx, 44.0f) + 0.5f);
  float    sw_h    = floorf(gf_dp(ctx, 24.0f) + 0.5f);
  gf_rect  sw      = {floorf(r.x + r.w - sw_w + 0.5f), floorf(r.y + (r.h - sw_h) * 0.5f + 0.5f), sw_w, sw_h};
  gf_color off_bg  = hov ? ctx->theme.control_hover : ctx->theme.control_bg;
  gf_color on_bg   = hov ? ctx->theme.accent_hover : ctx->theme.accent;
  gf_color trk_col = gf_color_lerp(off_bg, on_bg, anim);
  gf_color knb_col = gf_color_lerp(ctx->theme.text, ctx->theme.accent_text, anim);

  if (label) {
    gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, label, gf_cstr_len(label), ctx->theme.text);
  }
  gf_draw_rounded_rect(&ctx->base_draw, sw, sw_h * 0.5f, trk_col);
  if (anim < 0.99f) {
    uint8_t  ba = (uint8_t) ((float) gf_color_a(ctx->theme.separator) * (1.0f - anim));
    gf_color bc = gf_color_with_alpha(ctx->theme.separator, ba);
    gf_draw_rounded_rect_outline(&ctx->base_draw, sw, sw_h * 0.5f, gf_dp(ctx, 1.0f), bc);
  }
  float   knob_r = sw_h * 0.5f - gf_dp(ctx, 3.5f);
  float   kx_off = sw.x + sw_h * 0.5f;
  float   kx_on  = sw.x + sw.w - sw_h * 0.5f;
  gf_vec2 kc     = {kx_off + (kx_on - kx_off) * anim, sw.y + sw_h * 0.5f};
  gf_draw_circle(&ctx->base_draw, kc, knob_r, knb_col);
  gf_layout_advance(ctx, r);
  return changed;
}

bool gf_checkbox(gf_context* ctx, const char* label, bool* value)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !value) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "check");
  gf_rect  r       = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.small_height_dp + 4.0f));
  bool     hov     = false;
  bool     held    = false;
  bool     changed = gf_widget_button_behavior(ctx, id, r, &hov, &held);
  if (changed) {
    *value = !(*value);
  }

  float    anim   = gf_anim_step(ctx, id, *value ? 1.0f : 0.0f, 18.0f);
  float    bs     = gf_dp(ctx, 20.0f);
  gf_rect  box    = {r.x, floorf(r.y + (r.h - bs) * 0.5f + 0.5f), bs, bs};
  gf_color off_bg = hov ? ctx->theme.control_hover : ctx->theme.control_bg;
  gf_color on_bg  = hov ? ctx->theme.accent_hover : ctx->theme.accent;
  gf_draw_rounded_rect(&ctx->base_draw, box, gf_dp(ctx, 4.0f), gf_color_lerp(off_bg, on_bg, anim));
  if (anim < 0.99f) {
    uint8_t ba = (uint8_t) ((float) gf_color_a(ctx->theme.separator) * (1.0f - anim));
    gf_draw_rounded_rect_outline(
      &ctx->base_draw, box, gf_dp(ctx, 4.0f), gf_dp(ctx, 1.0f), gf_color_with_alpha(ctx->theme.separator, ba)
    );
  }
  if (anim > 0.02f) {
    uint8_t  ca = (uint8_t) ((float) gf_color_a(ctx->theme.accent_text) * anim);
    gf_color cc = gf_color_with_alpha(ctx->theme.accent_text, ca);
    gf_vec2  p0 = {box.x + bs * 0.22f, box.y + bs * 0.52f};
    gf_vec2  p1 = {box.x + bs * 0.42f, box.y + bs * 0.74f};
    gf_vec2  p2 = {box.x + bs * 0.80f, box.y + bs * 0.28f};
    gf_draw_line(&ctx->base_draw, p0, p1, gf_dp(ctx, 2.2f), cc);
    gf_draw_line(&ctx->base_draw, p1, p2, gf_dp(ctx, 2.2f), cc);
  }
  if (label) {
    gf_draw_text_vcenter(
      ctx, &ctx->base_draw, r, box.x + bs + gf_dp(ctx, 10.0f), label, gf_cstr_len(label), ctx->theme.text
    );
  }
  gf_layout_advance(ctx, r);
  return changed;
}

bool gf_radio(gf_context* ctx, const char* label, int* current, int value)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !current) {
    return false;
  }
  gf_push_id(ctx, (uint32_t) value);
  uint32_t id = gf_id_from_str(ctx, label ? label : "radio");
  gf_pop_id(ctx);
  gf_rect r       = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.small_height_dp + 4.0f));
  bool    hov     = false;
  bool    held    = false;
  bool    clicked = gf_widget_button_behavior(ctx, id, r, &hov, &held);
  bool    changed = false;
  if (clicked && *current != value) {
    *current = value;
    changed  = true;
  }

  bool     sel  = (*current == value);
  float    anim = gf_anim_step(ctx, id, sel ? 1.0f : 0.0f, 18.0f);
  float    rad  = gf_dp(ctx, 9.0f);
  gf_vec2  c    = {r.x + rad + gf_dp(ctx, 1.0f), floorf(r.y + r.h * 0.5f + 0.5f)};
  gf_color ring = gf_color_lerp(ctx->theme.separator, ctx->theme.accent, anim);
  gf_draw_circle(&ctx->base_draw, c, rad, hov ? ctx->theme.control_hover : ctx->theme.control_bg);
  gf_draw_circle_outline(&ctx->base_draw, c, rad, gf_dp(ctx, 1.5f), ring);
  if (anim > 0.02f) {
    uint8_t da = (uint8_t) ((float) gf_color_a(ctx->theme.accent) * anim);
    gf_draw_circle(&ctx->base_draw, c, rad * 0.52f * anim, gf_color_with_alpha(ctx->theme.accent, da));
  }
  if (label) {
    gf_draw_text_vcenter(
      ctx, &ctx->base_draw, r, c.x + rad + gf_dp(ctx, 10.0f), label, gf_cstr_len(label), ctx->theme.text
    );
  }
  gf_layout_advance(ctx, r);
  return changed;
}

/* ---- Numeric Controls ---- */

static bool gf_slider_core(gf_context* ctx, uint32_t id, const char* label, const char* val_str, float* norm_t)
{
  float   fpx     = gf_font_px(ctx);
  float   top_h   = fpx * 1.25f;
  float   track_h = gf_dp(ctx, 20.0f);
  gf_rect r       = gf_layout_next_rect(ctx, top_h + track_h + gf_dp(ctx, 2.0f));
  gf_rect tr      = {r.x, r.y + top_h + gf_dp(ctx, 2.0f), r.w, track_h};
  gf_rect hit_r   = {tr.x, tr.y - gf_dp(ctx, 4.0f), tr.w, tr.h + gf_dp(ctx, 8.0f)};

  float knob_r    = gf_dp(ctx, 8.0f);
  float edge_pad  = knob_r + gf_dp(ctx, 1.0f);
  float travel_x  = tr.x + edge_pad;
  float travel_w  = gf_maxf(1.0f, tr.w - edge_pad * 2.0f);

  bool hov        = gf_pointer_hit(ctx, hit_r);
  if (hov) {
    ctx->any_hovered   = true;
    ctx->wants_capture = true;
  }
  if (ctx->ptr_pressed && hov && ctx->active_id == 0u && !ctx->consumed_press) {
    ctx->active_id      = id;
    ctx->consumed_press = true;
  }
  bool changed = false;
  if (ctx->active_id == id && ctx->ptr_down) {
    ctx->wants_capture = true;
    float t            = gf_clampf((ctx->ptr_pos.x - travel_x) / travel_w, 0.0f, 1.0f);
    if (fabsf(t - *norm_t) > 1e-4f) {
      *norm_t = t;
      changed = true;
    }
  }

  gf_rect top_r = {r.x, r.y, r.w, top_h};
  if (label) {
    gf_draw_text_vcenter(ctx, &ctx->base_draw, top_r, top_r.x, label, gf_cstr_len(label), ctx->theme.text);
  }
  if (val_str) {
    size_t vlen = gf_cstr_len(val_str);
    float  vw   = gf_atlas_measure_text(&ctx->atlas, val_str, vlen, fpx, &ctx->arena);
    gf_draw_text_vcenter(ctx, &ctx->base_draw, top_r, top_r.x + top_r.w - vw, val_str, vlen, ctx->theme.accent);
  }

  float   bar_h  = floorf(gf_dp(ctx, 6.0f) + 0.5f);
  float   bar_y  = floorf(tr.y + (tr.h - bar_h) * 0.5f + 0.5f);
  gf_rect bar    = {tr.x + edge_pad - bar_h * 0.5f, bar_y, travel_w + bar_h, bar_h};
  float   norm   = gf_clampf(*norm_t, 0.0f, 1.0f);
  float   knob_x = travel_x + travel_w * norm;
  gf_draw_rounded_rect(&ctx->base_draw, bar, bar_h * 0.5f, ctx->theme.control_bg);
  float fill_w = (norm <= 0.0001f) ? 0.0f : ((knob_x + bar_h * 0.5f) - bar.x);
  if (fill_w > 1.0f) {
    gf_rect fill = {bar.x, bar.y, fill_w, bar_h};
    gf_draw_rounded_rect(&ctx->base_draw, fill, bar_h * 0.5f, ctx->theme.accent);
  }
  gf_vec2 knob = {knob_x, bar_y + bar_h * 0.5f};
  gf_draw_circle(
    &ctx->base_draw, knob, knob_r, (ctx->active_id == id || hov) ? ctx->theme.accent_hover : ctx->theme.accent
  );
  gf_draw_circle(&ctx->base_draw, knob, gf_dp(ctx, 3.0f), ctx->theme.accent_text);
  gf_layout_advance(ctx, r);
  return changed;
}

bool gf_slider_float(gf_context* ctx, const char* label, float* value, float min_v, float max_v)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !value || max_v <= min_v) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "slider_f");
  float    clamped = gf_clampf(*value, min_v, max_v);
  float    t       = (clamped - min_v) / (max_v - min_v);
  char     vbuf[32];
  gf_fmt_f32(clamped, 2, vbuf, sizeof(vbuf));
  bool changed = gf_slider_core(ctx, id, label, vbuf, &t);
  if (changed) {
    *value = min_v + t * (max_v - min_v);
  }
  return changed;
}

bool gf_slider_int(gf_context* ctx, const char* label, int* value, int min_v, int max_v)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !value || max_v <= min_v) {
    return false;
  }
  uint32_t id      = gf_id_from_str(ctx, label ? label : "slider_i");
  int      clamped = gf_clampi(*value, min_v, max_v);
  float    t       = (float) (clamped - min_v) / (float) (max_v - min_v);
  char     vbuf[32];
  gf_fmt_i32((int32_t) clamped, vbuf, sizeof(vbuf));
  bool moved = gf_slider_core(ctx, id, label, vbuf, &t);
  if (moved) {
    int nv = min_v + (int) (t * (float) (max_v - min_v) + 0.5f);
    nv     = gf_clampi(nv, min_v, max_v);
    if (nv != *value) {
      *value = nv;
      return true;
    }
  }
  return false;
}

bool gf_stepper_int(gf_context* ctx, const char* label, int* value, int step, int min_v, int max_v)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !value) {
    return false;
  }
  if (step <= 0) {
    step = 1;
  }
  gf_rect r       = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.small_height_dp + 4.0f));
  float   btn_w   = r.h;
  float   val_w   = gf_dp(ctx, 48.0f);
  gf_rect plus_r  = {r.x + r.w - btn_w, r.y, btn_w, r.h};
  gf_rect val_r   = {plus_r.x - val_w, r.y, val_w, r.h};
  gf_rect minus_r = {val_r.x - btn_w, r.y, btn_w, r.h};

  if (label) {
    gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, label, gf_cstr_len(label), ctx->theme.text);
  }
  gf_push_id_str(ctx, label ? label : "step");
  bool hov_m = false, held_m = false, hov_p = false, held_p = false;
  bool dec = gf_widget_button_behavior(ctx, gf_id_from_str(ctx, "-"), minus_r, &hov_m, &held_m);
  bool inc = gf_widget_button_behavior(ctx, gf_id_from_str(ctx, "+"), plus_r, &hov_p, &held_p);
  gf_pop_id(ctx);

  bool changed = false;
  if (dec) {
    int nv = gf_clampi(*value - step, min_v, max_v);
    if (nv != *value) {
      *value  = nv;
      changed = true;
    }
  }
  if (inc) {
    int nv = gf_clampi(*value + step, min_v, max_v);
    if (nv != *value) {
      *value  = nv;
      changed = true;
    }
  }

  float rad = gf_dp(ctx, 6.0f);
  gf_draw_rounded_rect(
    &ctx->base_draw, minus_r, rad,
    held_m ? ctx->theme.accent : (hov_m ? ctx->theme.control_hover : ctx->theme.control_bg)
  );
  gf_draw_text_center(ctx, &ctx->base_draw, minus_r, "-", held_m ? ctx->theme.accent_text : ctx->theme.text);
  gf_draw_rounded_rect(
    &ctx->base_draw, plus_r, rad,
    held_p ? ctx->theme.accent : (hov_p ? ctx->theme.control_hover : ctx->theme.control_bg)
  );
  gf_draw_text_center(ctx, &ctx->base_draw, plus_r, "+", held_p ? ctx->theme.accent_text : ctx->theme.text);

  char vbuf[24];
  gf_fmt_i32((int32_t) *value, vbuf, sizeof(vbuf));
  gf_draw_text_center(ctx, &ctx->base_draw, val_r, vbuf, ctx->theme.accent);
  gf_layout_advance(ctx, r);
  return changed;
}

/* ---- Deferred Popups: Combo & Color Picker ---- */

bool gf_combo(gf_context* ctx, const char* label, const char* const* items, int count, int* selected_index)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !items || count <= 0 || !selected_index) {
    return false;
  }
  uint32_t id    = gf_id_from_str(ctx, label ? label : "combo");
  float    fpx   = gf_font_px(ctx);
  float    lbl_h = (label && label[0] != '\0') ? (fpx * 1.25f) : 0.0f;
  float    box_h = gf_dp(ctx, ctx->theme.control_height_dp);
  gf_rect  r     = gf_layout_next_rect(ctx, lbl_h + box_h);
  gf_rect  box   = {r.x, r.y + lbl_h, r.w, box_h};

  if (lbl_h > 0.0f) {
    gf_rect lr = {r.x, r.y, r.w, lbl_h};
    gf_draw_text_vcenter(ctx, &ctx->base_draw, lr, lr.x, label, gf_cstr_len(label), ctx->theme.text);
  }

  bool is_open = (ctx->open_popup_id == id && ctx->open_popup_kind == GF_POPUP_COMBO);
  bool hov     = false;
  bool held    = false;
  if (gf_widget_button_behavior(ctx, id, box, &hov, &held)) {
    if (is_open) {
      ctx->open_popup_id   = 0u;
      ctx->open_popup_kind = GF_POPUP_NONE;
      is_open              = false;
    }
    else {
      ctx->open_popup_id        = id;
      ctx->open_popup_kind      = GF_POPUP_COMBO;
      ctx->open_popup_anchor    = box;
      ctx->popup_clicked_inside = true;
      is_open                   = true;
    }
  }

  int   sel = gf_clampi(*selected_index, 0, count - 1);
  float rad = gf_dp(ctx, ctx->theme.rounding_dp);
  gf_draw_rounded_rect(&ctx->base_draw, box, rad, hov ? ctx->theme.control_hover : ctx->theme.control_bg);
  gf_draw_rounded_rect_outline(
    &ctx->base_draw, box, rad, gf_dp(ctx, 1.0f), is_open ? ctx->theme.accent : ctx->theme.separator
  );
  if (items[sel]) {
    gf_draw_text_vcenter(
      ctx, &ctx->base_draw, box, box.x + gf_dp(ctx, 10.0f), items[sel], gf_cstr_len(items[sel]), ctx->theme.text
    );
  }
  gf_vec2 cc = {box.x + box.w - gf_dp(ctx, 16.0f), box.y + box.h * 0.5f};
  gf_draw_chevron(&ctx->base_draw, cc, gf_dp(ctx, 9.0f), !is_open, ctx->theme.accent);

  bool     changed  = false;
  uint32_t pop_anim = gf_hash_u32(0xC0B0u, id);
  if (is_open) {
    float   pa     = gf_anim_step_from(ctx, pop_anim, 0.0f, 1.0f, 20.0f);
    float   item_h = gf_dp(ctx, ctx->theme.small_height_dp + 6.0f);
    float   pop_h  = item_h * (float) count + gf_dp(ctx, 8.0f);
    float   pop_y  = box.y + box.h + gf_dp(ctx, 4.0f);
    gf_rect sa     = gf_safe_area(ctx);
    if (pop_y + pop_h > sa.y + sa.h) {
      pop_y = gf_maxf(sa.y, box.y - pop_h - gf_dp(ctx, 4.0f));
    }
    gf_rect pop_r          = {box.x, pop_y, box.w, pop_h};
    ctx->open_popup_rect   = pop_r;
    ctx->open_popup_anchor = box;

    gf_draw_soft_shadow(ctx, &ctx->fg_draw, pop_r, rad, 7.0f * pa);
    gf_draw_rounded_rect(
      &ctx->fg_draw, pop_r, rad,
      gf_color_with_alpha(ctx->theme.popup_bg, (uint8_t) ((float) gf_color_a(ctx->theme.popup_bg) * pa))
    );
    gf_draw_rounded_rect_outline(
      &ctx->fg_draw, pop_r, rad, gf_dp(ctx, 1.0f),
      gf_color_with_alpha(ctx->theme.accent, (uint8_t) ((float) gf_color_a(ctx->theme.accent) * pa))
    );

    for (int i = 0; i < count; ++i) {
      gf_rect ir = {
        pop_r.x + gf_dp(ctx, 4.0f), pop_r.y + gf_dp(ctx, 4.0f) + (float) i * item_h, pop_r.w - gf_dp(ctx, 8.0f), item_h
      };
      bool ihov = gf_rect_contains(ir, ctx->ptr_pos.x, ctx->ptr_pos.y);
      if (ihov) {
        ctx->any_hovered   = true;
        ctx->wants_capture = true;
      }
      if (i == sel || ihov) {
        gf_draw_rounded_rect(
          &ctx->fg_draw, ir, gf_dp(ctx, 5.0f), (i == sel) ? ctx->theme.accent : ctx->theme.control_hover
        );
      }
      if (items[i]) {
        gf_draw_text_vcenter(
          ctx, &ctx->fg_draw, ir, ir.x + gf_dp(ctx, 8.0f), items[i], gf_cstr_len(items[i]),
          (i == sel) ? ctx->theme.accent_text : ctx->theme.text
        );
      }
      if (ihov && ctx->ptr_pressed) {
        ctx->popup_clicked_inside = true;
        ctx->consumed_press       = true;
      }
      if (ihov && ctx->ptr_released) {
        if (*selected_index != i) {
          *selected_index = i;
          changed         = true;
        }
        ctx->popup_wants_close = true;
      }
    }
  }
  else {
    gf_anim_reset(ctx, pop_anim);
  }
  gf_layout_advance(ctx, r);
  return changed;
}

bool gf_color_edit(gf_context* ctx, const char* label, gf_color* color)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !color) {
    return false;
  }
  uint32_t id   = gf_id_from_str(ctx, label ? label : "color");
  gf_rect  r    = gf_layout_next_rect(ctx, gf_dp(ctx, ctx->theme.small_height_dp + 6.0f));
  float    sw_w = gf_dp(ctx, 46.0f);
  float    sw_h = gf_dp(ctx, 24.0f);
  gf_rect  sw   = {r.x + r.w - sw_w, r.y + (r.h - sw_h) * 0.5f, sw_w, sw_h};

  if (label) {
    gf_draw_text_vcenter(ctx, &ctx->base_draw, r, r.x, label, gf_cstr_len(label), ctx->theme.text);
  }
  bool is_open = (ctx->open_popup_id == id && ctx->open_popup_kind == GF_POPUP_COLOR);
  bool hov     = false;
  bool held    = false;
  if (gf_widget_button_behavior(ctx, id, sw, &hov, &held)) {
    if (is_open) {
      ctx->open_popup_id   = 0u;
      ctx->open_popup_kind = GF_POPUP_NONE;
      is_open              = false;
    }
    else {
      ctx->open_popup_id        = id;
      ctx->open_popup_kind      = GF_POPUP_COLOR;
      ctx->open_popup_anchor    = sw;
      ctx->popup_clicked_inside = true;
      is_open                   = true;
    }
  }
  gf_draw_rounded_rect(&ctx->base_draw, sw, gf_dp(ctx, 5.0f), *color);
  gf_draw_rounded_rect_outline(
    &ctx->base_draw, sw, gf_dp(ctx, 5.0f), gf_dp(ctx, 1.5f), (is_open || hov) ? ctx->theme.accent : ctx->theme.separator
  );

  bool changed = false;
  if (is_open) {
    float   pad   = gf_dp(ctx, 10.0f);
    float   pop_w = gf_dp(ctx, 210.0f);
    float   ch_h  = gf_dp(ctx, 28.0f);
    float   pop_h = pad * 2.0f + gf_dp(ctx, 26.0f) + ch_h * 4.0f;
    gf_rect sa    = gf_safe_area(ctx);
    float   px    = gf_clampf(sw.x + sw.w - pop_w, sa.x, sa.x + gf_maxf(0.0f, sa.w - pop_w));
    float   py    = sw.y + sw.h + gf_dp(ctx, 4.0f);
    if (py + pop_h > sa.y + sa.h) {
      py = gf_maxf(sa.y, sw.y - pop_h - gf_dp(ctx, 4.0f));
    }
    gf_rect pop_r          = {px, py, pop_w, pop_h};
    ctx->open_popup_rect   = pop_r;
    ctx->open_popup_anchor = sw;

    float    rad           = gf_dp(ctx, 8.0f);
    uint32_t pop_anim      = gf_hash_u32(0xC010u, id);
    float    pa            = gf_anim_step_from(ctx, pop_anim, 0.0f, 1.0f, 20.0f);
    gf_draw_soft_shadow(ctx, &ctx->fg_draw, pop_r, rad, 7.0f * pa);
    gf_draw_rounded_rect(
      &ctx->fg_draw, pop_r, rad,
      gf_color_with_alpha(ctx->theme.popup_bg, (uint8_t) ((float) gf_color_a(ctx->theme.popup_bg) * pa))
    );
    gf_draw_rounded_rect_outline(
      &ctx->fg_draw, pop_r, rad, gf_dp(ctx, 1.0f),
      gf_color_with_alpha(ctx->theme.accent, (uint8_t) ((float) gf_color_a(ctx->theme.accent) * pa))
    );

    gf_rect prev_r = {pop_r.x + pad, pop_r.y + pad, pop_r.w - pad * 2.0f, gf_dp(ctx, 20.0f)};
    gf_draw_rounded_rect(&ctx->fg_draw, prev_r, gf_dp(ctx, 4.0f), *color);

    uint8_t     comps[4]  = {gf_color_r(*color), gf_color_g(*color), gf_color_b(*color), gf_color_a(*color)};
    const char* ch_lbl[4] = {"R", "G", "B", "A"};
    gf_color    ch_col[4] = {
      gf_rgba(235, 86, 86, 255), gf_rgba(86, 204, 128, 255), gf_rgba(86, 160, 240, 255), ctx->theme.accent
    };

    for (int i = 0; i < 4; ++i) {
      uint32_t cid = gf_hash_u32((uint32_t) (i + 1), id);
      gf_rect  cr  = {
        pop_r.x + pad, prev_r.y + prev_r.h + gf_dp(ctx, 6.0f) + (float) i * ch_h, pop_r.w - pad * 2.0f, ch_h
      };
      gf_rect tr = {
        cr.x + gf_dp(ctx, 18.0f), cr.y + (cr.h - gf_dp(ctx, 8.0f)) * 0.5f, cr.w - gf_dp(ctx, 52.0f), gf_dp(ctx, 8.0f)
      };
      gf_rect hr   = {tr.x, cr.y, tr.w, cr.h};
      bool    chov = gf_rect_contains(hr, ctx->ptr_pos.x, ctx->ptr_pos.y);
      if (chov && ctx->ptr_pressed) {
        ctx->active_id            = cid;
        ctx->popup_clicked_inside = true;
        ctx->consumed_press       = true;
      }
      if (ctx->active_id == cid && ctx->ptr_down) {
        ctx->wants_capture        = true;
        ctx->popup_clicked_inside = true;
        float   t                 = gf_clampf((ctx->ptr_pos.x - tr.x) / gf_maxf(1.0f, tr.w), 0.0f, 1.0f);
        uint8_t nv                = (uint8_t) (t * 255.0f + 0.5f);
        if (nv != comps[i]) {
          comps[i] = nv;
          changed  = true;
        }
      }
      gf_draw_text_vcenter(ctx, &ctx->fg_draw, cr, cr.x, ch_lbl[i], 1, ctx->theme.text_muted);
      gf_draw_rounded_rect(&ctx->fg_draw, tr, tr.h * 0.5f, ctx->theme.control_bg);
      float fw = tr.w * ((float) comps[i] / 255.0f);
      if (fw > 1.0f) {
        gf_rect fill = {tr.x, tr.y, fw, tr.h};
        gf_draw_rounded_rect(&ctx->fg_draw, fill, tr.h * 0.5f, ch_col[i]);
      }
      char vbuf[16];
      gf_fmt_i32((int32_t) comps[i], vbuf, sizeof(vbuf));
      gf_draw_text_vcenter(
        ctx, &ctx->fg_draw, cr, tr.x + tr.w + gf_dp(ctx, 6.0f), vbuf, gf_cstr_len(vbuf), ctx->theme.text
      );
    }
    if (changed) {
      *color = gf_rgba(comps[0], comps[1], comps[2], comps[3]);
    }
  }
  else {
    gf_anim_reset(ctx, gf_hash_u32(0xC010u, id));
  }
  gf_layout_advance(ctx, r);
  return changed;
}

/* ---- Soft-Keyboard-Ready Text Input ---- */

bool gf_input_text(gf_context* ctx, const char* label, char* buf, size_t buf_cap)
{
  if (!ctx || !ctx->in_panel || ctx->panel_collapsed || !buf || buf_cap < 2) {
    return false;
  }
  uint32_t id    = gf_id_from_str(ctx, label ? label : "input");
  float    fpx   = gf_font_px(ctx);
  float    lbl_h = (label && label[0] != '\0') ? (fpx * 1.25f) : 0.0f;
  float    box_h = gf_dp(ctx, ctx->theme.control_height_dp);
  gf_rect  r     = gf_layout_next_rect(ctx, lbl_h + box_h);
  gf_rect  box   = {r.x, r.y + lbl_h, r.w, box_h};

  if (lbl_h > 0.0f) {
    gf_rect lr = {r.x, r.y, r.w, lbl_h};
    gf_draw_text_vcenter(ctx, &ctx->base_draw, lr, lr.x, label, gf_cstr_len(label), ctx->theme.text);
  }
  bool hov  = false;
  bool held = false;
  if (gf_widget_button_behavior(ctx, id, box, &hov, &held)) {
    ctx->focus_id       = id;
    ctx->wants_keyboard = true;
  }
  bool focused = (ctx->focus_id == id);
  if (focused) {
    ctx->wants_keyboard = true;
  }

  bool   changed = false;
  size_t len     = gf_cstr_len(buf);
  if (focused) {
    for (int i = 0; i < ctx->char_count; ++i) {
      char   enc[4];
      size_t n = gf_utf8_encode(ctx->char_queue[i], enc, sizeof(enc));
      if (n > 0 && len + n + 1 <= buf_cap) {
        memcpy(buf + len, enc, n);
        len += n;
        buf[len] = '\0';
        changed  = true;
      }
    }
    for (int i = 0; i < ctx->key_count; ++i) {
      if (ctx->key_queue[i] == GF_KEY_BACKSPACE && len > 0) {
        len      = gf_utf8_prev(buf, len);
        buf[len] = '\0';
        changed  = true;
      }
      else if (ctx->key_queue[i] == GF_KEY_ENTER) {
        ctx->focus_id       = 0u;
        ctx->wants_keyboard = false;
      }
    }
  }

  float rad = gf_dp(ctx, ctx->theme.rounding_dp);
  gf_draw_rounded_rect(&ctx->base_draw, box, rad, ctx->theme.control_bg);
  gf_draw_rounded_rect_outline(
    &ctx->base_draw, box, rad, gf_dp(ctx, 1.2f),
    focused ? ctx->theme.accent : (hov ? ctx->theme.control_active : ctx->theme.separator)
  );

  gf_draw_push_clip(&ctx->base_draw, box);
  float tx = box.x + gf_dp(ctx, 10.0f);
  gf_draw_text_vcenter(ctx, &ctx->base_draw, box, tx, buf, len, ctx->theme.text);
  if (focused) {
    float   tw    = gf_atlas_measure_text(&ctx->atlas, buf, len, fpx, &ctx->arena);
    gf_rect caret = {tx + tw + gf_dp(ctx, 2.0f), box.y + gf_dp(ctx, 7.0f), gf_dp(ctx, 1.5f), box.h - gf_dp(ctx, 14.0f)};
    gf_draw_rect(&ctx->base_draw, caret, ctx->theme.accent);
  }
  gf_draw_pop_clip(&ctx->base_draw);

  gf_layout_advance(ctx, r);
  return changed;
}

/* ---- Toast Notifications ---- */

void gf_toast_push(gf_context* ctx, const char* text, float duration_sec)
{
  if (!ctx || !text || text[0] == '\0') {
    return;
  }
  float dur  = duration_sec > 0.2f ? duration_sec : 2.5f;
  int   slot = -1;
  for (int i = 0; i < GF_MAX_TOASTS; ++i) {
    if (ctx->toasts[i].remaining <= 0.0f) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    for (int i = 0; i < GF_MAX_TOASTS - 1; ++i) {
      ctx->toasts[i] = ctx->toasts[i + 1];
    }
    slot = GF_MAX_TOASTS - 1;
  }
  gf_cstr_copy(ctx->toasts[slot].text, sizeof(ctx->toasts[slot].text), text);
  ctx->toasts[slot].duration  = dur;
  ctx->toasts[slot].remaining = dur;
}

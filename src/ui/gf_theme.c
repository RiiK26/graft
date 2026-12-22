/*
 * gf_theme.c — built-in dark and light themes styled from the graft logo palette.
 *
 * Usage:
 *   gf_init() selects gf_theme_dark() by default. Switch at runtime with:
 *     gf_theme t = gf_theme_light();
 *     gf_set_theme(ctx, &t);
 *   Both themes use #12302B forest green, #F5B53F golden amber (#C9820E on light
 *   surfaces for contrast), and #FFFFFF white. Customize any field before passing.
 */

#include "gf_internal.h"

gf_theme gf_theme_dark(void)
{
  gf_theme t;
  t.panel_bg          = gf_rgba(12, 28, 25, 232);
  t.panel_header_bg   = gf_rgba(18, 48, 43, 248); /* #12302B */
  t.panel_border      = gf_rgba(52, 98, 89, 210);
  t.group_bg          = gf_rgba(20, 44, 39, 175);
  t.popup_bg          = gf_rgba(15, 36, 32, 250);
  t.shadow            = gf_rgba(0, 0, 0, 120);

  t.control_bg        = gf_rgba(26, 58, 52, 230);
  t.control_hover     = gf_rgba(36, 74, 67, 240);
  t.control_active    = gf_rgba(48, 96, 86, 255);
  t.accent            = gf_rgb_hex(0xF5B53Fu, 255); /* #F5B53F */
  t.accent_hover      = gf_rgb_hex(0xFFCB66u, 255);
  t.accent_text       = gf_rgb_hex(0x12302Bu, 255);

  t.text              = gf_rgb_hex(0xFFFFFFu, 255);
  t.text_muted        = gf_rgba(176, 204, 198, 225);
  t.separator         = gf_rgba(58, 102, 94, 160);
  t.scrollbar         = gf_rgba(245, 181, 63, 155);
  t.toast_bg          = gf_rgba(18, 48, 43, 244);
  t.bubble_bg         = gf_rgba(18, 48, 43, 246);

  t.font_size_sp      = 13.0f;
  t.header_height_dp  = 42.0f;
  t.control_height_dp = 36.0f;
  t.small_height_dp   = 28.0f;
  t.pad_dp            = 12.0f;
  t.item_spacing_dp   = 8.0f;
  t.rounding_dp       = 8.0f;
  t.border_width_dp   = 1.0f;
  return t;
}

gf_theme gf_theme_light(void)
{
  gf_theme t;
  t.panel_bg          = gf_rgba(245, 248, 247, 242);
  t.panel_header_bg   = gf_rgba(227, 236, 233, 252);
  t.panel_border      = gf_rgba(18, 48, 43, 62);
  t.group_bg          = gf_rgba(255, 255, 255, 190);
  t.popup_bg          = gf_rgba(252, 253, 252, 252);
  t.shadow            = gf_rgba(10, 26, 23, 72);

  t.control_bg        = gf_rgba(222, 232, 229, 235);
  t.control_hover     = gf_rgba(206, 220, 216, 245);
  t.control_active    = gf_rgba(184, 204, 198, 255);
  t.accent            = gf_rgb_hex(0xC9820Eu, 255);
  t.accent_hover      = gf_rgb_hex(0xE09C24u, 255);
  t.accent_text       = gf_rgb_hex(0xFFFFFFu, 255);

  t.text              = gf_rgb_hex(0x12302Bu, 255);
  t.text_muted        = gf_rgba(62, 96, 89, 220);
  t.separator         = gf_rgba(18, 48, 43, 46);
  t.scrollbar         = gf_rgba(18, 48, 43, 120);
  t.toast_bg          = gf_rgba(18, 48, 43, 240);
  t.bubble_bg         = gf_rgba(18, 48, 43, 246);

  t.font_size_sp      = 13.0f;
  t.header_height_dp  = 42.0f;
  t.control_height_dp = 36.0f;
  t.small_height_dp   = 28.0f;
  t.pad_dp            = 12.0f;
  t.item_spacing_dp   = 8.0f;
  t.rounding_dp       = 8.0f;
  t.border_width_dp   = 1.0f;
  return t;
}

void gf_set_theme(gf_context* ctx, const gf_theme* theme)
{
  if (!ctx || !theme) {
    return;
  }
  ctx->theme = *theme;
}

const gf_theme* gf_get_theme(const gf_context* ctx) { return ctx ? &ctx->theme : NULL; }

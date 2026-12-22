/*
 * gf_ttf.h — zero-copy, from-scratch TrueType (.ttf) parser and AA glyph rasterizer.
 *
 * Usage:
 *   gf_ttf_font font;
 *   if (gf_ttf_init(&font, ttf_bytes, ttf_len) == GF_OK) {
 *     float scale = gf_ttf_scale_for_pixel_height(&font, 16.0f);
 *     uint32_t gid = gf_ttf_find_glyph(&font, 'A');
 *     gf_ttf_bitmap bmp;
 *     gf_ttf_rasterize_glyph(&font, gid, scale, &scratch_arena, &bmp);
 *   }
 *
 * Note: Caller keeps ttf_bytes alive. Supports SFNT TrueType outlines (simple and
 * compound up to depth 4), cmap format 4/12, and optional kern format 0. CFF/OTF
 * ('OTTO') fonts return GF_ERR_UNSUPPORTED.
 */

#ifndef GRAFT_TTF_H
#define GRAFT_TTF_H

#include "graft/gf_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gf_ttf_font
{
  const uint8_t* data;
  size_t         size;

  uint32_t tbl_head;
  uint32_t len_head;
  uint32_t tbl_maxp;
  uint32_t len_maxp;
  uint32_t tbl_hhea;
  uint32_t len_hhea;
  uint32_t tbl_hmtx;
  uint32_t len_hmtx;
  uint32_t tbl_loca;
  uint32_t len_loca;
  uint32_t tbl_cmap;
  uint32_t len_cmap;
  uint32_t tbl_glyf;
  uint32_t len_glyf;
  uint32_t tbl_kern;
  uint32_t len_kern;

  uint32_t cmap_subtable;
  uint16_t cmap_format; /* 4 or 12 */

  uint16_t units_per_em;
  int16_t  loca_format; /* 0 = short (u16 * 2), 1 = long (u32) */
  uint16_t glyph_count;
  uint16_t num_hmetrics;
  int16_t  ascent;
  int16_t  descent;
  int16_t  line_gap;
} gf_ttf_font;

typedef struct gf_glyph_metrics
{
  float advance;
  float lsb;
  int   width;
  int   height;
  int   offset_x; /* from pen x to bitmap left */
  int   offset_y; /* from baseline y to bitmap top (negative = above baseline) */
} gf_glyph_metrics;

typedef struct gf_ttf_bitmap
{
  uint8_t* pixels; /* allocated inside caller's scratch arena, 1 byte/px */
  int      stride;
  int      width;
  int      height;
  int      offset_x;
  int      offset_y;
  float    advance;
} gf_ttf_bitmap;

GF_API gf_result gf_ttf_init(gf_ttf_font* out, const uint8_t* data, size_t size);
GF_API float     gf_ttf_scale_for_pixel_height(const gf_ttf_font* font, float px_height);
GF_API void gf_ttf_get_vmetrics(const gf_ttf_font* font, float scale, float* ascent, float* descent, float* line_gap);
GF_API uint32_t gf_ttf_find_glyph(const gf_ttf_font* font, uint32_t codepoint);
GF_API float    gf_ttf_get_kerning(const gf_ttf_font* font, uint32_t g1, uint32_t g2, float scale);
GF_API gf_result
gf_ttf_get_glyph_metrics(const gf_ttf_font* font, uint32_t glyph_id, float scale, gf_glyph_metrics* out);
GF_API gf_result
gf_ttf_rasterize_glyph(const gf_ttf_font* font, uint32_t glyph_id, float scale, gf_arena* scratch, gf_ttf_bitmap* out);

#ifdef __cplusplus
}
#endif

#endif /* GRAFT_TTF_H */

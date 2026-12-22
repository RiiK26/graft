/*
 * gf_atlas.h — single-channel 8-bit alpha shelf atlas and glyph cache.
 *
 * Usage:
 *   gf_atlas atlas;
 *   gf_atlas_init(&atlas, NULL, 512, 512, &arena, 256);
 *   gf_atlas_bind_font(&atlas, &font, 16.0f);
 *   gf_atlas_bake_ascii(&atlas, 16.0f, &scratch_arena);
 *
 * Reserves a 2x2 solid white block at (0,0) (atlas->white_uv) so solid UI shapes
 * and text glyphs share a single texture bind. Track dirty_y0..dirty_y1 when
 * uploading to GPU; gf_gles3_render() handles uploads and clears dirty flags.
 */

#ifndef GRAFT_ATLAS_H
#define GRAFT_ATLAS_H

#include "graft/gf_ttf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gf_atlas_glyph
{
  uint32_t codepoint;
  uint16_t px_size;
  uint16_t used;
  float    u0, v0;
  float    u1, v1;
  float    width;
  float    height;
  float    offset_x;
  float    offset_y;
  float    advance;
} gf_atlas_glyph;

typedef struct gf_atlas
{
  uint8_t*           pixels; /* single-channel 8-bit alpha, caller-owned or arena-allocated */
  int                width;
  int                height;
  int                cursor_x;
  int                cursor_y;
  int                shelf_h;
  bool               dirty;
  int                dirty_y0;
  int                dirty_y1;
  uint32_t           version; /* increments whenever atlas pixel buffer resets/expands */
  gf_vec2            white_uv;
  gf_atlas_glyph*    table;
  uint32_t           table_cap; /* power of 2 */
  uint32_t           table_count;
  const gf_ttf_font* font;
  float              default_px_height;
} gf_atlas;

GF_API gf_result
gf_atlas_init(gf_atlas* atlas, uint8_t* pixels, int width, int height, gf_arena* arena, uint32_t max_glyphs);
GF_API gf_result gf_atlas_bind_font(gf_atlas* atlas, const gf_ttf_font* font, float px_height);
GF_API gf_result gf_atlas_bake_ascii(gf_atlas* atlas, float px_height, gf_arena* scratch);
GF_API gf_result
gf_atlas_get_glyph(gf_atlas* atlas, uint32_t codepoint, float px_height, gf_arena* scratch, gf_atlas_glyph* out);
GF_API void  gf_atlas_clear_dirty(gf_atlas* atlas);
GF_API float gf_atlas_measure_text(gf_atlas* atlas, const char* text, size_t len, float px_height, gf_arena* scratch);

#ifdef __cplusplus
}
#endif

#endif /* GRAFT_ATLAS_H */

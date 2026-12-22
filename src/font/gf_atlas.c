/*
 * gf_atlas.c — R8 single-channel shelf atlas packer and glyph lookup hash table.
 *
 * Usage:
 *   Called via include/graft/gf_atlas.h (or managed inside gf_context). Packs
 *   rasterized glyphs with 1px gutters, reserves a 2x2 white block at (0,0) for
 *   solid UI primitives, and tracks dirty_y0..dirty_y1 for partial GPU uploads.
 */

#include "graft/gf_atlas.h"

#include <math.h>
#include <string.h>

static uint32_t gf_next_pow2(uint32_t x)
{
  if (x <= 16u) {
    return 16u;
  }
  x--;
  x |= x >> 1;
  x |= x >> 2;
  x |= x >> 4;
  x |= x >> 8;
  x |= x >> 16;
  return x + 1u;
}

static uint32_t gf_glyph_hash(uint32_t cp, uint16_t px_size)
{
  uint32_t h = 2166136261u;
  h          = (h ^ cp) * 16777619u;
  h          = (h ^ (uint32_t) px_size) * 16777619u;
  return h;
}

static void gf_mark_dirty(gf_atlas* atlas, int y0, int y1)
{
  if (y0 < 0) {
    y0 = 0;
  }
  if (y1 > atlas->height) {
    y1 = atlas->height;
  }
  if (y1 <= y0) {
    return;
  }
  if (!atlas->dirty) {
    atlas->dirty    = true;
    atlas->dirty_y0 = y0;
    atlas->dirty_y1 = y1;
  }
  else {
    if (y0 < atlas->dirty_y0) {
      atlas->dirty_y0 = y0;
    }
    if (y1 > atlas->dirty_y1) {
      atlas->dirty_y1 = y1;
    }
  }
}

gf_result gf_atlas_init(gf_atlas* atlas, uint8_t* pixels, int width, int height, gf_arena* arena, uint32_t max_glyphs)
{
  if (!atlas || !arena || width < 16 || height < 16) {
    return GF_ERR_INVALID_ARG;
  }
  memset(atlas, 0, sizeof(*atlas));

  size_t pix_size = (size_t) width * (size_t) height;
  if (!pixels) {
    pixels = (uint8_t*) gf_arena_alloc(arena, pix_size, 16);
    if (!pixels) {
      return GF_ERR_OOM;
    }
  }
  memset(pixels, 0, pix_size);

  uint32_t        cap   = gf_next_pow2(max_glyphs == 0 ? 256u : max_glyphs * 2u);
  gf_atlas_glyph* table = (gf_atlas_glyph*) gf_arena_alloc(arena, (size_t) cap * sizeof(gf_atlas_glyph), 8);
  if (!table) {
    return GF_ERR_OOM;
  }
  memset(table, 0, (size_t) cap * sizeof(gf_atlas_glyph));

  atlas->pixels            = pixels;
  atlas->width             = width;
  atlas->height            = height;
  atlas->table             = table;
  atlas->table_cap         = cap;
  atlas->table_count       = 0;

  /* Reserve 2x2 solid white block at (0,0)..(1,1) for untextured solid shapes. */
  atlas->pixels[0]         = 0xFFu;
  atlas->pixels[1]         = 0xFFu;
  atlas->pixels[width]     = 0xFFu;
  atlas->pixels[width + 1] = 0xFFu;
  atlas->white_uv.x        = 1.0f / (float) width;
  atlas->white_uv.y        = 1.0f / (float) height;
  atlas->cursor_x          = 3;
  atlas->cursor_y          = 0;
  atlas->shelf_h           = 2;
  atlas->version           = 1u;
  gf_mark_dirty(atlas, 0, 2);
  return GF_OK;
}

gf_result gf_atlas_bind_font(gf_atlas* atlas, const gf_ttf_font* font, float px_height)
{
  if (!atlas || !font) {
    return GF_ERR_INVALID_ARG;
  }
  atlas->font              = font;
  atlas->default_px_height = px_height > 0.0f ? px_height : 16.0f;
  /* Clear previously cached entries from any prior font while keeping 2x2 white block. */
  memset(atlas->pixels, 0, (size_t) atlas->width * (size_t) atlas->height);
  memset(atlas->table, 0, (size_t) atlas->table_cap * sizeof(gf_atlas_glyph));
  atlas->table_count              = 0;
  atlas->pixels[0]                = 0xFFu;
  atlas->pixels[1]                = 0xFFu;
  atlas->pixels[atlas->width]     = 0xFFu;
  atlas->pixels[atlas->width + 1] = 0xFFu;
  atlas->cursor_x                 = 3;
  atlas->cursor_y                 = 0;
  atlas->shelf_h                  = 2;
  atlas->version++;
  atlas->dirty = false;
  gf_mark_dirty(atlas, 0, atlas->height);
  return GF_OK;
}

void gf_atlas_clear_dirty(gf_atlas* atlas)
{
  if (!atlas) {
    return;
  }
  atlas->dirty    = false;
  atlas->dirty_y0 = 0;
  atlas->dirty_y1 = 0;
}

static bool gf_atlas_lookup(const gf_atlas* atlas, uint32_t cp, uint16_t px_q, gf_atlas_glyph* out)
{
  uint32_t mask = atlas->table_cap - 1u;
  uint32_t idx  = gf_glyph_hash(cp, px_q) & mask;
  for (uint32_t probe = 0; probe < atlas->table_cap; ++probe) {
    const gf_atlas_glyph* e = &atlas->table[idx];
    if (!e->used) {
      return false;
    }
    if (e->codepoint == cp && e->px_size == px_q) {
      if (out) {
        *out = *e;
      }
      return true;
    }
    idx = (idx + 1u) & mask;
  }
  return false;
}

static gf_result gf_atlas_insert(gf_atlas* atlas, const gf_atlas_glyph* entry)
{
  /* Keep load factor <= 0.75 for fast probing. */
  if ((atlas->table_count + 1u) * 4u > atlas->table_cap * 3u) {
    return GF_ERR_LIMIT;
  }
  uint32_t mask = atlas->table_cap - 1u;
  uint32_t idx  = gf_glyph_hash(entry->codepoint, entry->px_size) & mask;
  for (uint32_t probe = 0; probe < atlas->table_cap; ++probe) {
    gf_atlas_glyph* e = &atlas->table[idx];
    if (!e->used) {
      *e      = *entry;
      e->used = 1u;
      atlas->table_count++;
      return GF_OK;
    }
    idx = (idx + 1u) & mask;
  }
  return GF_ERR_LIMIT;
}

gf_result
gf_atlas_get_glyph(gf_atlas* atlas, uint32_t codepoint, float px_height, gf_arena* scratch, gf_atlas_glyph* out)
{
  if (!atlas || !atlas->font || !scratch || !out) {
    return GF_ERR_INVALID_ARG;
  }
  if (px_height <= 0.0f) {
    px_height = atlas->default_px_height > 0.0f ? atlas->default_px_height : 16.0f;
  }
  float qf = floorf(px_height + 0.5f);
  if (qf < 6.0f) {
    qf = 6.0f;
  }
  if (qf > 128.0f) {
    qf = 128.0f;
  }
  uint16_t px_q = (uint16_t) qf;

  if (gf_atlas_lookup(atlas, codepoint, px_q, out)) {
    return GF_OK;
  }

  float    scale     = gf_ttf_scale_for_pixel_height(atlas->font, (float) px_q);
  uint32_t gid       = gf_ttf_find_glyph(atlas->font, codepoint);

  size_t        mark = gf_arena_mark(scratch);
  gf_ttf_bitmap bmp;
  gf_result     r = gf_ttf_rasterize_glyph(atlas->font, gid, scale, scratch, &bmp);
  if (r != GF_OK) {
    gf_arena_restore(scratch, mark);
    return r;
  }

  gf_atlas_glyph entry;
  memset(&entry, 0, sizeof(entry));
  entry.codepoint = codepoint;
  entry.px_size   = px_q;
  entry.advance   = bmp.advance;
  entry.offset_x  = (float) bmp.offset_x;
  entry.offset_y  = (float) bmp.offset_y;

  if (bmp.width > 0 && bmp.height > 0 && bmp.pixels) {
    int pad = 1;
    if (atlas->cursor_x + bmp.width + pad > atlas->width) {
      atlas->cursor_y += atlas->shelf_h + pad;
      atlas->cursor_x = 0;
      atlas->shelf_h  = 0;
    }
    if (atlas->cursor_x + bmp.width + pad > atlas->width || atlas->cursor_y + bmp.height + pad > atlas->height) {
      gf_arena_restore(scratch, mark);
      return GF_ERR_LIMIT;
    }
    int px = atlas->cursor_x;
    int py = atlas->cursor_y;
    for (int row = 0; row < bmp.height; ++row) {
      memcpy(
        atlas->pixels + (size_t) (py + row) * (size_t) atlas->width + (size_t) px,
        bmp.pixels + (size_t) row * (size_t) bmp.stride, (size_t) bmp.width
      );
    }
    entry.u0     = (float) px / (float) atlas->width;
    entry.v0     = (float) py / (float) atlas->height;
    entry.u1     = (float) (px + bmp.width) / (float) atlas->width;
    entry.v1     = (float) (py + bmp.height) / (float) atlas->height;
    entry.width  = (float) bmp.width;
    entry.height = (float) bmp.height;

    atlas->cursor_x += bmp.width + pad;
    if (bmp.height > atlas->shelf_h) {
      atlas->shelf_h = bmp.height;
    }
    gf_mark_dirty(atlas, py, py + bmp.height);
  }

  gf_arena_restore(scratch, mark);
  r = gf_atlas_insert(atlas, &entry);
  if (r != GF_OK) {
    return r;
  }
  *out = entry;
  return GF_OK;
}

gf_result gf_atlas_bake_ascii(gf_atlas* atlas, float px_height, gf_arena* scratch)
{
  if (!atlas || !atlas->font || !scratch) {
    return GF_ERR_INVALID_ARG;
  }
  for (uint32_t cp = 0x20u; cp <= 0x7Eu; ++cp) {
    gf_atlas_glyph g;
    gf_result      r = gf_atlas_get_glyph(atlas, cp, px_height, scratch, &g);
    if (r != GF_OK) {
      return r;
    }
  }
  return GF_OK;
}

float gf_atlas_measure_text(gf_atlas* atlas, const char* text, size_t len, float px_height, gf_arena* scratch)
{
  if (!atlas || !atlas->font || !text || len == 0 || !scratch) {
    return 0.0f;
  }
  if (px_height <= 0.0f) {
    px_height = atlas->default_px_height > 0.0f ? atlas->default_px_height : 16.0f;
  }
  float    scale    = gf_ttf_scale_for_pixel_height(atlas->font, px_height);
  float    width    = 0.0f;
  float    max_w    = 0.0f;
  uint32_t prev_gid = 0;
  bool     has_prev = false;

  const char* p     = text;
  const char* end   = text + len;
  while (p < end) {
    uint32_t c0 = (uint8_t) *p;
    if (c0 == '\n') {
      if (width > max_w) {
        max_w = width;
      }
      width    = 0.0f;
      has_prev = false;
      p++;
      continue;
    }
    if (c0 == '\r') {
      p++;
      continue;
    }
    /* Minimal UTF-8 decode inline to avoid cross-layer dependency on core internal header. */
    uint32_t cp = 0;
    if (c0 < 0x80u) {
      cp = c0;
      p += 1;
    }
    else if ((c0 & 0xE0u) == 0xC0u && p + 1 < end) {
      cp = ((c0 & 0x1Fu) << 6) | ((uint32_t) (uint8_t) p[1] & 0x3Fu);
      p += 2;
    }
    else if ((c0 & 0xF0u) == 0xE0u && p + 2 < end) {
      cp = ((c0 & 0x0Fu) << 12) | (((uint32_t) (uint8_t) p[1] & 0x3Fu) << 6) | ((uint32_t) (uint8_t) p[2] & 0x3Fu);
      p += 3;
    }
    else if ((c0 & 0xF8u) == 0xF0u && p + 3 < end) {
      cp = ((c0 & 0x07u) << 18) | (((uint32_t) (uint8_t) p[1] & 0x3Fu) << 12)
         | (((uint32_t) (uint8_t) p[2] & 0x3Fu) << 6) | ((uint32_t) (uint8_t) p[3] & 0x3Fu);
      p += 4;
    }
    else {
      cp = 0xFFFDu;
      p += 1;
    }

    uint32_t gid = gf_ttf_find_glyph(atlas->font, cp);
    if (has_prev) {
      width += gf_ttf_get_kerning(atlas->font, prev_gid, gid, scale);
    }
    gf_atlas_glyph g;
    if (gf_atlas_get_glyph(atlas, cp, px_height, scratch, &g) == GF_OK) {
      width += g.advance;
    }
    prev_gid = gid;
    has_prev = true;
  }
  return width > max_w ? width : max_w;
}

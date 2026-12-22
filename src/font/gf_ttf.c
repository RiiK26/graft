/*
 * gf_ttf.c — from-scratch TrueType (.ttf) parser and analytic AA glyph rasterizer.
 *
 * Usage:
 *   Called via include/graft/gf_ttf.h (or automatically by gf_set_font()). Reads
 *   big-endian SFNT tables with strict bounds checking and zero unaligned casts,
 *   flattens quadratic Beziers (including implicit midpoints), and rasterizes
 *   exact signed-area winding coverage into the caller's scratch arena.
 */

#include "graft/gf_ttf.h"

#include <math.h>
#include <string.h>

#define GF_TTF_MAX_COMPOUND_DEPTH 4
#define GF_TTF_MAX_FLATTEN_DEPTH  8
#define GF_TTF_FLATTEN_TOL        0.25f
#define GF_TTF_MAX_BITMAP_DIM     256

static uint32_t gf_tag(char a, char b, char c, char d)
{
  return ((uint32_t) (uint8_t) a << 24) | ((uint32_t) (uint8_t) b << 16) | ((uint32_t) (uint8_t) c << 8)
       | (uint32_t) (uint8_t) d;
}

static bool gf_rd_u8(const gf_ttf_font* f, size_t off, uint8_t* out)
{
  if (!f || !f->data || off >= f->size) {
    return false;
  }
  *out = f->data[off];
  return true;
}

static bool gf_rd_u16(const gf_ttf_font* f, size_t off, uint16_t* out)
{
  if (!f || !f->data || off > f->size || f->size - off < 2) {
    return false;
  }
  *out = (uint16_t) (((uint16_t) f->data[off] << 8) | (uint16_t) f->data[off + 1]);
  return true;
}

static bool gf_rd_i16(const gf_ttf_font* f, size_t off, int16_t* out)
{
  uint16_t u = 0;
  if (!gf_rd_u16(f, off, &u)) {
    return false;
  }
  *out = (int16_t) u;
  return true;
}

static bool gf_rd_u32(const gf_ttf_font* f, size_t off, uint32_t* out)
{
  if (!f || !f->data || off > f->size || f->size - off < 4) {
    return false;
  }
  *out = ((uint32_t) f->data[off] << 24) | ((uint32_t) f->data[off + 1] << 16) | ((uint32_t) f->data[off + 2] << 8)
       | (uint32_t) f->data[off + 3];
  return true;
}

static bool gf_range_ok(const gf_ttf_font* f, uint32_t off, uint32_t len)
{
  if ((size_t) off > f->size) {
    return false;
  }
  return (size_t) len <= (f->size - (size_t) off);
}

static gf_result gf_find_cmap_subtable(gf_ttf_font* f)
{
  uint16_t num_enc = 0;
  if (!gf_rd_u16(f, (size_t) f->tbl_cmap + 2, &num_enc)) {
    return GF_ERR_TRUNCATED;
  }
  int      best_rank = 0;
  uint32_t best_off  = 0;
  uint16_t best_fmt  = 0;

  for (uint16_t i = 0; i < num_enc; ++i) {
    size_t   rec     = (size_t) f->tbl_cmap + 4 + (size_t) i * 8;
    uint16_t plat    = 0;
    uint16_t enc     = 0;
    uint32_t sub_rel = 0;
    if (!gf_rd_u16(f, rec, &plat) || !gf_rd_u16(f, rec + 2, &enc) || !gf_rd_u32(f, rec + 4, &sub_rel)) {
      return GF_ERR_TRUNCATED;
    }
    if (sub_rel > f->len_cmap || f->len_cmap - sub_rel < 2) {
      continue;
    }
    uint32_t sub_abs = f->tbl_cmap + sub_rel;
    uint16_t fmt     = 0;
    if (!gf_rd_u16(f, sub_abs, &fmt)) {
      continue;
    }
    int rank = 0;
    if (fmt == 12) {
      if (plat == 3 && enc == 10) {
        rank = 5;
      }
      else if (plat == 0) {
        rank = 4;
      }
    }
    else if (fmt == 4) {
      if (plat == 3 && enc == 1) {
        rank = 3;
      }
      else if (plat == 0) {
        rank = 2;
      }
      else if (plat == 3 && enc == 0) {
        rank = 1;
      }
    }
    if (rank > best_rank) {
      best_rank = rank;
      best_off  = sub_abs;
      best_fmt  = fmt;
    }
  }
  if (best_rank == 0) {
    return GF_ERR_UNSUPPORTED;
  }
  f->cmap_subtable = best_off;
  f->cmap_format   = best_fmt;
  return GF_OK;
}

gf_result gf_ttf_init(gf_ttf_font* out, const uint8_t* data, size_t size)
{
  if (!out || !data || size < 12) {
    return GF_ERR_INVALID_ARG;
  }
  memset(out, 0, sizeof(*out));
  out->data           = data;
  out->size           = size;

  uint32_t sfnt       = 0;
  uint16_t num_tables = 0;
  if (!gf_rd_u32(out, 0, &sfnt) || !gf_rd_u16(out, 4, &num_tables)) {
    return GF_ERR_TRUNCATED;
  }
  /* Reject CFF/OTTO in v0; accept standard TrueType sfnt signatures. */
  if (sfnt != 0x00010000u && sfnt != gf_tag('t', 'r', 'u', 'e')) {
    return GF_ERR_UNSUPPORTED;
  }
  if (num_tables == 0 || num_tables > 256) {
    return GF_ERR_BAD_FORMAT;
  }
  if (12 + (size_t) num_tables * 16 > size) {
    return GF_ERR_TRUNCATED;
  }

  for (uint16_t i = 0; i < num_tables; ++i) {
    size_t   rec = 12 + (size_t) i * 16;
    uint32_t tag = 0;
    uint32_t off = 0;
    uint32_t len = 0;
    if (!gf_rd_u32(out, rec, &tag) || !gf_rd_u32(out, rec + 8, &off) || !gf_rd_u32(out, rec + 12, &len)) {
      return GF_ERR_TRUNCATED;
    }
    if (!gf_range_ok(out, off, len)) {
      return GF_ERR_TRUNCATED;
    }
    if (tag == gf_tag('h', 'e', 'a', 'd')) {
      out->tbl_head = off;
      out->len_head = len;
    }
    else if (tag == gf_tag('m', 'a', 'x', 'p')) {
      out->tbl_maxp = off;
      out->len_maxp = len;
    }
    else if (tag == gf_tag('h', 'h', 'e', 'a')) {
      out->tbl_hhea = off;
      out->len_hhea = len;
    }
    else if (tag == gf_tag('h', 'm', 't', 'x')) {
      out->tbl_hmtx = off;
      out->len_hmtx = len;
    }
    else if (tag == gf_tag('l', 'o', 'c', 'a')) {
      out->tbl_loca = off;
      out->len_loca = len;
    }
    else if (tag == gf_tag('c', 'm', 'a', 'p')) {
      out->tbl_cmap = off;
      out->len_cmap = len;
    }
    else if (tag == gf_tag('g', 'l', 'y', 'f')) {
      out->tbl_glyf = off;
      out->len_glyf = len;
    }
    else if (tag == gf_tag('k', 'e', 'r', 'n')) {
      out->tbl_kern = off;
      out->len_kern = len;
    }
  }

  if (
    !out->tbl_head || !out->tbl_maxp || !out->tbl_hhea || !out->tbl_hmtx || !out->tbl_loca || !out->tbl_cmap
    || !out->tbl_glyf
  ) {
    return GF_ERR_BAD_FORMAT;
  }
  if (out->len_head < 54 || out->len_maxp < 6 || out->len_hhea < 36 || out->len_cmap < 4) {
    return GF_ERR_TRUNCATED;
  }

  if (
    !gf_rd_u16(out, (size_t) out->tbl_head + 18, &out->units_per_em)
    || !gf_rd_i16(out, (size_t) out->tbl_head + 50, &out->loca_format)
    || !gf_rd_u16(out, (size_t) out->tbl_maxp + 4, &out->glyph_count)
    || !gf_rd_i16(out, (size_t) out->tbl_hhea + 4, &out->ascent)
    || !gf_rd_i16(out, (size_t) out->tbl_hhea + 6, &out->descent)
    || !gf_rd_i16(out, (size_t) out->tbl_hhea + 8, &out->line_gap)
    || !gf_rd_u16(out, (size_t) out->tbl_hhea + 34, &out->num_hmetrics)
  ) {
    return GF_ERR_TRUNCATED;
  }

  if (out->units_per_em == 0 || out->glyph_count == 0 || out->num_hmetrics == 0) {
    return GF_ERR_BAD_FORMAT;
  }
  if (out->loca_format != 0 && out->loca_format != 1) {
    return GF_ERR_BAD_FORMAT;
  }
  size_t need_loca = ((size_t) out->glyph_count + 1) * (out->loca_format == 0 ? 2u : 4u);
  if (need_loca > out->len_loca) {
    return GF_ERR_TRUNCATED;
  }

  return gf_find_cmap_subtable(out);
}

float gf_ttf_scale_for_pixel_height(const gf_ttf_font* font, float px_height)
{
  if (!font || font->units_per_em == 0 || px_height <= 0.0f) {
    return 0.0f;
  }
  int32_t span = (int32_t) font->ascent - (int32_t) font->descent;
  if (span <= 0) {
    span = (int32_t) font->units_per_em;
  }
  return px_height / (float) span;
}

void gf_ttf_get_vmetrics(const gf_ttf_font* font, float scale, float* ascent, float* descent, float* line_gap)
{
  if (!font) {
    if (ascent) {
      *ascent = 0.0f;
    }
    if (descent) {
      *descent = 0.0f;
    }
    if (line_gap) {
      *line_gap = 0.0f;
    }
    return;
  }
  if (ascent) {
    *ascent = (float) font->ascent * scale;
  }
  if (descent) {
    *descent = (float) font->descent * scale;
  }
  if (line_gap) {
    *line_gap = (float) font->line_gap * scale;
  }
}

static uint32_t gf_cmap_fmt4_lookup(const gf_ttf_font* f, uint32_t cp)
{
  if (cp > 0xFFFFu) {
    return 0;
  }
  uint16_t code         = (uint16_t) cp;
  size_t   sub          = f->cmap_subtable;
  uint16_t seg_count_x2 = 0;
  if (!gf_rd_u16(f, sub + 6, &seg_count_x2) || seg_count_x2 == 0 || (seg_count_x2 & 1u) != 0) {
    return 0;
  }
  uint16_t seg_count = (uint16_t) (seg_count_x2 / 2u);
  size_t   end_off   = sub + 14;
  size_t   start_off = end_off + (size_t) seg_count * 2 + 2;
  size_t   delta_off = start_off + (size_t) seg_count * 2;
  size_t   range_off = delta_off + (size_t) seg_count * 2;

  /* Binary search endCode[] for first segment with end >= code. */
  int lo             = 0;
  int hi             = (int) seg_count - 1;
  while (lo <= hi) {
    int      mid   = lo + (hi - lo) / 2;
    uint16_t end_c = 0;
    if (!gf_rd_u16(f, end_off + (size_t) mid * 2, &end_c)) {
      return 0;
    }
    if (end_c < code) {
      lo = mid + 1;
    }
    else {
      hi = mid - 1;
    }
  }
  if (lo >= (int) seg_count) {
    return 0;
  }
  uint16_t start_c  = 0;
  int16_t  delta    = 0;
  uint16_t id_range = 0;
  size_t   idx      = (size_t) lo;
  if (
    !gf_rd_u16(f, start_off + idx * 2, &start_c) || !gf_rd_i16(f, delta_off + idx * 2, &delta)
    || !gf_rd_u16(f, range_off + idx * 2, &id_range)
  ) {
    return 0;
  }
  if (code < start_c) {
    return 0;
  }
  if (id_range == 0) {
    uint16_t gid = (uint16_t) ((int32_t) code + (int32_t) delta);
    return gid < f->glyph_count ? (uint32_t) gid : 0u;
  }
  size_t   glyph_addr = range_off + idx * 2 + (size_t) id_range + (size_t) (code - start_c) * 2;
  uint16_t gid        = 0;
  if (!gf_rd_u16(f, glyph_addr, &gid)) {
    return 0;
  }
  if (gid == 0) {
    return 0;
  }
  gid = (uint16_t) ((int32_t) gid + (int32_t) delta);
  return gid < f->glyph_count ? (uint32_t) gid : 0u;
}

static uint32_t gf_cmap_fmt12_lookup(const gf_ttf_font* f, uint32_t cp)
{
  size_t   sub        = f->cmap_subtable;
  uint32_t num_groups = 0;
  if (!gf_rd_u32(f, sub + 12, &num_groups)) {
    return 0;
  }
  size_t   groups_off = sub + 16;
  uint32_t lo         = 0;
  uint32_t hi         = num_groups;
  while (lo < hi) {
    uint32_t mid       = lo + (hi - lo) / 2u;
    size_t   g         = groups_off + (size_t) mid * 12;
    uint32_t start_c   = 0;
    uint32_t end_c     = 0;
    uint32_t start_gid = 0;
    if (!gf_rd_u32(f, g, &start_c) || !gf_rd_u32(f, g + 4, &end_c) || !gf_rd_u32(f, g + 8, &start_gid)) {
      return 0;
    }
    if (cp < start_c) {
      hi = mid;
    }
    else if (cp > end_c) {
      lo = mid + 1u;
    }
    else {
      uint32_t gid = start_gid + (cp - start_c);
      return gid < f->glyph_count ? gid : 0u;
    }
  }
  return 0;
}

uint32_t gf_ttf_find_glyph(const gf_ttf_font* font, uint32_t codepoint)
{
  if (!font || !font->data) {
    return 0;
  }
  if (font->cmap_format == 12) {
    return gf_cmap_fmt12_lookup(font, codepoint);
  }
  if (font->cmap_format == 4) {
    return gf_cmap_fmt4_lookup(font, codepoint);
  }
  return 0;
}

static bool gf_get_hmetrics(const gf_ttf_font* f, uint32_t glyph_id, int16_t* adv, int16_t* lsb)
{
  if (glyph_id >= f->glyph_count) {
    return false;
  }
  uint16_t aw = 0;
  int16_t  lb = 0;
  if (glyph_id < f->num_hmetrics) {
    size_t off = (size_t) f->tbl_hmtx + (size_t) glyph_id * 4;
    if (!gf_rd_u16(f, off, &aw) || !gf_rd_i16(f, off + 2, &lb)) {
      return false;
    }
  }
  else {
    size_t last    = (size_t) f->tbl_hmtx + (size_t) (f->num_hmetrics - 1) * 4;
    size_t lsb_off = (size_t) f->tbl_hmtx + (size_t) f->num_hmetrics * 4 + (size_t) (glyph_id - f->num_hmetrics) * 2;
    if (!gf_rd_u16(f, last, &aw) || !gf_rd_i16(f, lsb_off, &lb)) {
      return false;
    }
  }
  if (adv) {
    *adv = (int16_t) aw;
  }
  if (lsb) {
    *lsb = lb;
  }
  return true;
}

float gf_ttf_get_kerning(const gf_ttf_font* font, uint32_t g1, uint32_t g2, float scale)
{
  if (!font || !font->tbl_kern || font->len_kern < 18 || g1 > 0xFFFFu || g2 > 0xFFFFu) {
    return 0.0f;
  }
  uint16_t n_tables = 0;
  if (!gf_rd_u16(font, (size_t) font->tbl_kern + 2, &n_tables)) {
    return 0.0f;
  }
  size_t   off    = (size_t) font->tbl_kern + 4;
  size_t   end    = (size_t) font->tbl_kern + (size_t) font->len_kern;
  uint32_t needle = (g1 << 16) | g2;

  for (uint16_t t = 0; t < n_tables && off + 6 <= end; ++t) {
    uint16_t len = 0;
    uint16_t cov = 0;
    if (!gf_rd_u16(font, off + 2, &len) || !gf_rd_u16(font, off + 4, &cov)) {
      return 0.0f;
    }
    if (len < 6 || off + len > end) {
      return 0.0f;
    }
    /* Format 0 horizontal kerning (upper byte == 0, bit 0 == horizontal). */
    if (((cov >> 8) == 0u) && ((cov & 1u) != 0u) && len >= 14) {
      uint16_t n_pairs = 0;
      if (!gf_rd_u16(font, off + 6, &n_pairs)) {
        return 0.0f;
      }
      size_t pairs_off = off + 14;
      if (pairs_off + (size_t) n_pairs * 6 <= off + len) {
        uint32_t lo = 0;
        uint32_t hi = n_pairs;
        while (lo < hi) {
          uint32_t mid = lo + (hi - lo) / 2u;
          uint32_t key = 0;
          if (!gf_rd_u32(font, pairs_off + (size_t) mid * 6, &key)) {
            break;
          }
          if (key < needle) {
            lo = mid + 1u;
          }
          else if (key > needle) {
            hi = mid;
          }
          else {
            int16_t val = 0;
            if (gf_rd_i16(font, pairs_off + (size_t) mid * 6 + 4, &val)) {
              return (float) val * scale;
            }
            break;
          }
        }
      }
    }
    off += len;
  }
  return 0.0f;
}

static bool gf_get_glyph_offset(const gf_ttf_font* f, uint32_t glyph_id, uint32_t* out_off, uint32_t* out_len)
{
  if (glyph_id >= f->glyph_count) {
    return false;
  }
  uint32_t start = 0;
  uint32_t end   = 0;
  if (f->loca_format == 0) {
    uint16_t s0 = 0;
    uint16_t s1 = 0;
    if (
      !gf_rd_u16(f, (size_t) f->tbl_loca + (size_t) glyph_id * 2, &s0)
      || !gf_rd_u16(f, (size_t) f->tbl_loca + (size_t) (glyph_id + 1u) * 2, &s1)
    ) {
      return false;
    }
    start = (uint32_t) s0 * 2u;
    end   = (uint32_t) s1 * 2u;
  }
  else {
    if (
      !gf_rd_u32(f, (size_t) f->tbl_loca + (size_t) glyph_id * 4, &start)
      || !gf_rd_u32(f, (size_t) f->tbl_loca + (size_t) (glyph_id + 1u) * 4, &end)
    ) {
      return false;
    }
  }
  if (end < start || end > f->len_glyf) {
    return false;
  }
  *out_off = f->tbl_glyf + start;
  *out_len = end - start;
  return true;
}

gf_result gf_ttf_get_glyph_metrics(const gf_ttf_font* font, uint32_t glyph_id, float scale, gf_glyph_metrics* out)
{
  if (!font || !out) {
    return GF_ERR_INVALID_ARG;
  }
  memset(out, 0, sizeof(*out));
  int16_t adv_i = 0;
  int16_t lsb_i = 0;
  if (!gf_get_hmetrics(font, glyph_id, &adv_i, &lsb_i)) {
    return GF_ERR_INVALID_ARG;
  }
  out->advance   = (float) adv_i * scale;
  out->lsb       = (float) lsb_i * scale;

  uint32_t g_off = 0;
  uint32_t g_len = 0;
  if (!gf_get_glyph_offset(font, glyph_id, &g_off, &g_len)) {
    return GF_ERR_TRUNCATED;
  }
  if (g_len == 0) {
    return GF_OK;
  }
  int16_t x_min = 0, y_min = 0, x_max = 0, y_max = 0;
  if (
    g_len < 10 || !gf_rd_i16(font, g_off + 2, &x_min) || !gf_rd_i16(font, g_off + 4, &y_min)
    || !gf_rd_i16(font, g_off + 6, &x_max) || !gf_rd_i16(font, g_off + 8, &y_max)
  ) {
    return GF_ERR_TRUNCATED;
  }
  int ix0       = (int) floorf((float) x_min * scale);
  int iy0       = (int) floorf(-(float) y_max * scale);
  int ix1       = (int) ceilf((float) x_max * scale);
  int iy1       = (int) ceilf(-(float) y_min * scale);
  out->offset_x = ix0;
  out->offset_y = iy0;
  out->width    = ix1 > ix0 ? (ix1 - ix0) : 0;
  out->height   = iy1 > iy0 ? (iy1 - iy0) : 0;
  return GF_OK;
}

/* ---- Outline flattening & analytic signed-area rasterizer ---- */

typedef struct gf_xform
{
  float a, b, c, d; /* 2x2 matrix */
  float tx, ty;     /* font-unit translation */
} gf_xform;

typedef struct gf_seg
{
  float x0, y0;
  float x1, y1;
} gf_seg;

typedef struct gf_seg_list
{
  gf_seg* data;
  size_t  count;
  size_t  cap;
  bool    oom;
} gf_seg_list;

typedef struct gf_pt
{
  float x, y;
  bool  on_curve;
} gf_pt;

static void gf_seg_push(gf_seg_list* list, float x0, float y0, float x1, float y1)
{
  if (list->oom) {
    return;
  }
  /* Ignore horizontal segments (zero vertical contribution). */
  if (fabsf(y1 - y0) < 1e-6f) {
    return;
  }
  if (list->count >= list->cap) {
    list->oom = true;
    return;
  }
  list->data[list->count].x0 = x0;
  list->data[list->count].y0 = y0;
  list->data[list->count].x1 = x1;
  list->data[list->count].y1 = y1;
  list->count++;
}

static void gf_flatten_quad(gf_seg_list* list, float x0, float y0, float cx, float cy, float x1, float y1, int depth)
{
  float dx     = x1 - x0;
  float dy     = y1 - y0;
  /* Approximate perpendicular distance from control point to chord. */
  float mx     = (x0 + x1) * 0.5f - cx;
  float my     = (y0 + y1) * 0.5f - cy;
  float err_sq = mx * mx + my * my;
  (void) dx;
  (void) dy;
  if (depth >= GF_TTF_MAX_FLATTEN_DEPTH || err_sq <= (GF_TTF_FLATTEN_TOL * GF_TTF_FLATTEN_TOL)) {
    gf_seg_push(list, x0, y0, x1, y1);
    return;
  }
  float x01 = (x0 + cx) * 0.5f;
  float y01 = (y0 + cy) * 0.5f;
  float x12 = (cx + x1) * 0.5f;
  float y12 = (cy + y1) * 0.5f;
  float xm  = (x01 + x12) * 0.5f;
  float ym  = (y01 + y12) * 0.5f;
  gf_flatten_quad(list, x0, y0, x01, y01, xm, ym, depth + 1);
  gf_flatten_quad(list, xm, ym, x12, y12, x1, y1, depth + 1);
}

static gf_xform gf_xform_mul(gf_xform parent, gf_xform child)
{
  gf_xform out;
  out.a  = parent.a * child.a + parent.c * child.b;
  out.b  = parent.b * child.a + parent.d * child.b;
  out.c  = parent.a * child.c + parent.c * child.d;
  out.d  = parent.b * child.c + parent.d * child.d;
  out.tx = parent.a * child.tx + parent.c * child.ty + parent.tx;
  out.ty = parent.b * child.tx + parent.d * child.ty + parent.ty;
  return out;
}

static gf_result gf_decode_glyph_outline(
  const gf_ttf_font* f, uint32_t glyph_id, gf_xform xf, float scale, int depth, gf_arena* scratch, gf_seg_list* segs
)
{
  if (depth > GF_TTF_MAX_COMPOUND_DEPTH) {
    return GF_ERR_LIMIT;
  }
  uint32_t g_off = 0;
  uint32_t g_len = 0;
  if (!gf_get_glyph_offset(f, glyph_id, &g_off, &g_len)) {
    return GF_ERR_TRUNCATED;
  }
  if (g_len == 0) {
    return GF_OK;
  }
  if (g_len < 10) {
    return GF_ERR_TRUNCATED;
  }
  int16_t num_contours = 0;
  if (!gf_rd_i16(f, g_off, &num_contours)) {
    return GF_ERR_TRUNCATED;
  }

  size_t g_end = (size_t) g_off + (size_t) g_len;
  if (num_contours >= 0) {
    if (num_contours == 0) {
      return GF_OK;
    }
    size_t    pos  = (size_t) g_off + 10;
    size_t    mark = gf_arena_mark(scratch);
    uint16_t* ends = (uint16_t*) gf_arena_alloc(scratch, (size_t) num_contours * sizeof(uint16_t), 2);
    if (!ends) {
      return GF_ERR_OOM;
    }
    uint16_t last_end = 0;
    for (int i = 0; i < num_contours; ++i) {
      if (!gf_rd_u16(f, pos, &ends[i]) || pos + 2 > g_end) {
        gf_arena_restore(scratch, mark);
        return GF_ERR_TRUNCATED;
      }
      if (i > 0 && ends[i] < ends[i - 1]) {
        gf_arena_restore(scratch, mark);
        return GF_ERR_BAD_FORMAT;
      }
      last_end = ends[i];
      pos += 2;
    }
    uint16_t num_pts = (uint16_t) (last_end + 1u);
    if (num_pts == 0) {
      gf_arena_restore(scratch, mark);
      return GF_OK;
    }
    uint16_t instr_len = 0;
    if (!gf_rd_u16(f, pos, &instr_len) || pos + 2 + instr_len > g_end) {
      gf_arena_restore(scratch, mark);
      return GF_ERR_TRUNCATED;
    }
    pos += 2 + (size_t) instr_len;

    uint8_t* flags = (uint8_t*) gf_arena_alloc(scratch, num_pts, 1);
    gf_pt*   pts   = (gf_pt*) gf_arena_alloc(scratch, (size_t) num_pts * sizeof(gf_pt), 4);
    if (!flags || !pts) {
      gf_arena_restore(scratch, mark);
      return GF_ERR_OOM;
    }

    for (uint16_t i = 0; i < num_pts;) {
      uint8_t fl = 0;
      if (pos >= g_end || !gf_rd_u8(f, pos++, &fl)) {
        gf_arena_restore(scratch, mark);
        return GF_ERR_TRUNCATED;
      }
      flags[i++] = fl;
      if ((fl & 0x08u) != 0u) {
        uint8_t rep = 0;
        if (pos >= g_end || !gf_rd_u8(f, pos++, &rep)) {
          gf_arena_restore(scratch, mark);
          return GF_ERR_TRUNCATED;
        }
        for (uint8_t r = 0; r < rep && i < num_pts; ++r) {
          flags[i++] = fl;
        }
      }
    }

    int32_t cx = 0;
    for (uint16_t i = 0; i < num_pts; ++i) {
      uint8_t fl = flags[i];
      if ((fl & 0x02u) != 0u) {
        uint8_t dx = 0;
        if (pos >= g_end || !gf_rd_u8(f, pos++, &dx)) {
          gf_arena_restore(scratch, mark);
          return GF_ERR_TRUNCATED;
        }
        cx += ((fl & 0x10u) != 0u) ? (int32_t) dx : -(int32_t) dx;
      }
      else if ((fl & 0x10u) == 0u) {
        int16_t dx = 0;
        if (pos + 2 > g_end || !gf_rd_i16(f, pos, &dx)) {
          gf_arena_restore(scratch, mark);
          return GF_ERR_TRUNCATED;
        }
        pos += 2;
        cx += (int32_t) dx;
      }
      pts[i].x = (float) cx;
    }

    int32_t cy = 0;
    for (uint16_t i = 0; i < num_pts; ++i) {
      uint8_t fl = flags[i];
      if ((fl & 0x04u) != 0u) {
        uint8_t dy = 0;
        if (pos >= g_end || !gf_rd_u8(f, pos++, &dy)) {
          gf_arena_restore(scratch, mark);
          return GF_ERR_TRUNCATED;
        }
        cy += ((fl & 0x20u) != 0u) ? (int32_t) dy : -(int32_t) dy;
      }
      else if ((fl & 0x20u) == 0u) {
        int16_t dy = 0;
        if (pos + 2 > g_end || !gf_rd_i16(f, pos, &dy)) {
          gf_arena_restore(scratch, mark);
          return GF_ERR_TRUNCATED;
        }
        pos += 2;
        cy += (int32_t) dy;
      }
      pts[i].y        = (float) cy;
      pts[i].on_curve = (fl & 0x01u) != 0u;
    }

    /* Transform to pixel space (Y-down). */
    for (uint16_t i = 0; i < num_pts; ++i) {
      float fx = pts[i].x;
      float fy = pts[i].y;
      float tx = xf.a * fx + xf.c * fy + xf.tx;
      float ty = xf.b * fx + xf.d * fy + xf.ty;
      pts[i].x = tx * scale;
      pts[i].y = -ty * scale;
    }

    /* Walk each contour, inserting implicit midpoints between off-curve pairs. */
    uint16_t start = 0;
    for (int c = 0; c < num_contours; ++c) {
      uint16_t end_idx = ends[c];
      uint16_t count   = (uint16_t) (end_idx - start + 1u);
      if (count >= 2) {
        gf_pt    first = pts[start];
        gf_pt    last  = pts[end_idx];
        float    cur_x, cur_y;
        uint16_t iter_start = 0;
        if (first.on_curve) {
          cur_x      = first.x;
          cur_y      = first.y;
          iter_start = 1;
        }
        else if (last.on_curve) {
          cur_x      = last.x;
          cur_y      = last.y;
          iter_start = 0;
        }
        else {
          cur_x      = (first.x + last.x) * 0.5f;
          cur_y      = (first.y + last.y) * 0.5f;
          iter_start = 0;
        }
        float start_x  = cur_x;
        float start_y  = cur_y;
        bool  has_ctrl = false;
        float ctrl_x   = 0.0f;
        float ctrl_y   = 0.0f;

        for (uint16_t k = iter_start; k < count; ++k) {
          gf_pt p = pts[start + k];
          if (p.on_curve) {
            if (has_ctrl) {
              gf_flatten_quad(segs, cur_x, cur_y, ctrl_x, ctrl_y, p.x, p.y, 0);
              has_ctrl = false;
            }
            else {
              gf_seg_push(segs, cur_x, cur_y, p.x, p.y);
            }
            cur_x = p.x;
            cur_y = p.y;
          }
          else {
            if (has_ctrl) {
              float mx = (ctrl_x + p.x) * 0.5f;
              float my = (ctrl_y + p.y) * 0.5f;
              gf_flatten_quad(segs, cur_x, cur_y, ctrl_x, ctrl_y, mx, my, 0);
              cur_x = mx;
              cur_y = my;
            }
            ctrl_x   = p.x;
            ctrl_y   = p.y;
            has_ctrl = true;
          }
        }
        if (has_ctrl) {
          gf_flatten_quad(segs, cur_x, cur_y, ctrl_x, ctrl_y, start_x, start_y, 0);
        }
        else {
          gf_seg_push(segs, cur_x, cur_y, start_x, start_y);
        }
      }
      start = (uint16_t) (end_idx + 1u);
    }

    gf_arena_restore(scratch, mark);
    return segs->oom ? GF_ERR_OOM : GF_OK;
  }

  /* Compound glyph */
  size_t   pos   = (size_t) g_off + 10;
  uint16_t flags = 0x0020u; /* MORE_COMPONENTS */
  while ((flags & 0x0020u) != 0u) {
    uint16_t comp_gid = 0;
    if (pos + 4 > g_end || !gf_rd_u16(f, pos, &flags) || !gf_rd_u16(f, pos + 2, &comp_gid)) {
      return GF_ERR_TRUNCATED;
    }
    pos += 4;

    int32_t arg1 = 0;
    int32_t arg2 = 0;
    if ((flags & 0x0001u) != 0u) { /* ARG_1_AND_2_ARE_WORDS */
      int16_t a1 = 0, a2 = 0;
      if (pos + 4 > g_end || !gf_rd_i16(f, pos, &a1) || !gf_rd_i16(f, pos + 2, &a2)) {
        return GF_ERR_TRUNCATED;
      }
      arg1 = a1;
      arg2 = a2;
      pos += 4;
    }
    else {
      uint8_t u1 = 0, u2 = 0;
      if (pos + 2 > g_end || !gf_rd_u8(f, pos, &u1) || !gf_rd_u8(f, pos + 1, &u2)) {
        return GF_ERR_TRUNCATED;
      }
      arg1 = (int8_t) u1;
      arg2 = (int8_t) u2;
      pos += 2;
    }

    gf_xform cxf = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    if ((flags & 0x0002u) != 0u) { /* ARGS_ARE_XY_VALUES */
      cxf.tx = (float) arg1;
      cxf.ty = (float) arg2;
    }

    if ((flags & 0x0008u) != 0u) { /* WE_HAVE_A_SCALE */
      int16_t s = 0;
      if (pos + 2 > g_end || !gf_rd_i16(f, pos, &s)) {
        return GF_ERR_TRUNCATED;
      }
      pos += 2;
      cxf.a = (float) s / 16384.0f;
      cxf.d = cxf.a;
    }
    else if ((flags & 0x0040u) != 0u) { /* WE_HAVE_AN_X_AND_Y_SCALE */
      int16_t sx = 0, sy = 0;
      if (pos + 4 > g_end || !gf_rd_i16(f, pos, &sx) || !gf_rd_i16(f, pos + 2, &sy)) {
        return GF_ERR_TRUNCATED;
      }
      pos += 4;
      cxf.a = (float) sx / 16384.0f;
      cxf.d = (float) sy / 16384.0f;
    }
    else if ((flags & 0x0080u) != 0u) { /* WE_HAVE_A_TWO_BY_TWO */
      int16_t a = 0, b = 0, c = 0, d = 0;
      if (
        pos + 8 > g_end || !gf_rd_i16(f, pos, &a) || !gf_rd_i16(f, pos + 2, &b) || !gf_rd_i16(f, pos + 4, &c)
        || !gf_rd_i16(f, pos + 6, &d)
      ) {
        return GF_ERR_TRUNCATED;
      }
      pos += 8;
      cxf.a = (float) a / 16384.0f;
      cxf.b = (float) b / 16384.0f;
      cxf.c = (float) c / 16384.0f;
      cxf.d = (float) d / 16384.0f;
    }

    if (comp_gid < f->glyph_count) {
      gf_xform  merged = gf_xform_mul(xf, cxf);
      gf_result r      = gf_decode_glyph_outline(f, comp_gid, merged, scale, depth + 1, scratch, segs);
      if (r != GF_OK) {
        return r;
      }
    }
  }
  return GF_OK;
}

static void gf_rasterize_slice(float* cover, float* area, int w, int iy, float x_top, float x_bot, float dsy)
{
  int row_c = iy * (w + 1);
  int row_a = iy * w;

  float sx0 = x_top;
  float sx1 = x_bot;
  if (sx0 > sx1) {
    float tmp = sx0;
    sx0       = sx1;
    sx1       = tmp;
  }
  float dx = sx1 - sx0;
  if (dx < 1e-6f) {
    int ix = (int) floorf(sx0);
    if (ix < 0) {
      cover[row_c] += dsy;
    }
    else if (ix < w) {
      float lx = sx0 - (float) ix;
      area[row_a + ix] += dsy * (1.0f - lx);
      cover[row_c + ix + 1] += dsy;
    }
    return;
  }

  int ix0 = (int) floorf(sx0);
  int ix1 = (int) floorf(sx1);
  if (ix0 == ix1) {
    if (ix0 < 0) {
      cover[row_c] += dsy;
    }
    else if (ix0 < w) {
      float mid = 0.5f * (sx0 + sx1) - (float) ix0;
      area[row_a + ix0] += dsy * (1.0f - mid);
      cover[row_c + ix0 + 1] += dsy;
    }
    return;
  }

  for (int ix = ix0; ix <= ix1; ++ix) {
    float cx0 = (float) ix;
    float cx1 = (float) (ix + 1);
    float ex0 = sx0 > cx0 ? sx0 : cx0;
    float ex1 = sx1 < cx1 ? sx1 : cx1;
    if (ex1 <= ex0) {
      continue;
    }
    float sub_dy = dsy * ((ex1 - ex0) / dx);
    if (ix < 0) {
      cover[row_c] += sub_dy;
    }
    else if (ix < w) {
      float lx0 = ex0 - cx0;
      float lx1 = ex1 - cx0;
      area[row_a + ix] += sub_dy * (1.0f - 0.5f * (lx0 + lx1));
      cover[row_c + ix + 1] += sub_dy;
    }
  }
}

gf_result
gf_ttf_rasterize_glyph(const gf_ttf_font* font, uint32_t glyph_id, float scale, gf_arena* scratch, gf_ttf_bitmap* out)
{
  if (!font || !scratch || !out || scale <= 0.0f) {
    return GF_ERR_INVALID_ARG;
  }
  memset(out, 0, sizeof(*out));
  int16_t adv_i = 0;
  if (!gf_get_hmetrics(font, glyph_id, &adv_i, NULL)) {
    return GF_ERR_INVALID_ARG;
  }
  out->advance          = (float) adv_i * scale;

  size_t       seg_mark = gf_arena_mark(scratch);
  const size_t max_segs = 4096u;
  gf_seg*      seg_buf  = (gf_seg*) gf_arena_alloc(scratch, max_segs * sizeof(gf_seg), 4);
  if (!seg_buf) {
    return GF_ERR_OOM;
  }
  gf_seg_list segs  = {seg_buf, 0, max_segs, false};
  gf_xform    ident = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
  gf_result   r     = gf_decode_glyph_outline(font, glyph_id, ident, scale, 0, scratch, &segs);
  if (r != GF_OK) {
    gf_arena_restore(scratch, seg_mark);
    return r;
  }
  if (segs.count == 0) {
    gf_arena_restore(scratch, seg_mark);
    return GF_OK;
  }

  float min_x = segs.data[0].x0;
  float max_x = segs.data[0].x0;
  float min_y = segs.data[0].y0;
  float max_y = segs.data[0].y0;
  for (size_t i = 0; i < segs.count; ++i) {
    gf_seg s = segs.data[i];
    if (s.x0 < min_x) {
      min_x = s.x0;
    }
    if (s.x1 < min_x) {
      min_x = s.x1;
    }
    if (s.x0 > max_x) {
      max_x = s.x0;
    }
    if (s.x1 > max_x) {
      max_x = s.x1;
    }
    if (s.y0 < min_y) {
      min_y = s.y0;
    }
    if (s.y1 < min_y) {
      min_y = s.y1;
    }
    if (s.y0 > max_y) {
      max_y = s.y0;
    }
    if (s.y1 > max_y) {
      max_y = s.y1;
    }
  }

  int ix0 = (int) floorf(min_x);
  int iy0 = (int) floorf(min_y);
  int ix1 = (int) ceilf(max_x);
  int iy1 = (int) ceilf(max_y);
  int w   = ix1 - ix0;
  int h   = iy1 - iy0;
  if (w <= 0 || h <= 0) {
    gf_arena_restore(scratch, seg_mark);
    return GF_OK;
  }
  if (w > GF_TTF_MAX_BITMAP_DIM || h > GF_TTF_MAX_BITMAP_DIM) {
    gf_arena_restore(scratch, seg_mark);
    return GF_ERR_LIMIT;
  }

  /* Allocate output bitmap first so we can keep it after freeing temp buffers?
     Scratch is linear, so caller copies bitmap or uses a separate scratch mark. */
  size_t   pix_bytes = (size_t) w * (size_t) h;
  uint8_t* pixels    = (uint8_t*) gf_arena_alloc(scratch, pix_bytes, 4);
  float*   cover     = (float*) gf_arena_alloc(scratch, (size_t) h * (size_t) (w + 1) * sizeof(float), 4);
  float*   area      = (float*) gf_arena_alloc(scratch, pix_bytes * sizeof(float), 4);
  if (!pixels || !cover || !area) {
    gf_arena_restore(scratch, seg_mark);
    return GF_ERR_OOM;
  }
  memset(cover, 0, (size_t) h * (size_t) (w + 1) * sizeof(float));
  memset(area, 0, pix_bytes * sizeof(float));

  float ox = (float) ix0;
  float oy = (float) iy0;
  for (size_t i = 0; i < segs.count; ++i) {
    float x0   = segs.data[i].x0 - ox;
    float y0   = segs.data[i].y0 - oy;
    float x1   = segs.data[i].x1 - ox;
    float y1   = segs.data[i].y1 - oy;
    float sign = 1.0f;
    if (y1 < y0) {
      float tx = x0;
      x0       = x1;
      x1       = tx;
      float ty = y0;
      y0       = y1;
      y1       = ty;
      sign     = -1.0f;
    }
    float dy_total = y1 - y0;
    if (dy_total < 1e-6f) {
      continue;
    }
    float inv_dy = (x1 - x0) / dy_total;
    int   r0     = (int) floorf(y0);
    int   r1     = (int) ceilf(y1);
    if (r0 < 0) {
      r0 = 0;
    }
    if (r1 > h) {
      r1 = h;
    }
    for (int iy = r0; iy < r1; ++iy) {
      float ry0 = (float) iy;
      float ry1 = (float) (iy + 1);
      float sy0 = y0 > ry0 ? y0 : ry0;
      float sy1 = y1 < ry1 ? y1 : ry1;
      if (sy1 <= sy0) {
        continue;
      }
      float x_top = x0 + (sy0 - y0) * inv_dy;
      float x_bot = x0 + (sy1 - y0) * inv_dy;
      gf_rasterize_slice(cover, area, w, iy, x_top, x_bot, sign * (sy1 - sy0));
    }
  }

  for (int iy = 0; iy < h; ++iy) {
    float acc   = 0.0f;
    int   row_c = iy * (w + 1);
    int   row_a = iy * w;
    for (int ix = 0; ix < w; ++ix) {
      acc += cover[row_c + ix];
      float v = fabsf(acc + area[row_a + ix]);
      if (v > 1.0f) {
        v = 1.0f;
      }
      pixels[row_a + ix] = (uint8_t) (v * 255.0f + 0.5f);
    }
  }

  out->pixels   = pixels;
  out->stride   = w;
  out->width    = w;
  out->height   = h;
  out->offset_x = ix0;
  out->offset_y = iy0;
  return GF_OK;
}

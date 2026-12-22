/*
 * test_ttf.c — unit tests for the custom TrueType rasterizer and R8 shelf atlas.
 *
 * Usage:
 *   Run via ctest or ./build/graft_tests (reads system NotoSans-Regular.ttf or
 *   DejaVuSans.ttf; no font binaries are committed to the repository). Covers
 *   invalid/truncated inputs, compound glyphs, AA coverage, and atlas baking.
 */

#include "graft/gf_atlas.h"
#include "graft/gf_ttf.h"
#include "test_main.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* load_file(const char* path, size_t* out_size)
{
  FILE* f = fopen(path, "rb");
  if (!f) {
    return NULL;
  }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (sz <= 0) {
    fclose(f);
    return NULL;
  }
  uint8_t* buf = (uint8_t*) malloc((size_t) sz);
  if (!buf) {
    fclose(f);
    return NULL;
  }
  size_t got = fread(buf, 1, (size_t) sz, f);
  fclose(f);
  if (got != (size_t) sz) {
    free(buf);
    return NULL;
  }
  *out_size = (size_t) sz;
  return buf;
}

static uint8_t* load_system_font(size_t* out_size)
{
  const char* paths[] = {
    "/usr/share/fonts/noto/NotoSans-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", NULL
  };
  for (int i = 0; paths[i]; ++i) {
    uint8_t* d = load_file(paths[i], out_size);
    if (d) {
      return d;
    }
  }
  return NULL;
}

static int test_ttf_invalid_inputs(void)
{
  gf_ttf_font font;
  uint8_t     otto[16] = {'O', 'T', 'T', 'O', 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  GF_CHECK(gf_ttf_init(&font, NULL, 0) == GF_ERR_INVALID_ARG);
  GF_CHECK(gf_ttf_init(&font, otto, 4) == GF_ERR_INVALID_ARG);
  GF_CHECK(gf_ttf_init(&font, otto, sizeof(otto)) == GF_ERR_UNSUPPORTED);
  return 0;
}

static int test_ttf_parse_and_rasterize(void)
{
  size_t   sz   = 0;
  uint8_t* data = load_system_font(&sz);
  GF_CHECK(data != NULL);

  gf_ttf_font font;
  GF_CHECK(gf_ttf_init(&font, data, sz) == GF_OK);
  GF_CHECK(font.units_per_em > 0);
  GF_CHECK(font.glyph_count > 100);

  /* Truncated buffer must cleanly fail without crashing. */
  gf_ttf_font bad;
  GF_CHECK(gf_ttf_init(&bad, data, sz / 3) != GF_OK);

  float scale = gf_ttf_scale_for_pixel_height(&font, 24.0f);
  GF_CHECK(scale > 0.0f);

  float asc = 0.0f, desc = 0.0f, gap = 0.0f;
  gf_ttf_get_vmetrics(&font, scale, &asc, &desc, &gap);
  GF_CHECK(asc > 0.0f && desc <= 0.0f);

  uint8_t  scratch_mem[256 * 1024];
  gf_arena scratch;
  GF_CHECK(gf_arena_init(&scratch, scratch_mem, sizeof(scratch_mem)) == GF_OK);

  uint32_t samples[] = {'A', 'g', 'O', '@', 0x00E9u /* compound e-acute */};
  for (int i = 0; i < 5; ++i) {
    uint32_t gid = gf_ttf_find_glyph(&font, samples[i]);
    GF_CHECK(gid != 0);
    size_t        mark = gf_arena_mark(&scratch);
    gf_ttf_bitmap bmp;
    GF_CHECK(gf_ttf_rasterize_glyph(&font, gid, scale, &scratch, &bmp) == GF_OK);
    GF_CHECK(bmp.width > 0 && bmp.height > 0);
    GF_CHECK(bmp.advance > 0.0f);

    int nonzero = 0;
    int aa_mid  = 0;
    for (int p = 0; p < bmp.width * bmp.height; ++p) {
      if (bmp.pixels[p] > 0) {
        nonzero++;
      }
      if (bmp.pixels[p] > 0 && bmp.pixels[p] < 255) {
        aa_mid++;
      }
    }
    GF_CHECK(nonzero > 10);
    GF_CHECK(aa_mid > 0); /* smooth anti-aliasing present */
    gf_arena_restore(&scratch, mark);
  }

  /* Missing codepoint falls back to glyph 0 (.notdef). */
  GF_CHECK(gf_ttf_find_glyph(&font, 0xFFFFu) == 0);

  /* Shelf atlas bake test + 2x2 solid white block. */
  static uint8_t atlas_mem[512 * 512];
  uint8_t        meta_mem[128 * 1024];
  gf_arena       meta;
  GF_CHECK(gf_arena_init(&meta, meta_mem, sizeof(meta_mem)) == GF_OK);
  gf_atlas atlas;
  GF_CHECK(gf_atlas_init(&atlas, atlas_mem, 512, 512, &meta, 256) == GF_OK);
  GF_CHECK(atlas.pixels[0] == 255 && atlas.pixels[1] == 255 && atlas.pixels[512] == 255 && atlas.pixels[513] == 255);
  GF_CHECK(gf_atlas_bind_font(&atlas, &font, 16.0f) == GF_OK);
  GF_CHECK(gf_atlas_bake_ascii(&atlas, 16.0f, &scratch) == GF_OK);
  GF_CHECK(atlas.dirty == true);

  float tw = gf_atlas_measure_text(&atlas, "graft", 5, 16.0f, &scratch);
  GF_CHECK(tw > 15.0f);

  free(data);
  return 0;
}

int test_ttf_all(void)
{
  GF_RUN(test_ttf_invalid_inputs);
  GF_RUN(test_ttf_parse_and_rasterize);
  return g_tests_failed ? 1 : 0;
}

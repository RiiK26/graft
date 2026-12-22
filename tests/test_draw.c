/*
 * test_draw.c — unit tests for draw-command coalescing, clipping, merging, and overflow.
 *
 * Usage:
 *   Run via ctest or ./build/graft_tests. Verifies clip-rect early rejection,
 *   2-layer foreground index rebasing, and safe overflow signaling.
 */

#include "../src/core/gf_internal.h"
#include "test_main.h"

static int test_draw_coalesce_and_clip(void)
{
  uint8_t  mem[64 * 1024];
  gf_arena a;
  GF_CHECK(gf_arena_init(&a, mem, sizeof(mem)) == GF_OK);

  gf_draw_buf buf;
  GF_CHECK(gf_draw_init(&buf, &a, 256, 512, 16) == GF_OK);
  gf_rect root = {0, 0, 400, 400};
  gf_vec2 wuv  = {0.0f, 0.0f};
  gf_draw_reset(&buf, root, wuv);

  gf_rect r1 = {10, 10, 50, 50};
  gf_rect r2 = {70, 10, 50, 50};
  gf_draw_rect(&buf, r1, gf_rgba(255, 0, 0, 255));
  gf_draw_rect(&buf, r2, gf_rgba(0, 255, 0, 255));
  /* Same clip and texture -> coalesced into 1 draw command! */
  GF_CHECK(buf.cmd_count == 1);
  GF_CHECK(buf.vert_count == 8);
  GF_CHECK(buf.idx_count == 12);

  /* Empty intersected clip must emit zero vertices. */
  gf_rect outside = {500, 500, 20, 20};
  gf_draw_push_clip(&buf, outside);
  gf_draw_rect(&buf, r1, gf_rgba(0, 0, 255, 255));
  gf_draw_pop_clip(&buf);
  GF_CHECK(buf.vert_count == 8);
  GF_CHECK(buf.cmd_count == 1);

  /* Different valid clip creates a second draw command. */
  gf_rect clip2 = {0, 0, 100, 100};
  gf_draw_push_clip(&buf, clip2);
  gf_draw_rounded_rect(&buf, r1, 8.0f, gf_rgba(255, 255, 255, 255));
  gf_draw_pop_clip(&buf);
  GF_CHECK(buf.cmd_count == 2);
  GF_CHECK(!buf.overflowed);
  return 0;
}

static int test_draw_merge_and_overflow(void)
{
  uint8_t  mem[64 * 1024];
  gf_arena a;
  GF_CHECK(gf_arena_init(&a, mem, sizeof(mem)) == GF_OK);

  gf_draw_buf base, fg;
  GF_CHECK(gf_draw_init(&base, &a, 8, 12, 4) == GF_OK);
  GF_CHECK(gf_draw_init(&fg, &a, 8, 12, 4) == GF_OK);
  gf_rect root = {0, 0, 200, 200};
  gf_vec2 wuv  = {0.0f, 0.0f};
  gf_draw_reset(&base, root, wuv);
  gf_draw_reset(&fg, root, wuv);

  gf_rect r = {0, 0, 20, 20};
  gf_draw_rect(&base, r, gf_rgba(255, 255, 255, 255));
  gf_draw_rect(&fg, r, gf_rgba(245, 181, 63, 255));
  gf_draw_merge(&base, &fg);
  GF_CHECK(!base.overflowed);
  GF_CHECK(base.vert_count == 8);
  GF_CHECK(base.idx_count == 12);
  /* Rebased index in second quad must reference vertex >= 4. */
  GF_CHECK(base.indices[6] == 4u);

  /* Overflowing vertex cap sets overflow flag safely. */
  gf_draw_rect(&base, r, gf_rgba(255, 0, 0, 255));
  GF_CHECK(base.overflowed);
  GF_CHECK(base.vert_count == 8);
  return 0;
}

int test_draw_all(void)
{
  GF_RUN(test_draw_coalesce_and_clip);
  GF_RUN(test_draw_merge_and_overflow);
  return g_tests_failed ? 1 : 0;
}

/*
 * test_arena_hash.c — unit tests for gf_arena, FNV-1a hashing, UTF-8, and formatters.
 *
 * Usage:
 *   Run via ctest or ./build/graft_tests. Verifies alignment, mark/restore rollback,
 *   OOM rejection, UTF-8 round-trips, and stdio-free int32/float formatting.
 */

#include "../src/core/gf_internal.h"
#include "test_main.h"

#include <stdint.h>
#include <string.h>

static int test_arena_basic(void)
{
  uint8_t  mem[128];
  gf_arena a;
  GF_CHECK(gf_arena_init(&a, NULL, 16) == GF_ERR_INVALID_ARG);
  GF_CHECK(gf_arena_init(&a, mem, sizeof(mem)) == GF_OK);

  void* p1 = gf_arena_alloc(&a, 1, 1);
  GF_CHECK(p1 != NULL);
  void* p2 = gf_arena_alloc(&a, 16, 16);
  GF_CHECK(p2 != NULL);
  GF_CHECK(((uintptr_t) p2 % 16u) == 0u);

  size_t m  = gf_arena_mark(&a);
  void*  p3 = gf_arena_alloc(&a, 32, 8);
  GF_CHECK(p3 != NULL);
  GF_CHECK(a.used > m);
  gf_arena_restore(&a, m);
  GF_CHECK(a.used == m);

  GF_CHECK(gf_arena_alloc(&a, 256, 8) == NULL);
  GF_CHECK(gf_arena_alloc(&a, 8, 3) == NULL); /* non-power-of-2 alignment */
  gf_arena_reset(&a);
  GF_CHECK(a.used == 0);
  GF_CHECK(a.peak >= m + 32);
  return 0;
}

static int test_hash_utf8_fmt(void)
{
  uint32_t h1 = gf_hash_str("panel_main", 0);
  uint32_t h2 = gf_hash_str("panel_main", 0);
  uint32_t h3 = gf_hash_str("panel_other", 0);
  GF_CHECK(h1 == h2);
  GF_CHECK(h1 != h3);
  GF_CHECK(gf_hash_u32(42u, h1) != gf_hash_u32(43u, h1));

  /* UTF-8 roundtrip for 1, 2, 3, 4 byte codepoints. */
  uint32_t cps[4] = {'A', 0x00E9u, 0x2605u, 0x1F331u};
  for (int i = 0; i < 4; ++i) {
    char   buf[8];
    size_t n = gf_utf8_encode(cps[i], buf, sizeof(buf));
    GF_CHECK(n > 0);
    const char* p   = buf;
    uint32_t    dec = gf_utf8_next(&p, buf + n);
    GF_CHECK(dec == cps[i]);
    GF_CHECK(p == buf + n);
    GF_CHECK(gf_utf8_prev(buf, n) == 0);
  }

  /* Formatters (stdio-free). */
  char s[32];
  gf_fmt_i32(0, s, sizeof(s));
  GF_CHECK(strcmp(s, "0") == 0);
  gf_fmt_i32(-2147483647 - 1, s, sizeof(s));
  GF_CHECK(strcmp(s, "-2147483648") == 0);
  gf_fmt_f32(3.14159f, 2, s, sizeof(s));
  GF_CHECK(strcmp(s, "3.14") == 0);
  gf_fmt_f32(-0.5f, 1, s, sizeof(s));
  GF_CHECK(strcmp(s, "-0.5") == 0);
  return 0;
}

int test_arena_hash_all(void)
{
  GF_RUN(test_arena_basic);
  GF_RUN(test_hash_utf8_fmt);
  return g_tests_failed ? 1 : 0;
}

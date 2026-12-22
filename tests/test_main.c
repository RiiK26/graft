/*
 * test_main.c — entry point for the graft C99 unit test runner.
 *
 * Usage:
 *   cmake -B build -G Ninja -DGRAFT_BUILD_TESTS=ON && cmake --build build
 *   ctest --test-dir build --output-on-failure
 */

#include "test_main.h"

int g_tests_run    = 0;
int g_tests_failed = 0;

int main(void)
{
  int rc = 0;
  rc |= test_arena_hash_all();
  rc |= test_ttf_all();
  rc |= test_draw_all();
  rc |= test_ui_all();
  printf("Summary: %d/%d tests passed.\n", g_tests_run - g_tests_failed, g_tests_run);
  return (rc != 0 || g_tests_failed != 0) ? 1 : 0;
}

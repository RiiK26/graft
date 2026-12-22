/*
 * test_main.h — minimal zero-dependency C99 unit test macros and suite declarations.
 *
 * Usage:
 *   Include from tests/test_*.c, write int test_foo(void) returning 0 on success
 *   with GF_CHECK(expr), and register it with GF_RUN(test_foo).
 */

#ifndef GRAFT_TEST_H
#define GRAFT_TEST_H

#include <stdio.h>

extern int g_tests_run;
extern int g_tests_failed;

#define GF_CHECK(cond) \
  do { \
    if (!(cond)) { \
      fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      return 1; \
    } \
  } while (0)

#define GF_RUN(fn) \
  do { \
    g_tests_run++; \
    int _rc = (fn) (); \
    if (_rc != 0) { \
      g_tests_failed++; \
      fprintf(stderr, "[FAIL] %s\n", #fn); \
    } \
    else { \
      printf("[PASS] %s\n", #fn); \
    } \
  } while (0)

int test_arena_hash_all(void);
int test_ttf_all(void);
int test_draw_all(void);
int test_ui_all(void);

#endif /* GRAFT_TEST_H */

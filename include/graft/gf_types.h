/*
 * gf_types.h — shared C99 scalars, colors, rectangles, arena, hashes, and draw list types.
 *
 * Usage:
 *   - All graft APIs return gf_result (GF_OK == 0 on success, negative on error).
 *   - Pass caller-owned memory to gf_arena_init(); graft never calls malloc/free.
 *   - Colors use little-endian packed RGBA8888 via gf_rgba() or gf_rgb_hex().
 *   - Backends consume gf_draw_list (vertices, indices, cmds) produced by gf_end_frame().
 *   - Optional gf_log_fn callback defaults to NULL (silent, no file logging).
 */

#ifndef GRAFT_TYPES_H
#define GRAFT_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(GF_SHARED) && (defined(__GNUC__) || defined(__clang__))
  #if defined(GF_BUILDING_DLL)
    #define GF_API __attribute__((visibility("default")))
  #else
    #define GF_API __attribute__((visibility("default")))
  #endif
#else
  #define GF_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gf_result
{
  GF_OK              = 0,
  GF_ERR_INVALID_ARG = -1,
  GF_ERR_OOM         = -2,
  GF_ERR_TRUNCATED   = -3,
  GF_ERR_BAD_FORMAT  = -4,
  GF_ERR_UNSUPPORTED = -5,
  GF_ERR_LIMIT       = -6
} gf_result;

typedef enum gf_log_level
{
  GF_LOG_DEBUG = 0,
  GF_LOG_INFO  = 1,
  GF_LOG_WARN  = 2,
  GF_LOG_ERROR = 3
} gf_log_level;

typedef void (*gf_log_fn)(int level, const char* msg, void* user);

typedef struct gf_vec2
{
  float x;
  float y;
} gf_vec2;

typedef struct gf_rect
{
  float x;
  float y;
  float w;
  float h;
} gf_rect;

typedef struct gf_insets
{
  float top;
  float right;
  float bottom;
  float left;
} gf_insets;

/* Packed RGBA8888 (little-endian: R in bits 0..7, G 8..15, B 16..23, A 24..31). */
typedef uint32_t gf_color;

static inline gf_color gf_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
  return ((uint32_t) r) | ((uint32_t) g << 8) | ((uint32_t) b << 16) | ((uint32_t) a << 24);
}

static inline gf_color gf_rgb_hex(uint32_t hex, uint8_t a)
{
  return gf_rgba((uint8_t) ((hex >> 16) & 0xFFu), (uint8_t) ((hex >> 8) & 0xFFu), (uint8_t) (hex & 0xFFu), a);
}

static inline uint8_t gf_color_r(gf_color c) { return (uint8_t) (c & 0xFFu); }
static inline uint8_t gf_color_g(gf_color c) { return (uint8_t) ((c >> 8) & 0xFFu); }
static inline uint8_t gf_color_b(gf_color c) { return (uint8_t) ((c >> 16) & 0xFFu); }
static inline uint8_t gf_color_a(gf_color c) { return (uint8_t) ((c >> 24) & 0xFFu); }

static inline gf_color gf_color_with_alpha(gf_color c, uint8_t a) { return (c & 0x00FFFFFFu) | ((uint32_t) a << 24); }

static inline gf_color gf_color_lerp(gf_color a, gf_color b, float t)
{
  if (t < 0.0f) {
    t = 0.0f;
  }
  if (t > 1.0f) {
    t = 1.0f;
  }
  float r  = (float) gf_color_r(a) + ((float) gf_color_r(b) - (float) gf_color_r(a)) * t;
  float g  = (float) gf_color_g(a) + ((float) gf_color_g(b) - (float) gf_color_g(a)) * t;
  float bl = (float) gf_color_b(a) + ((float) gf_color_b(b) - (float) gf_color_b(a)) * t;
  float al = (float) gf_color_a(a) + ((float) gf_color_a(b) - (float) gf_color_a(a)) * t;
  return gf_rgba((uint8_t) (r + 0.5f), (uint8_t) (g + 0.5f), (uint8_t) (bl + 0.5f), (uint8_t) (al + 0.5f));
}

static inline gf_rect gf_rect_intersect(gf_rect a, gf_rect b)
{
  float   x0 = a.x > b.x ? a.x : b.x;
  float   y0 = a.y > b.y ? a.y : b.y;
  float   x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
  float   y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
  gf_rect r  = {x0, y0, x1 > x0 ? (x1 - x0) : 0.0f, y1 > y0 ? (y1 - y0) : 0.0f};
  return r;
}

static inline bool gf_rect_contains(gf_rect r, float x, float y)
{
  return x >= r.x && x < (r.x + r.w) && y >= r.y && y < (r.y + r.h);
}

/* Fixed-buffer linear arena. Zero heap allocations. */
typedef struct gf_arena
{
  uint8_t* base;
  size_t   cap;
  size_t   used;
  size_t   peak;
} gf_arena;

GF_API gf_result gf_arena_init(gf_arena* arena, void* mem, size_t cap);
GF_API void*     gf_arena_alloc(gf_arena* arena, size_t size, size_t align);
GF_API size_t    gf_arena_mark(const gf_arena* arena);
GF_API void      gf_arena_restore(gf_arena* arena, size_t mark);
GF_API void      gf_arena_reset(gf_arena* arena);

/* FNV-1a 32-bit hashing. */
GF_API uint32_t gf_hash_bytes(const void* data, size_t len, uint32_t seed);
GF_API uint32_t gf_hash_str(const char* str, uint32_t seed);
GF_API uint32_t gf_hash_u32(uint32_t val, uint32_t seed);

/* Unified draw vertex (20 bytes). */
typedef struct gf_vertex
{
  float    x;
  float    y;
  float    u;
  float    v;
  gf_color color;
} gf_vertex;

typedef struct gf_draw_cmd
{
  gf_rect   clip;
  uint32_t  index_offset;
  uint32_t  index_count;
  uintptr_t texture; /* 0 = default font atlas texture */
} gf_draw_cmd;

typedef struct gf_draw_list
{
  const gf_vertex*   vertices;
  uint32_t           vertex_count;
  const uint32_t*    indices;
  uint32_t           index_count;
  const gf_draw_cmd* cmds;
  uint32_t           cmd_count;
  bool               overflowed;
} gf_draw_list;

#ifdef __cplusplus
}
#endif

#endif /* GRAFT_TYPES_H */

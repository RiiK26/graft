/*
 * gf_arena.c — fixed-buffer linear bump allocator with mark/restore support.
 *
 * Usage:
 *   Call gf_arena_init() with caller-owned memory, allocate with power-of-two
 *   alignment via gf_arena_alloc(), and reclaim temporary per-frame or per-glyph
 *   scratch space with gf_arena_mark() / gf_arena_restore(). Zero malloc/free.
 */

#include "graft/gf_types.h"

static bool gf_is_pow2(size_t x) { return x != 0 && (x & (x - 1)) == 0; }

gf_result gf_arena_init(gf_arena* arena, void* mem, size_t cap)
{
  if (!arena || (!mem && cap != 0)) {
    return GF_ERR_INVALID_ARG;
  }
  arena->base = (uint8_t*) mem;
  arena->cap  = cap;
  arena->used = 0;
  arena->peak = 0;
  return GF_OK;
}

void* gf_arena_alloc(gf_arena* arena, size_t size, size_t align)
{
  if (!arena || !arena->base || size == 0) {
    return NULL;
  }
  if (align == 0) {
    align = sizeof(void*);
  }
  if (!gf_is_pow2(align)) {
    return NULL;
  }

  uintptr_t base_addr = (uintptr_t) arena->base;
  if (arena->used > arena->cap) {
    return NULL;
  }
  uintptr_t cur     = base_addr + arena->used;
  uintptr_t mask    = (uintptr_t) (align - 1u);
  uintptr_t aligned = (cur + mask) & ~mask;
  if (aligned < cur) {
    return NULL; /* integer overflow */
  }
  size_t pad = (size_t) (aligned - cur);
  if (pad > arena->cap - arena->used) {
    return NULL;
  }
  if (size > arena->cap - arena->used - pad) {
    return NULL;
  }
  arena->used += pad + size;
  if (arena->used > arena->peak) {
    arena->peak = arena->used;
  }
  return (void*) aligned;
}

size_t gf_arena_mark(const gf_arena* arena) { return arena ? arena->used : 0; }

void gf_arena_restore(gf_arena* arena, size_t mark)
{
  if (!arena || mark > arena->used) {
    return;
  }
  arena->used = mark;
}

void gf_arena_reset(gf_arena* arena)
{
  if (!arena) {
    return;
  }
  arena->used = 0;
}

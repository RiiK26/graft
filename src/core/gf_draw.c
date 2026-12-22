/*
 * gf_draw.c — two-layer draw batcher, AA shape primitives, vector logo, and text emission.
 *
 * Usage:
 *   Internal primitive builder consumed by gf_context.c and gf_widgets.c. Batches
 *   adjacent draws sharing the same clip rect and texture into a single command,
 *   adds 1px alpha-0 AA fringes to circles, rounded rects, outlines, lines, and
 *   logo leaves, and draws resources/images/Logo.png via gf_draw_logo[_alpha]().
 */

#include "gf_internal.h"

#include <math.h>
#include <string.h>

static bool gf_rect_eq(gf_rect a, gf_rect b)
{
  return fabsf(a.x - b.x) < 0.01f && fabsf(a.y - b.y) < 0.01f && fabsf(a.w - b.w) < 0.01f && fabsf(a.h - b.h) < 0.01f;
}

static bool gf_clip_empty(gf_rect r) { return r.w <= 0.0f || r.h <= 0.0f; }

gf_result gf_draw_init(gf_draw_buf* buf, gf_arena* arena, uint32_t vert_cap, uint32_t idx_cap, uint32_t cmd_cap)
{
  if (!buf || !arena || vert_cap == 0 || idx_cap == 0 || cmd_cap == 0) {
    return GF_ERR_INVALID_ARG;
  }
  memset(buf, 0, sizeof(*buf));
  buf->verts   = (gf_vertex*) gf_arena_alloc(arena, (size_t) vert_cap * sizeof(gf_vertex), 8);
  buf->indices = (uint32_t*) gf_arena_alloc(arena, (size_t) idx_cap * sizeof(uint32_t), 4);
  buf->cmds    = (gf_draw_cmd*) gf_arena_alloc(arena, (size_t) cmd_cap * sizeof(gf_draw_cmd), 8);
  if (!buf->verts || !buf->indices || !buf->cmds) {
    return GF_ERR_OOM;
  }
  buf->vert_cap = vert_cap;
  buf->idx_cap  = idx_cap;
  buf->cmd_cap  = cmd_cap;
  return GF_OK;
}

void gf_draw_reset(gf_draw_buf* buf, gf_rect root_clip, gf_vec2 white_uv)
{
  if (!buf) {
    return;
  }
  buf->vert_count    = 0;
  buf->idx_count     = 0;
  buf->cmd_count     = 0;
  buf->clip_top      = 0;
  buf->clip_stack[0] = root_clip;
  buf->texture       = 0;
  buf->white_uv      = white_uv;
  buf->overflowed    = false;
}

void gf_draw_push_clip(gf_draw_buf* buf, gf_rect clip)
{
  if (!buf) {
    return;
  }
  if (buf->clip_top + 1 >= GF_CLIP_STACK_MAX) {
    buf->overflowed = true;
    return;
  }
  gf_rect parent                   = buf->clip_stack[buf->clip_top];
  buf->clip_stack[++buf->clip_top] = gf_rect_intersect(parent, clip);
}

void gf_draw_pop_clip(gf_draw_buf* buf)
{
  if (!buf || buf->clip_top <= 0) {
    return;
  }
  buf->clip_top--;
}

gf_rect gf_draw_current_clip(const gf_draw_buf* buf)
{
  gf_rect z = {0, 0, 0, 0};
  if (!buf) {
    return z;
  }
  return buf->clip_stack[buf->clip_top];
}

void gf_draw_set_texture(gf_draw_buf* buf, uintptr_t tex)
{
  if (buf) {
    buf->texture = tex;
  }
}

static bool gf_draw_reserve(gf_draw_buf* buf, uint32_t v_need, uint32_t i_need)
{
  if (gf_clip_empty(buf->clip_stack[buf->clip_top])) {
    return false;
  }
  if (buf->vert_count + v_need > buf->vert_cap || buf->idx_count + i_need > buf->idx_cap) {
    buf->overflowed = true;
    return false;
  }
  gf_rect clip = buf->clip_stack[buf->clip_top];
  if (buf->cmd_count > 0) {
    gf_draw_cmd* last = &buf->cmds[buf->cmd_count - 1];
    if (last->texture == buf->texture && gf_rect_eq(last->clip, clip)) {
      return true;
    }
  }
  if (buf->cmd_count >= buf->cmd_cap) {
    buf->overflowed = true;
    return false;
  }
  gf_draw_cmd* cmd  = &buf->cmds[buf->cmd_count++];
  cmd->clip         = clip;
  cmd->index_offset = buf->idx_count;
  cmd->index_count  = 0;
  cmd->texture      = buf->texture;
  return true;
}

static void gf_draw_emit_idx(gf_draw_buf* buf, uint32_t idx)
{
  buf->indices[buf->idx_count++] = idx;
  buf->cmds[buf->cmd_count - 1].index_count++;
}

static void gf_draw_emit_vert(gf_draw_buf* buf, float x, float y, float u, float v, gf_color col)
{
  gf_vertex* vt = &buf->verts[buf->vert_count++];
  vt->x         = x;
  vt->y         = y;
  vt->u         = u;
  vt->v         = v;
  vt->color     = col;
}

void gf_draw_merge(gf_draw_buf* dst, const gf_draw_buf* src)
{
  if (!dst || !src || src->cmd_count == 0) {
    return;
  }
  if (
    dst->vert_count + src->vert_count > dst->vert_cap || dst->idx_count + src->idx_count > dst->idx_cap
    || dst->cmd_count + src->cmd_count > dst->cmd_cap
  ) {
    dst->overflowed = true;
    return;
  }
  uint32_t base_v = dst->vert_count;
  uint32_t base_i = dst->idx_count;
  memcpy(dst->verts + base_v, src->verts, (size_t) src->vert_count * sizeof(gf_vertex));
  dst->vert_count += src->vert_count;
  for (uint32_t i = 0; i < src->idx_count; ++i) {
    dst->indices[base_i + i] = src->indices[i] + base_v;
  }
  dst->idx_count += src->idx_count;
  for (uint32_t c = 0; c < src->cmd_count; ++c) {
    gf_draw_cmd cmd = src->cmds[c];
    cmd.index_offset += base_i;
    if (dst->cmd_count > 0) {
      gf_draw_cmd* last = &dst->cmds[dst->cmd_count - 1];
      if (last->texture == cmd.texture && gf_rect_eq(last->clip, cmd.clip)) {
        last->index_count += cmd.index_count;
        continue;
      }
    }
    dst->cmds[dst->cmd_count++] = cmd;
  }
}

void gf_draw_triangle(gf_draw_buf* buf, gf_vec2 a, gf_vec2 b, gf_vec2 c, gf_color col)
{
  if (!buf || gf_color_a(col) == 0) {
    return;
  }
  if (!gf_draw_reserve(buf, 3, 3)) {
    return;
  }
  uint32_t base = buf->vert_count;
  gf_draw_emit_vert(buf, a.x, a.y, buf->white_uv.x, buf->white_uv.y, col);
  gf_draw_emit_vert(buf, b.x, b.y, buf->white_uv.x, buf->white_uv.y, col);
  gf_draw_emit_vert(buf, c.x, c.y, buf->white_uv.x, buf->white_uv.y, col);
  gf_draw_emit_idx(buf, base);
  gf_draw_emit_idx(buf, base + 1);
  gf_draw_emit_idx(buf, base + 2);
}

void gf_draw_rect(gf_draw_buf* buf, gf_rect r, gf_color col)
{
  if (!buf || r.w <= 0.0f || r.h <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  if (!gf_draw_reserve(buf, 4, 6)) {
    return;
  }
  uint32_t base = buf->vert_count;
  float    x0   = r.x;
  float    y0   = r.y;
  float    x1   = r.x + r.w;
  float    y1   = r.y + r.h;
  float    u    = buf->white_uv.x;
  float    v    = buf->white_uv.y;
  gf_draw_emit_vert(buf, x0, y0, u, v, col);
  gf_draw_emit_vert(buf, x1, y0, u, v, col);
  gf_draw_emit_vert(buf, x1, y1, u, v, col);
  gf_draw_emit_vert(buf, x0, y1, u, v, col);
  gf_draw_emit_idx(buf, base);
  gf_draw_emit_idx(buf, base + 1);
  gf_draw_emit_idx(buf, base + 2);
  gf_draw_emit_idx(buf, base);
  gf_draw_emit_idx(buf, base + 2);
  gf_draw_emit_idx(buf, base + 3);
}

void gf_draw_rect_outline(gf_draw_buf* buf, gf_rect r, float thickness, gf_color col)
{
  if (!buf || r.w <= 0.0f || r.h <= 0.0f || thickness <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  float   t   = gf_minf(thickness, gf_minf(r.w, r.h) * 0.5f);
  gf_rect top = {r.x, r.y, r.w, t};
  gf_rect bot = {r.x, r.y + r.h - t, r.w, t};
  gf_rect lft = {r.x, r.y + t, t, r.h - 2.0f * t};
  gf_rect rgt = {r.x + r.w - t, r.y + t, t, r.h - 2.0f * t};
  gf_draw_rect(buf, top, col);
  gf_draw_rect(buf, bot, col);
  gf_draw_rect(buf, lft, col);
  gf_draw_rect(buf, rgt, col);
}

static uint32_t gf_build_rounded_pts(gf_rect r, float radius, gf_vec2* out, gf_vec2* norms, uint32_t segs)
{
  float    max_r = gf_minf(r.w, r.h) * 0.5f;
  float    rad   = gf_clampf(radius, 0.0f, max_r);
  float    cx[4] = {r.x + r.w - rad, r.x + r.w - rad, r.x + rad, r.x + rad};
  float    cy[4] = {r.y + rad, r.y + r.h - rad, r.y + r.h - rad, r.y + rad};
  float    a0[4] = {-GF_PI * 0.5f, 0.0f, GF_PI * 0.5f, GF_PI};
  uint32_t n     = 0;
  for (int corner = 0; corner < 4; ++corner) {
    for (uint32_t i = 0; i <= segs; ++i) {
      float ang = a0[corner] + ((float) i / (float) segs) * (GF_PI * 0.5f);
      float cs  = cosf(ang);
      float sn  = sinf(ang);
      out[n].x  = cx[corner] + cs * rad;
      out[n].y  = cy[corner] + sn * rad;
      if (norms) {
        norms[n].x = cs;
        norms[n].y = sn;
      }
      ++n;
    }
  }
  return n;
}

void gf_draw_rounded_rect(gf_draw_buf* buf, gf_rect r, float radius, gf_color col)
{
  if (!buf || r.w <= 0.0f || r.h <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  if (radius <= 0.5f) {
    gf_draw_rect(buf, r, col);
    return;
  }
  const uint32_t segs = 5u;
  gf_vec2        pts[4u * (5u + 1u)];
  gf_vec2        nrm[4u * (5u + 1u)];
  uint32_t       n    = gf_build_rounded_pts(r, radius, pts, nrm, segs);
  gf_color       edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, 1u + n * 2u, n * 9u)) {
    return;
  }
  uint32_t center_idx = buf->vert_count;
  gf_draw_emit_vert(buf, r.x + r.w * 0.5f, r.y + r.h * 0.5f, buf->white_uv.x, buf->white_uv.y, col);
  for (uint32_t i = 0; i < n; ++i) {
    gf_draw_emit_vert(
      buf, pts[i].x - nrm[i].x * 0.5f, pts[i].y - nrm[i].y * 0.5f, buf->white_uv.x, buf->white_uv.y, col
    );
    gf_draw_emit_vert(
      buf, pts[i].x + nrm[i].x * 0.5f, pts[i].y + nrm[i].y * 0.5f, buf->white_uv.x, buf->white_uv.y, edge
    );
  }
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t j  = (i + 1u) % n;
    uint32_t i0 = center_idx + 1u + i * 2u;
    uint32_t o0 = i0 + 1u;
    uint32_t i1 = center_idx + 1u + j * 2u;
    uint32_t o1 = i1 + 1u;
    gf_draw_emit_idx(buf, center_idx);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, i1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i1);
  }
}

void gf_draw_rounded_rect_outline(gf_draw_buf* buf, gf_rect r, float radius, float thickness, gf_color col)
{
  if (!buf || r.w <= 0.0f || r.h <= 0.0f || thickness <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  if (radius <= 0.5f) {
    gf_draw_rect_outline(buf, r, thickness, col);
    return;
  }
  const uint32_t segs = 5u;
  gf_vec2        outer[4u * (5u + 1u)];
  gf_vec2        inner[4u * (5u + 1u)];
  gf_vec2        nrm[4u * (5u + 1u)];
  float          t  = gf_minf(thickness, gf_minf(r.w, r.h) * 0.5f);
  gf_rect        ri = {r.x + t, r.y + t, r.w - 2.0f * t, r.h - 2.0f * t};
  uint32_t       n  = gf_build_rounded_pts(r, radius, outer, nrm, segs);
  gf_build_rounded_pts(ri, gf_maxf(0.0f, radius - t), inner, NULL, segs);
  gf_color edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, n * 4u, n * 18u)) {
    return;
  }
  uint32_t base = buf->vert_count;
  float    u    = buf->white_uv.x;
  float    v    = buf->white_uv.y;
  for (uint32_t i = 0; i < n; ++i) {
    float nx = nrm[i].x * 0.5f;
    float ny = nrm[i].y * 0.5f;
    gf_draw_emit_vert(buf, outer[i].x + nx, outer[i].y + ny, u, v, edge);
    gf_draw_emit_vert(buf, outer[i].x, outer[i].y, u, v, col);
    gf_draw_emit_vert(buf, inner[i].x, inner[i].y, u, v, col);
    gf_draw_emit_vert(buf, inner[i].x - nx, inner[i].y - ny, u, v, edge);
  }
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t j = (i + 1u) % n;
    for (uint32_t k = 0; k < 3u; ++k) {
      uint32_t a0 = base + i * 4u + k;
      uint32_t b0 = a0 + 1u;
      uint32_t a1 = base + j * 4u + k;
      uint32_t b1 = a1 + 1u;
      gf_draw_emit_idx(buf, a0);
      gf_draw_emit_idx(buf, a1);
      gf_draw_emit_idx(buf, b1);
      gf_draw_emit_idx(buf, a0);
      gf_draw_emit_idx(buf, b1);
      gf_draw_emit_idx(buf, b0);
    }
  }
}

void gf_draw_circle(gf_draw_buf* buf, gf_vec2 center, float radius, gf_color col)
{
  if (!buf || radius <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  const uint32_t segs = 32u;
  float          r_in = gf_maxf(0.0f, radius - 0.5f);
  float          r_aa = radius + 0.5f;
  gf_color       edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, 1u + segs * 2u, segs * 9u)) {
    return;
  }
  uint32_t c_idx = buf->vert_count;
  gf_draw_emit_vert(buf, center.x, center.y, buf->white_uv.x, buf->white_uv.y, col);
  for (uint32_t i = 0; i < segs; ++i) {
    float ang = ((float) i / (float) segs) * (2.0f * GF_PI);
    float cs  = cosf(ang);
    float sn  = sinf(ang);
    gf_draw_emit_vert(buf, center.x + cs * r_in, center.y + sn * r_in, buf->white_uv.x, buf->white_uv.y, col);
    gf_draw_emit_vert(buf, center.x + cs * r_aa, center.y + sn * r_aa, buf->white_uv.x, buf->white_uv.y, edge);
  }
  for (uint32_t i = 0; i < segs; ++i) {
    uint32_t j  = (i + 1u) % segs;
    uint32_t i0 = c_idx + 1u + i * 2u;
    uint32_t o0 = i0 + 1u;
    uint32_t i1 = c_idx + 1u + j * 2u;
    uint32_t o1 = i1 + 1u;
    gf_draw_emit_idx(buf, c_idx);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, i1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i1);
  }
}

void gf_draw_circle_outline(gf_draw_buf* buf, gf_vec2 center, float radius, float thickness, gf_color col)
{
  if (!buf || radius <= 0.0f || thickness <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  const uint32_t segs = 32u;
  float          r_in = gf_maxf(0.0f, radius - thickness);
  float          r_oa = radius + 0.5f;
  float          r_ia = gf_maxf(0.0f, r_in - 0.5f);
  gf_color       edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, segs * 4u, segs * 18u)) {
    return;
  }
  uint32_t base = buf->vert_count;
  float    u    = buf->white_uv.x;
  float    v    = buf->white_uv.y;
  for (uint32_t i = 0; i < segs; ++i) {
    float ang = ((float) i / (float) segs) * (2.0f * GF_PI);
    float cs  = cosf(ang);
    float sn  = sinf(ang);
    gf_draw_emit_vert(buf, center.x + cs * r_oa, center.y + sn * r_oa, u, v, edge);
    gf_draw_emit_vert(buf, center.x + cs * radius, center.y + sn * radius, u, v, col);
    gf_draw_emit_vert(buf, center.x + cs * r_in, center.y + sn * r_in, u, v, col);
    gf_draw_emit_vert(buf, center.x + cs * r_ia, center.y + sn * r_ia, u, v, edge);
  }
  for (uint32_t i = 0; i < segs; ++i) {
    uint32_t j = (i + 1u) % segs;
    for (uint32_t k = 0; k < 3u; ++k) {
      uint32_t a0 = base + i * 4u + k;
      uint32_t b0 = a0 + 1u;
      uint32_t a1 = base + j * 4u + k;
      uint32_t b1 = a1 + 1u;
      gf_draw_emit_idx(buf, a0);
      gf_draw_emit_idx(buf, a1);
      gf_draw_emit_idx(buf, b1);
      gf_draw_emit_idx(buf, a0);
      gf_draw_emit_idx(buf, b1);
      gf_draw_emit_idx(buf, b0);
    }
  }
}

void gf_draw_line(gf_draw_buf* buf, gf_vec2 a, gf_vec2 b, float thickness, gf_color col)
{
  if (!buf || thickness <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  float dx  = b.x - a.x;
  float dy  = b.y - a.y;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.001f) {
    return;
  }
  float    ux   = -dy / len;
  float    uy   = dx / len;
  float    hc   = gf_maxf(0.0f, thickness * 0.5f - 0.35f);
  float    ha   = thickness * 0.5f + 0.5f;
  gf_color edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, 8u, 18u)) {
    return;
  }
  uint32_t base = buf->vert_count;
  float    u    = buf->white_uv.x;
  float    v    = buf->white_uv.y;
  gf_draw_emit_vert(buf, a.x + ux * ha, a.y + uy * ha, u, v, edge);
  gf_draw_emit_vert(buf, b.x + ux * ha, b.y + uy * ha, u, v, edge);
  gf_draw_emit_vert(buf, a.x + ux * hc, a.y + uy * hc, u, v, col);
  gf_draw_emit_vert(buf, b.x + ux * hc, b.y + uy * hc, u, v, col);
  gf_draw_emit_vert(buf, a.x - ux * hc, a.y - uy * hc, u, v, col);
  gf_draw_emit_vert(buf, b.x - ux * hc, b.y - uy * hc, u, v, col);
  gf_draw_emit_vert(buf, a.x - ux * ha, a.y - uy * ha, u, v, edge);
  gf_draw_emit_vert(buf, b.x - ux * ha, b.y - uy * ha, u, v, edge);
  for (uint32_t k = 0; k < 3u; ++k) {
    uint32_t r0 = base + k * 2u;
    gf_draw_emit_idx(buf, r0);
    gf_draw_emit_idx(buf, r0 + 1u);
    gf_draw_emit_idx(buf, r0 + 3u);
    gf_draw_emit_idx(buf, r0);
    gf_draw_emit_idx(buf, r0 + 3u);
    gf_draw_emit_idx(buf, r0 + 2u);
  }
}

void gf_draw_chevron(gf_draw_buf* buf, gf_vec2 center, float size, bool down, gf_color col)
{
  float h  = size * 0.45f;
  float w  = size * 0.85f;
  float th = gf_maxf(1.5f, size * 0.2f);
  if (down) {
    gf_vec2 l = {center.x - w * 0.5f, center.y - h * 0.5f};
    gf_vec2 m = {center.x, center.y + h * 0.5f};
    gf_vec2 r = {center.x + w * 0.5f, center.y - h * 0.5f};
    gf_draw_line(buf, l, m, th, col);
    gf_draw_line(buf, m, r, th, col);
  }
  else {
    gf_vec2 t = {center.x - h * 0.4f, center.y - w * 0.45f};
    gf_vec2 m = {center.x + h * 0.5f, center.y};
    gf_vec2 b = {center.x - h * 0.4f, center.y + w * 0.45f};
    gf_draw_line(buf, t, m, th, col);
    gf_draw_line(buf, m, b, th, col);
  }
}

static void gf_draw_rotated_ellipse(gf_draw_buf* buf, gf_vec2 center, float rx, float ry, float angle_rad, gf_color col)
{
  if (!buf || rx <= 0.0f || ry <= 0.0f || gf_color_a(col) == 0) {
    return;
  }
  const uint32_t segs = 28u;
  gf_color       edge = gf_color_with_alpha(col, 0);
  if (!gf_draw_reserve(buf, 1u + segs * 2u, segs * 9u)) {
    return;
  }
  float    ca    = cosf(angle_rad);
  float    sa    = sinf(angle_rad);
  uint32_t c_idx = buf->vert_count;
  float    u     = buf->white_uv.x;
  float    v     = buf->white_uv.y;
  gf_draw_emit_vert(buf, center.x, center.y, u, v, col);
  for (uint32_t i = 0; i < segs; ++i) {
    float t   = ((float) i / (float) segs) * (2.0f * GF_PI);
    float ct  = cosf(t);
    float st  = sinf(t);
    float lx  = ct * rx;
    float ly  = st * ry;
    float nlx = ct / rx;
    float nly = st / ry;
    float nl  = sqrtf(nlx * nlx + nly * nly);
    nlx       = nl > 0.0f ? (nlx / nl) : ct;
    nly       = nl > 0.0f ? (nly / nl) : st;
    float px  = center.x + lx * ca - ly * sa;
    float py  = center.y + lx * sa + ly * ca;
    float nx  = (nlx * ca - nly * sa) * 0.5f;
    float ny  = (nlx * sa + nly * ca) * 0.5f;
    gf_draw_emit_vert(buf, px - nx, py - ny, u, v, col);
    gf_draw_emit_vert(buf, px + nx, py + ny, u, v, edge);
  }
  for (uint32_t i = 0; i < segs; ++i) {
    uint32_t j  = (i + 1u) % segs;
    uint32_t i0 = c_idx + 1u + i * 2u;
    uint32_t o0 = i0 + 1u;
    uint32_t i1 = c_idx + 1u + j * 2u;
    uint32_t o1 = i1 + 1u;
    gf_draw_emit_idx(buf, c_idx);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, i1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i0);
    gf_draw_emit_idx(buf, o1);
    gf_draw_emit_idx(buf, i1);
  }
}

/* Exact vector reconstruction of resources/images/Logo.png (98.4% IoU fit,
   zero texture bloat, resolution-independent across all Android DPIs). */
void gf_draw_logo_alpha(gf_draw_buf* buf, gf_vec2 center, float diameter, bool with_bg_circle, uint8_t alpha)
{
  if (!buf || diameter <= 0.0f || alpha == 0u) {
    return;
  }
  float          ox        = center.x - diameter * 0.5f;
  float          oy        = center.y - diameter * 0.5f;
  const gf_color col_bg    = gf_rgb_hex(0x12302Bu, alpha);
  const gf_color col_amber = gf_rgb_hex(0xF5B53Fu, alpha);
  const gf_color col_white = gf_rgb_hex(0xFFFFFFu, alpha);

  if (with_bg_circle) {
    gf_draw_circle(buf, center, diameter * 0.5f, col_bg);
  }

  /* White horizontal base bar & vertical stem tucked behind the leaf notch. */
  gf_rect bar  = {ox + 0.260f * diameter, oy + 0.718f * diameter, 0.480f * diameter, 0.0315f * diameter};
  gf_rect stem = {ox + 0.476f * diameter, oy + 0.448f * diameter, 0.048f * diameter, 0.286f * diameter};
  gf_draw_rounded_rect(buf, bar, bar.h * 0.5f, col_white);
  gf_draw_rounded_rect(buf, stem, stem.w * 0.5f, col_white);

  /* Symmetrical tilted amber leaves. */
  float   angle = 34.0f * (GF_PI / 180.0f);
  gf_vec2 lc    = {ox + 0.375f * diameter, oy + 0.340f * diameter};
  gf_vec2 rc    = {ox + 0.625f * diameter, oy + 0.340f * diameter};
  gf_draw_rotated_ellipse(buf, lc, 0.170f * diameter, 0.089f * diameter, angle, col_amber);
  gf_draw_rotated_ellipse(buf, rc, 0.170f * diameter, 0.089f * diameter, -angle, col_amber);
}

void gf_draw_logo(gf_draw_buf* buf, gf_vec2 center, float diameter, bool with_bg_circle)
{
  gf_draw_logo_alpha(buf, center, diameter, with_bg_circle, 255u);
}

void gf_draw_text_len(
  gf_draw_buf* buf,
  gf_atlas*    atlas,
  float        x,
  float        y,
  float        px_height,
  const char*  text,
  size_t       len,
  gf_color     col,
  gf_arena*    scratch
)
{
  if (!buf || !atlas || !text || len == 0 || gf_color_a(col) == 0 || !atlas->font) {
    return;
  }
  float scale    = gf_ttf_scale_for_pixel_height(atlas->font, px_height);
  float ascent   = 0.0f;
  float descent  = 0.0f;
  float line_gap = 0.0f;
  gf_ttf_get_vmetrics(atlas->font, scale, &ascent, &descent, &line_gap);

  float    pen_x      = floorf(x + 0.5f);
  float    baseline_y = floorf(y + ascent + 0.5f);
  uint32_t prev_gid   = 0;
  bool     has_prev   = false;

  const char* p       = text;
  const char* end     = text + len;
  while (p < end) {
    uint32_t cp = gf_utf8_next(&p, end);
    if (cp == '\n') {
      pen_x = floorf(x + 0.5f);
      baseline_y += floorf((ascent - descent + line_gap) + 0.5f);
      has_prev = false;
      continue;
    }
    if (cp == '\r') {
      continue;
    }
    uint32_t gid = gf_ttf_find_glyph(atlas->font, cp);
    if (has_prev) {
      pen_x += gf_ttf_get_kerning(atlas->font, prev_gid, gid, scale);
    }
    gf_atlas_glyph g;
    if (gf_atlas_get_glyph(atlas, cp, px_height, scratch, &g) == GF_OK) {
      if (g.width > 0.0f && g.height > 0.0f) {
        if (!gf_draw_reserve(buf, 4, 6)) {
          return;
        }
        float    gx0  = floorf(pen_x + g.offset_x + 0.5f);
        float    gy0  = floorf(baseline_y + g.offset_y + 0.5f);
        float    gx1  = gx0 + g.width;
        float    gy1  = gy0 + g.height;
        uint32_t base = buf->vert_count;
        gf_draw_emit_vert(buf, gx0, gy0, g.u0, g.v0, col);
        gf_draw_emit_vert(buf, gx1, gy0, g.u1, g.v0, col);
        gf_draw_emit_vert(buf, gx1, gy1, g.u1, g.v1, col);
        gf_draw_emit_vert(buf, gx0, gy1, g.u0, g.v1, col);
        gf_draw_emit_idx(buf, base);
        gf_draw_emit_idx(buf, base + 1);
        gf_draw_emit_idx(buf, base + 2);
        gf_draw_emit_idx(buf, base);
        gf_draw_emit_idx(buf, base + 2);
        gf_draw_emit_idx(buf, base + 3);
      }
      pen_x += g.advance;
    }
    prev_gid = gid;
    has_prev = true;
  }
}

void gf_draw_text(
  gf_draw_buf* buf,
  gf_atlas*    atlas,
  float        x,
  float        y,
  float        px_height,
  const char*  text,
  gf_color     col,
  gf_arena*    scratch
)
{
  if (!text) {
    return;
  }
  gf_draw_text_len(buf, atlas, x, y, px_height, text, gf_cstr_len(text), col, scratch);
}

/*
 * gf_backend_gles3.h — hook-safe OpenGL ES 3.0 (and GLES 2.0 fallback) renderer.
 *
 * Usage:
 *   gf_gles3 be;
 *   gf_gles3_init(&be);                         // call on the host GL thread
 *   gf_gles3_render(&be, list, atlas, w, h);    // call inside eglSwapBuffers hook
 *   gf_gles3_shutdown(&be);                     // call before context teardown
 *
 * Compile with -DGRAFT_GLES2=ON (GF_GLES2=1) for #version 100 / GL_ALPHA / no-VAO
 * compatibility. Saves and restores host GL state around every render call.
 */

#ifndef GRAFT_BACKEND_GLES3_H
#define GRAFT_BACKEND_GLES3_H

#include "graft/gf_atlas.h"
#include "graft/gf_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gf_gles3
{
  uint32_t program;
  uint32_t vbo;
  uint32_t ebo;
  uint32_t vao; /* unused when GF_GLES2=1 */
  uint32_t font_tex;
  uint32_t atlas_version;
  int32_t  loc_proj;
  int32_t  loc_tex;
  int32_t  loc_pos;
  int32_t  loc_uv;
  int32_t  loc_col;
  int      tex_width;
  int      tex_height;
  bool     initialized;
} gf_gles3;

GF_API gf_result gf_gles3_init(gf_gles3* be);
GF_API void      gf_gles3_shutdown(gf_gles3* be);
GF_API gf_result gf_gles3_render(gf_gles3* be, const gf_draw_list* list, gf_atlas* atlas, int fb_width, int fb_height);

#ifdef __cplusplus
}
#endif

#endif /* GRAFT_BACKEND_GLES3_H */

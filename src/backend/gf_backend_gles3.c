/*
 * gf_backend_gles3.c — hook-safe OpenGL ES 3.0 / 2.0 draw-command renderer.
 *
 * Usage:
 *   Initialize once on the target GL thread with gf_gles3_init(), invoke
 *   gf_gles3_render() inside the host app's eglSwapBuffers hook, and clean up
 *   with gf_gles3_shutdown(). Sets and restores GL_UNPACK_ALIGNMENT = 1 for R8/ALPHA
 *   atlas uploads and restores host program, VAO, buffers, blend, scissor, and
 *   viewport state after every frame. Build with -DGRAFT_GLES2=ON for GLES 2.0.
 */

#include "graft/gf_backend_gles3.h"

#include <stddef.h>
#include <string.h>

#if defined(GF_GLES2)
  #include <GLES2/gl2.h>
#else
  #include <GLES3/gl3.h>
#endif

typedef struct gf_gl_state
{
  GLint     program;
  GLint     active_tex;
  GLint     tex_2d;
  GLint     sampler;
  GLint     array_buf;
  GLint     elem_buf;
  GLint     vao;
  GLint     viewport[4];
  GLint     scissor_box[4];
  GLint     blend_src_rgb;
  GLint     blend_dst_rgb;
  GLint     blend_src_alpha;
  GLint     blend_dst_alpha;
  GLint     blend_eq_rgb;
  GLint     blend_eq_alpha;
  GLint     unpack_align;
  GLboolean color_mask[4];
  GLboolean en_blend;
  GLboolean en_scissor;
  GLboolean en_cull;
  GLboolean en_depth;
  GLboolean en_stencil;
} gf_gl_state;

static void gf_gl_save_state(gf_gl_state* s)
{
  glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
  glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active_tex);
  glActiveTexture(GL_TEXTURE0);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->tex_2d);
#if !defined(GF_GLES2)
  glGetIntegerv(GL_SAMPLER_BINDING, &s->sampler);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s->vao);
#else
  s->sampler = 0;
  s->vao     = 0;
#endif
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->array_buf);
  glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &s->elem_buf);
  glGetIntegerv(GL_VIEWPORT, s->viewport);
  glGetIntegerv(GL_SCISSOR_BOX, s->scissor_box);
  glGetIntegerv(GL_BLEND_SRC_RGB, &s->blend_src_rgb);
  glGetIntegerv(GL_BLEND_DST_RGB, &s->blend_dst_rgb);
  glGetIntegerv(GL_BLEND_SRC_ALPHA, &s->blend_src_alpha);
  glGetIntegerv(GL_BLEND_DST_ALPHA, &s->blend_dst_alpha);
  glGetIntegerv(GL_BLEND_EQUATION_RGB, &s->blend_eq_rgb);
  glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &s->blend_eq_alpha);
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &s->unpack_align);
  glGetBooleanv(GL_COLOR_WRITEMASK, s->color_mask);
  s->en_blend   = glIsEnabled(GL_BLEND);
  s->en_scissor = glIsEnabled(GL_SCISSOR_TEST);
  s->en_cull    = glIsEnabled(GL_CULL_FACE);
  s->en_depth   = glIsEnabled(GL_DEPTH_TEST);
  s->en_stencil = glIsEnabled(GL_STENCIL_TEST);
}

static void gf_gl_restore_state(const gf_gl_state* s)
{
  glUseProgram((GLuint) s->program);
#if !defined(GF_GLES2)
  glBindSampler(0, (GLuint) s->sampler);
  glBindVertexArray((GLuint) s->vao);
#endif
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, (GLuint) s->tex_2d);
  glActiveTexture((GLenum) s->active_tex);
  glBindBuffer(GL_ARRAY_BUFFER, (GLuint) s->array_buf);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint) s->elem_buf);
  glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
  glScissor(s->scissor_box[0], s->scissor_box[1], s->scissor_box[2], s->scissor_box[3]);
  glBlendEquationSeparate((GLenum) s->blend_eq_rgb, (GLenum) s->blend_eq_alpha);
  glBlendFuncSeparate(
    (GLenum) s->blend_src_rgb, (GLenum) s->blend_dst_rgb, (GLenum) s->blend_src_alpha, (GLenum) s->blend_dst_alpha
  );
  glPixelStorei(GL_UNPACK_ALIGNMENT, s->unpack_align);
  glColorMask(s->color_mask[0], s->color_mask[1], s->color_mask[2], s->color_mask[3]);
  if (s->en_blend) {
    glEnable(GL_BLEND);
  }
  else {
    glDisable(GL_BLEND);
  }
  if (s->en_scissor) {
    glEnable(GL_SCISSOR_TEST);
  }
  else {
    glDisable(GL_SCISSOR_TEST);
  }
  if (s->en_cull) {
    glEnable(GL_CULL_FACE);
  }
  else {
    glDisable(GL_CULL_FACE);
  }
  if (s->en_depth) {
    glEnable(GL_DEPTH_TEST);
  }
  else {
    glDisable(GL_DEPTH_TEST);
  }
  if (s->en_stencil) {
    glEnable(GL_STENCIL_TEST);
  }
  else {
    glDisable(GL_STENCIL_TEST);
  }
}

#if defined(GF_GLES2)
static const char* GF_VERT_SRC = "#version 100\n"
                                 "uniform mat4 u_proj;\n"
                                 "attribute vec2 a_pos;\n"
                                 "attribute vec2 a_uv;\n"
                                 "attribute vec4 a_col;\n"
                                 "varying vec2 v_uv;\n"
                                 "varying vec4 v_col;\n"
                                 "void main() {\n"
                                 "  v_uv = a_uv;\n"
                                 "  v_col = a_col;\n"
                                 "  gl_Position = u_proj * vec4(a_pos, 0.0, 1.0);\n"
                                 "}\n";

static const char* GF_FRAG_SRC = "#version 100\n"
                                 "precision mediump float;\n"
                                 "uniform sampler2D u_tex;\n"
                                 "varying vec2 v_uv;\n"
                                 "varying vec4 v_col;\n"
                                 "void main() {\n"
                                 "  float a = texture2D(u_tex, v_uv).a;\n"
                                 "  gl_FragColor = vec4(v_col.rgb, v_col.a * a);\n"
                                 "}\n";
#else
static const char* GF_VERT_SRC = "#version 300 es\n"
                                 "uniform mat4 u_proj;\n"
                                 "layout(location = 0) in vec2 a_pos;\n"
                                 "layout(location = 1) in vec2 a_uv;\n"
                                 "layout(location = 2) in vec4 a_col;\n"
                                 "out vec2 v_uv;\n"
                                 "out vec4 v_col;\n"
                                 "void main() {\n"
                                 "  v_uv = a_uv;\n"
                                 "  v_col = a_col;\n"
                                 "  gl_Position = u_proj * vec4(a_pos, 0.0, 1.0);\n"
                                 "}\n";

static const char* GF_FRAG_SRC = "#version 300 es\n"
                                 "precision mediump float;\n"
                                 "uniform sampler2D u_tex;\n"
                                 "in vec2 v_uv;\n"
                                 "in vec4 v_col;\n"
                                 "out vec4 out_col;\n"
                                 "void main() {\n"
                                 "  float a = texture(u_tex, v_uv).r;\n"
                                 "  out_col = vec4(v_col.rgb, v_col.a * a);\n"
                                 "}\n";
#endif

static GLuint gf_compile_shader(GLenum type, const char* src)
{
  GLuint sh = glCreateShader(type);
  if (sh == 0) {
    return 0;
  }
  glShaderSource(sh, 1, &src, NULL);
  glCompileShader(sh);
  GLint ok = GL_FALSE;
  glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glDeleteShader(sh);
    return 0;
  }
  return sh;
}

gf_result gf_gles3_init(gf_gles3* be)
{
  if (!be) {
    return GF_ERR_INVALID_ARG;
  }
  memset(be, 0, sizeof(*be));

  GLuint vs = gf_compile_shader(GL_VERTEX_SHADER, GF_VERT_SRC);
  GLuint fs = gf_compile_shader(GL_FRAGMENT_SHADER, GF_FRAG_SRC);
  if (!vs || !fs) {
    if (vs) {
      glDeleteShader(vs);
    }
    if (fs) {
      glDeleteShader(fs);
    }
    return GF_ERR_BAD_FORMAT;
  }

  GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
#if defined(GF_GLES2)
  glBindAttribLocation(prog, 0, "a_pos");
  glBindAttribLocation(prog, 1, "a_uv");
  glBindAttribLocation(prog, 2, "a_col");
#endif
  glLinkProgram(prog);
  glDeleteShader(vs);
  glDeleteShader(fs);

  GLint linked = GL_FALSE;
  glGetProgramiv(prog, GL_LINK_STATUS, &linked);
  if (!linked) {
    glDeleteProgram(prog);
    return GF_ERR_BAD_FORMAT;
  }

  be->program  = prog;
  be->loc_proj = glGetUniformLocation(prog, "u_proj");
  be->loc_tex  = glGetUniformLocation(prog, "u_tex");
  be->loc_pos  = 0;
  be->loc_uv   = 1;
  be->loc_col  = 2;

  GLuint vbo   = 0;
  GLuint ebo   = 0;
  GLuint tex   = 0;
  glGenBuffers(1, &vbo);
  glGenBuffers(1, &ebo);
  glGenTextures(1, &tex);
  be->vbo        = vbo;
  be->ebo        = ebo;
  be->font_tex   = tex;

  GLint prev_vao = 0;
  GLint prev_ab  = 0;
  GLint prev_eb  = 0;
  GLint prev_tex = 0;
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_ab);
  glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev_eb);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);

#if !defined(GF_GLES2)
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
  GLuint vao = 0;
  glGenVertexArrays(1, &vao);
  be->vao = vao;
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, (GLsizei) sizeof(gf_vertex), (const void*) offsetof(gf_vertex, x));
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, (GLsizei) sizeof(gf_vertex), (const void*) offsetof(gf_vertex, u));
  glVertexAttribPointer(
    2, 4, GL_UNSIGNED_BYTE, GL_TRUE, (GLsizei) sizeof(gf_vertex), (const void*) offsetof(gf_vertex, color)
  );
  glBindVertexArray((GLuint) prev_vao);
#else
  (void) prev_vao;
#endif

  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, (GLuint) prev_tex);
  glBindBuffer(GL_ARRAY_BUFFER, (GLuint) prev_ab);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint) prev_eb);

  be->initialized = true;
  return GF_OK;
}

void gf_gles3_shutdown(gf_gles3* be)
{
  if (!be || !be->initialized) {
    return;
  }
  if (be->font_tex) {
    GLuint t = be->font_tex;
    glDeleteTextures(1, &t);
  }
  if (be->vbo) {
    GLuint b = be->vbo;
    glDeleteBuffers(1, &b);
  }
  if (be->ebo) {
    GLuint b = be->ebo;
    glDeleteBuffers(1, &b);
  }
#if !defined(GF_GLES2)
  if (be->vao) {
    GLuint v = be->vao;
    glDeleteVertexArrays(1, &v);
  }
#endif
  if (be->program) {
    glDeleteProgram(be->program);
  }
  memset(be, 0, sizeof(*be));
}

static void gf_upload_atlas_if_needed(gf_gles3* be, gf_atlas* atlas)
{
  if (!atlas || !atlas->pixels || atlas->width <= 0 || atlas->height <= 0) {
    return;
  }
  bool full_reupload =
    (be->tex_width != atlas->width || be->tex_height != atlas->height || be->atlas_version != atlas->version);
  if (!full_reupload && !atlas->dirty) {
    return;
  }

  glBindTexture(GL_TEXTURE_2D, be->font_tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

#if defined(GF_GLES2)
  const GLint  internal_fmt = GL_ALPHA;
  const GLenum fmt          = GL_ALPHA;
#else
  const GLint  internal_fmt = GL_R8;
  const GLenum fmt          = GL_RED;
#endif

  if (full_reupload) {
    glTexImage2D(GL_TEXTURE_2D, 0, internal_fmt, atlas->width, atlas->height, 0, fmt, GL_UNSIGNED_BYTE, atlas->pixels);
    be->tex_width     = atlas->width;
    be->tex_height    = atlas->height;
    be->atlas_version = atlas->version;
  }
  else if (atlas->dirty_y1 > atlas->dirty_y0) {
    int            y0      = atlas->dirty_y0;
    int            h       = atlas->dirty_y1 - y0;
    const uint8_t* row_ptr = atlas->pixels + (size_t) y0 * (size_t) atlas->width;
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y0, atlas->width, h, fmt, GL_UNSIGNED_BYTE, row_ptr);
  }
  gf_atlas_clear_dirty(atlas);
}

gf_result gf_gles3_render(gf_gles3* be, const gf_draw_list* list, gf_atlas* atlas, int fb_width, int fb_height)
{
  if (!be || !be->initialized || !list || fb_width <= 0 || fb_height <= 0) {
    return GF_ERR_INVALID_ARG;
  }
  if (list->cmd_count == 0 || list->vertex_count == 0 || list->index_count == 0) {
    return GF_OK;
  }

  gf_gl_state saved;
  gf_gl_save_state(&saved);

  glActiveTexture(GL_TEXTURE0);
#if !defined(GF_GLES2)
  glBindSampler(0, 0);
#endif
  gf_upload_atlas_if_needed(be, atlas);

  glDisable(GL_CULL_FACE);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_STENCIL_TEST);
  glEnable(GL_SCISSOR_TEST);
  glEnable(GL_BLEND);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glViewport(0, 0, fb_width, fb_height);

  float       L         = 0.0f;
  float       R         = (float) fb_width;
  float       T         = 0.0f;
  float       B         = (float) fb_height;
  const float ortho[16] = {2.0f / (R - L), 0.0f, 0.0f, 0.0f,  0.0f, 2.0f / (T - B),    0.0f,
                           0.0f,           0.0f, 0.0f, -1.0f, 0.0f, (R + L) / (L - R), (T + B) / (B - T),
                           0.0f,           1.0f};

  glUseProgram(be->program);
  glUniformMatrix4fv(be->loc_proj, 1, GL_FALSE, ortho);
  glUniform1i(be->loc_tex, 0);

#if !defined(GF_GLES2)
  glBindVertexArray(be->vao);
#endif
  glBindBuffer(GL_ARRAY_BUFFER, be->vbo);
  glBufferData(
    GL_ARRAY_BUFFER, (GLsizeiptr) ((size_t) list->vertex_count * sizeof(gf_vertex)), list->vertices, GL_STREAM_DRAW
  );
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, be->ebo);
  glBufferData(
    GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr) ((size_t) list->index_count * sizeof(uint32_t)), list->indices, GL_STREAM_DRAW
  );

#if defined(GF_GLES2)
  glEnableVertexAttribArray((GLuint) be->loc_pos);
  glEnableVertexAttribArray((GLuint) be->loc_uv);
  glEnableVertexAttribArray((GLuint) be->loc_col);
  glVertexAttribPointer(
    (GLuint) be->loc_pos, 2, GL_FLOAT, GL_FALSE, (GLsizei) sizeof(gf_vertex), (const void*) offsetof(gf_vertex, x)
  );
  glVertexAttribPointer(
    (GLuint) be->loc_uv, 2, GL_FLOAT, GL_FALSE, (GLsizei) sizeof(gf_vertex), (const void*) offsetof(gf_vertex, u)
  );
  glVertexAttribPointer(
    (GLuint) be->loc_col, 4, GL_UNSIGNED_BYTE, GL_TRUE, (GLsizei) sizeof(gf_vertex),
    (const void*) offsetof(gf_vertex, color)
  );
#endif

  GLuint bound_tex = 0;
  for (uint32_t i = 0; i < list->cmd_count; ++i) {
    const gf_draw_cmd* cmd = &list->cmds[i];
    if (cmd->index_count == 0) {
      continue;
    }
    int cx = (int) cmd->clip.x;
    int cy = (int) cmd->clip.y;
    int cw = (int) (cmd->clip.x + cmd->clip.w + 0.5f) - cx;
    int ch = (int) (cmd->clip.y + cmd->clip.h + 0.5f) - cy;
    if (cx < 0) {
      cw += cx;
      cx = 0;
    }
    if (cy < 0) {
      ch += cy;
      cy = 0;
    }
    if (cx + cw > fb_width) {
      cw = fb_width - cx;
    }
    if (cy + ch > fb_height) {
      ch = fb_height - cy;
    }
    if (cw <= 0 || ch <= 0) {
      continue;
    }
    glScissor(cx, fb_height - (cy + ch), cw, ch);

    GLuint want_tex = cmd->texture ? (GLuint) cmd->texture : be->font_tex;
    if (want_tex != bound_tex) {
      glBindTexture(GL_TEXTURE_2D, want_tex);
      bound_tex = want_tex;
    }
    /* Note: on GLES 2.0 this relies on OES_element_index_uint (standard on Android GLES2 GPUs). */
    const void* idx_ptr = (const void*) ((uintptr_t) cmd->index_offset * sizeof(uint32_t));
    glDrawElements(GL_TRIANGLES, (GLsizei) cmd->index_count, GL_UNSIGNED_INT, idx_ptr);
  }

  gf_gl_restore_state(&saved);
  return GF_OK;
}

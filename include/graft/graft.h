/*
 * graft.h — single umbrella header for the graft overlay GUI library.
 *
 * Usage:
 *   #include "graft/graft.h"
 *
 * Typical frame inside an Android eglSwapBuffers hook:
 *   gf_begin_frame(ctx, dt_sec);
 *   if (gf_floating_bubble(ctx, "toggle", &bx, &by, 46.0f, NULL)) {
 *     menu_open = !menu_open;
 *   }
 *   if (menu_open && gf_begin_panel(ctx, "graft", &px, &py, 320.0f, 520.0f)) {
 *     gf_toggle(ctx, "Feature", &enabled);
 *     gf_end_panel(ctx);
 *   }
 *   const gf_draw_list* dl = gf_end_frame(ctx);
 *   gf_gles3_render(&renderer, dl, gf_get_atlas(ctx), fb_w, fb_h);
 *
 * Link against graft_core (+ graft_backend_gles3 for GLES), or libgraft.so.
 */

#ifndef GRAFT_H
#define GRAFT_H

#define GF_VERSION_MAJOR 0
#define GF_VERSION_MINOR 1
#define GF_VERSION_PATCH 0

#include "graft/gf_types.h"
#include "graft/gf_ttf.h"
#include "graft/gf_atlas.h"
#include "graft/gf_ui.h"
#include "graft/gf_backend_gles3.h"

#endif /* GRAFT_H */

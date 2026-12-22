> **Usage:** Step-by-step guide for embedding `graft` into an existing Android mod library (`eglSwapBuffers` hook, touch capture, keyboard input, rotation/DPI, and thread safety).

# Android Mod Integration Guide

Your mod owns its hooks and feature state; `graft` draws the floating overlay and mutates pointers to that state each frame.

## 1. Link `graft`

Either include the repo as a CMake subdirectory:

```cmake
add_subdirectory(graft)
target_link_libraries(your_mod PRIVATE graft::backend_gles3 graft::core)
```

Or link the prebuilt per-ABI `libgraft.so` with `include/graft/` on your include path. Pass `-DGRAFT_GLES2=ON` when building for GLES 2.0 targets.

## 2. Share Mod State by Pointer

```c
typedef struct mod_state {
  bool  menu_open;
  bool  feature_a;
  bool  feature_b;
  float speed_mult;
  int   fov;
} mod_state;

static mod_state g_mod = { .speed_mult = 1.0f, .fov = 90 };
```

Widgets read and update fields directly through pointers (`&g_mod.feature_a`, `&g_mod.fov`).

## 3. Hook `eglSwapBuffers`

Initialize `gf_gles3` and call `gf_gles3_render()` on the **same GL thread** that calls `eglSwapBuffers`. `gf_gles3_render()` saves and restores the host app's GL state automatically.

```c
#include "graft/graft.h"
#include <EGL/egl.h>

static uint8_t     g_mem[2 * 1024 * 1024];
static gf_context* g_ui = NULL;
static gf_gles3    g_gl;
static float       g_bx = 16.0f, g_by = 120.0f;
static float       g_px = 24.0f, g_py = 140.0f;

static EGLBoolean hooked_eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)
{
  EGLint fb_w = 0, fb_h = 0;
  eglQuerySurface(dpy, surf, EGL_WIDTH, &fb_w);
  eglQuerySurface(dpy, surf, EGL_HEIGHT, &fb_h);

  if (!g_ui && fb_w > 0 && fb_h > 0) {
    gf_config cfg = {0};
    cfg.mem            = g_mem;
    cfg.mem_size       = sizeof(g_mem);
    cfg.display_width  = (float)fb_w;
    cfg.display_height = (float)fb_h;
    cfg.dpi_scale      = get_android_density(); /* densityDpi / 160.0f */
    cfg.safe_insets    = get_safe_insets();     /* status bar / cutout px */
    cfg.ttf_data       = font_bytes;            /* keep alive for g_ui lifetime */
    cfg.ttf_size       = font_size;
    gf_init(&g_ui, &cfg);
    gf_gles3_init(&g_gl);
  }

  if (g_ui && fb_w > 0 && fb_h > 0) {
    gf_set_display(g_ui, (float)fb_w, (float)fb_h, get_android_density(), get_safe_insets());

    gf_begin_frame(g_ui, compute_dt_sec());
    if (gf_floating_bubble(g_ui, "logo", &g_bx, &g_by, 46.0f, NULL)) {
      g_mod.menu_open = !g_mod.menu_open;
    }
    if (g_mod.menu_open && gf_begin_panel(g_ui, "graft overlay", &g_px, &g_py, 320.0f, 520.0f)) {
      gf_toggle(g_ui, "Feature A", &g_mod.feature_a);
      gf_toggle(g_ui, "Feature B", &g_mod.feature_b);
      gf_slider_float(g_ui, "Speed", &g_mod.speed_mult, 0.5f, 3.0f);
      gf_slider_int(g_ui, "FOV", &g_mod.fov, 60, 120);
      if (gf_button(g_ui, "Light Theme")) {
        gf_theme t = gf_theme_light();
        gf_set_theme(g_ui, &t);
      }
      gf_end_panel(g_ui);
    }
    const gf_draw_list* dl = gf_end_frame(g_ui);
    gf_gles3_render(&g_gl, dl, gf_get_atlas(g_ui), fb_w, fb_h);
  }

  return orig_eglSwapBuffers(dpy, surf);
}
```

## 4. Forward Touch & Optional Keyboard Input

```c
bool on_touch(int32_t pointer_id, float x, float y, bool pressed)
{
  if (!g_ui) {
    return false;
  }
  gf_input_pointer(g_ui, pointer_id, x, y, pressed);
  return gf_ui_wants_capture(g_ui); /* true = consume touch, block app click-through */
}
```

- Pass framebuffer pixel coordinates matching `fb_w` / `fb_h`.
- For `gf_input_text()`, poll `gf_ui_wants_keyboard(g_ui)` to show/hide Android's IME and forward UTF-8 codepoints via `gf_input_char()` and control keys via `gf_input_key()`.

## Integration Notes

- **GL thread ownership:** Keep `gf_gles3_init()`, `gf_gles3_render()`, and `gf_gles3_shutdown()` on the target GL thread.
- **Thread safety:** Guard `gf_input_*()` and frame calls with a mutex if touch events arrive on another thread; use `_Atomic` or a mutex for shared mod state read by gameplay hooks.
- **Rotation & DPI:** Calling `gf_set_display()` on resize/rotation closes open popups, cancels active drags, and re-bakes ASCII glyphs when `dpi_scale` changes.
- **Font lifetime:** `cfg.ttf_data` is zero-copy — keep the buffer alive (e.g., embedded C byte array or `/system/fonts/Roboto-Regular.ttf` held in memory) while `g_ui` is active.
- **Floating logo bubble:** Pass `NULL` (or `""`) as `label` to `gf_floating_bubble()` to draw the procedural `graft` logo. It snaps to left/right bezels on release, tucks immediately when pushed past an edge, auto-tucks after `1.8s` idle (`42%` peeking, `68%` opacity), and wakes + toggles on a single tap.


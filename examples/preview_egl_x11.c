/*
 * preview_egl_x11.c — dependency-free Linux X11 + EGL + GLES3 live overlay preview.
 *
 * Usage:
 *   cmake -B build -G Ninja -DGRAFT_BUILD_PREVIEW=ON && cmake --build build
 *   ./build/preview_egl_x11 [optional/path/to/font.ttf]
 *
 * Runs graft inside a phone-sized viewport using CLOCK_MONOTONIC dt and vsync,
 * falling back to NotoSans-Regular.ttf or DejaVuSans.ttf if no argument is given.
 * Click/drag the floating logo bubble to show or hide the menu; toggle Dark/Light
 * mode under the Config tab.
 */

#define _POSIX_C_SOURCE 199309L

#include "graft/graft.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t* read_font_file(const char* path, size_t* out_size)
{
  FILE* f = fopen(path, "rb");
  if (!f) {
    return NULL;
  }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (sz <= 0) {
    fclose(f);
    return NULL;
  }
  uint8_t* data = (uint8_t*) malloc((size_t) sz);
  if (!data) {
    fclose(f);
    return NULL;
  }
  size_t got = fread(data, 1, (size_t) sz, f);
  fclose(f);
  if (got != (size_t) sz) {
    free(data);
    return NULL;
  }
  *out_size = (size_t) sz;
  return data;
}

int main(int argc, char** argv)
{
  const char* font_path = (argc > 1) ? argv[1] : "/usr/share/fonts/noto/NotoSans-Regular.ttf";
  size_t      font_sz   = 0;
  uint8_t*    font_data = read_font_file(font_path, &font_sz);
  if (!font_data) {
    font_data = read_font_file("/usr/share/fonts/TTF/DejaVuSans.ttf", &font_sz);
  }
  if (!font_data) {
    fprintf(stderr, "Failed to load a .ttf font (pass path as argv[1]).\n");
    return 1;
  }

  int      win_w = 412;
  int      win_h = 840;
  Display* dpy   = XOpenDisplay(NULL);
  if (!dpy) {
    fprintf(stderr, "No X11 display available.\n");
    free(font_data);
    return 1;
  }
  Window               root = DefaultRootWindow(dpy);
  XSetWindowAttributes swa;
  memset(&swa, 0, sizeof(swa));
  swa.event_mask =
    ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | StructureNotifyMask;
  Window win = XCreateWindow(
    dpy, root, 0, 0, (unsigned int) win_w, (unsigned int) win_h, 0, CopyFromParent, InputOutput, CopyFromParent,
    CWEventMask, &swa
  );
  XStoreName(dpy, win, "graft — Android Overlay Preview (GLES3)");
  Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(dpy, win, &wm_delete, 1);
  XMapWindow(dpy, win);

  EGLDisplay egl_dpy = eglGetDisplay((EGLNativeDisplayType) dpy);
  EGLint     maj = 0, min = 0;
  if (!eglInitialize(egl_dpy, &maj, &min)) {
    fprintf(stderr, "eglInitialize failed.\n");
    return 1;
  }
  const EGLint cfg_attrs[] = {
    EGL_RENDERABLE_TYPE,
    EGL_OPENGL_ES3_BIT,
    EGL_RED_SIZE,
    8,
    EGL_GREEN_SIZE,
    8,
    EGL_BLUE_SIZE,
    8,
    EGL_ALPHA_SIZE,
    8,
    EGL_NONE
  };
  EGLConfig egl_cfg;
  EGLint    n_cfg = 0;
  if (!eglChooseConfig(egl_dpy, cfg_attrs, &egl_cfg, 1, &n_cfg) || n_cfg == 0) {
    fprintf(stderr, "eglChooseConfig failed.\n");
    return 1;
  }
  const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext   egl_ctx     = eglCreateContext(egl_dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attrs);
  EGLSurface   egl_surf    = eglCreateWindowSurface(egl_dpy, egl_cfg, (EGLNativeWindowType) win, NULL);
  eglMakeCurrent(egl_dpy, egl_surf, egl_surf, egl_ctx);
  eglSwapInterval(egl_dpy, 1);

  static uint8_t mem[2 * 1024 * 1024];
  gf_config      cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.mem                = mem;
  cfg.mem_size           = sizeof(mem);
  cfg.display_width      = (float) win_w;
  cfg.display_height     = (float) win_h;
  cfg.dpi_scale          = 1.0f;
  cfg.safe_insets.top    = 20.0f;
  cfg.safe_insets.bottom = 16.0f;
  cfg.ttf_data           = font_data;
  cfg.ttf_size           = font_sz;

  gf_context* ui         = NULL;
  if (gf_init(&ui, &cfg) != GF_OK) {
    fprintf(stderr, "gf_init failed.\n");
    return 1;
  }
  gf_gles3 renderer;
  if (gf_gles3_init(&renderer) != GF_OK) {
    fprintf(stderr, "gf_gles3_init failed.\n");
    return 1;
  }

  /* Demo overlay state */
  float           menu_x = 32.0f, menu_y = 92.0f;
  float           bubble_x = 18.0f, bubble_y = 28.0f;
  bool            menu_open   = true;
  bool            light_mode  = false;
  int             tab         = 0;
  bool            esp_box     = true;
  bool            esp_line    = false;
  bool            auto_aim    = false;
  int             aim_mode    = 1;
  int             quality     = 1;
  int             step_val    = 4;
  float           fov         = 90.0f;
  float           speed       = 1.45f;
  gf_color        accent_pick = gf_rgb_hex(0xF5B53Fu, 255);
  char            tag_buf[32] = "graft-v0";
  float           t           = 0.0f;
  bool            running     = true;
  struct timespec prev_ts;
  clock_gettime(CLOCK_MONOTONIC, &prev_ts);

  while (running) {
    struct timespec now_ts;
    clock_gettime(CLOCK_MONOTONIC, &now_ts);
    float dt = (float) (now_ts.tv_sec - prev_ts.tv_sec) + (float) (now_ts.tv_nsec - prev_ts.tv_nsec) * 1e-9f;
    prev_ts  = now_ts;
    if (dt < 0.0005f) {
      dt = 0.0005f;
    }
    if (dt > 0.05f) {
      dt = 0.05f;
    }
    while (XPending(dpy) > 0) {
      XEvent ev;
      XNextEvent(dpy, &ev);
      if (ev.type == ClientMessage && (Atom) ev.xclient.data.l[0] == wm_delete) {
        running = false;
      }
      else if (ev.type == ConfigureNotify) {
        win_w = ev.xconfigure.width;
        win_h = ev.xconfigure.height;
        gf_set_display(ui, (float) win_w, (float) win_h, 1.0f, cfg.safe_insets);
      }
      else if (ev.type == ButtonPress) {
        if (ev.xbutton.button == Button1) {
          gf_input_pointer(ui, 0, (float) ev.xbutton.x, (float) ev.xbutton.y, true);
        }
        else if (ev.xbutton.button == Button4) {
          gf_input_scroll(ui, 0.0f, 1.0f);
        }
        else if (ev.xbutton.button == Button5) {
          gf_input_scroll(ui, 0.0f, -1.0f);
        }
      }
      else if (ev.type == ButtonRelease && ev.xbutton.button == Button1) {
        gf_input_pointer(ui, 0, (float) ev.xbutton.x, (float) ev.xbutton.y, false);
      }
      else if (ev.type == MotionNotify) {
        bool down = (ev.xmotion.state & Button1Mask) != 0;
        gf_input_pointer(ui, 0, (float) ev.xmotion.x, (float) ev.xmotion.y, down);
      }
      else if (ev.type == KeyPress) {
        char   kbuf[8];
        KeySym sym = 0;
        int    n   = XLookupString(&ev.xkey, kbuf, (int) sizeof(kbuf), &sym, NULL);
        if (sym == XK_Escape) {
          gf_input_key(ui, GF_KEY_ESCAPE);
        }
        else if (sym == XK_BackSpace) {
          gf_input_key(ui, GF_KEY_BACKSPACE);
        }
        else if (sym == XK_Return) {
          gf_input_key(ui, GF_KEY_ENTER);
        }
        else if (n == 1 && (unsigned char) kbuf[0] >= 0x20u && (unsigned char) kbuf[0] < 0x7Fu) {
          gf_input_char(ui, (uint32_t) (unsigned char) kbuf[0]);
        }
      }
    }

    /* Simulated host app background */
    t += dt;
    float r = 0.09f + 0.05f * sinf(t * 0.7f);
    float g = 0.13f + 0.05f * sinf(t * 0.9f + 1.0f);
    float b = 0.16f + 0.05f * sinf(t * 1.1f + 2.0f);
    glViewport(0, 0, win_w, win_h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(r, g, b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    gf_set_visible(ui, true);
    gf_begin_frame(ui, dt);

    if (gf_floating_bubble(ui, "toggle_menu", &bubble_x, &bubble_y, 46.0f, NULL)) {
      menu_open = !menu_open;
    }

    if (menu_open) {
      gf_set_visible(ui, true);
      if (gf_begin_panel(ui, "graft overlay", &menu_x, &menu_y, 336.0f, 650.0f)) {
        const char* tab_names[] = {"Features", "Visuals", "Config"};
        gf_tabs(ui, tab_names, 3, &tab);

        if (gf_begin_scroll(ui, "body_scroll", 0.0f)) {
          if (tab == 0) {
            gf_group_begin(ui, "Combat & Movement");
            gf_toggle(ui, "Auto Aim", &auto_aim);
            gf_checkbox(ui, "Show FOV Ring", &esp_box);
            gf_slider_float(ui, "Speed Scale", &speed, 0.5f, 3.0f);
            int fov_i = (int) fov;
            if (gf_slider_int(ui, "FOV Degrees", &fov_i, 60, 120)) {
              fov = (float) fov_i;
            }
            gf_radio(ui, "Silent", &aim_mode, 0);
            gf_radio(ui, "Smooth", &aim_mode, 1);
            gf_stepper_int(ui, "Burst Count", &step_val, 1, 1, 12);
            gf_group_end(ui);

            gf_row_begin(ui, 2);
            if (gf_button(ui, "Apply")) {
              gf_toast_push(ui, "Applied settings", 2.0f);
            }
            if (gf_button(ui, "Hide Menu")) {
              menu_open = false;
            }
            gf_row_end(ui);

            gf_badge(ui, "ANDROID GLES3", gf_rgb_hex(0x12302Bu, 255), gf_rgb_hex(0xF5B53Fu, 255));
            gf_progress_bar(ui, (sinf(t) * 0.5f + 0.5f), "Hook Status");
          }
          else if (tab == 1) {
            gf_section(ui, "ESP Overlay");
            gf_toggle(ui, "Boxes", &esp_box);
            gf_toggle(ui, "Snaplines", &esp_line);
            const char* qualities[] = {"Minimal", "Balanced", "Crisp"};
            gf_combo(ui, "Render Quality", qualities, 3, &quality);
            gf_color_edit(ui, "Accent Color", &accent_pick);
            gf_slider_float(ui, "FOV Radius", &fov, 30.0f, 180.0f);
            gf_text_wrapped(ui, "All glyphs above are rasterized directly from TTF with zero third-party deps.");
          }
          else {
            gf_section(ui, "Appearance");
            if (gf_toggle(ui, "Light Mode", &light_mode)) {
              gf_theme th = light_mode ? gf_theme_light() : gf_theme_dark();
              gf_set_theme(ui, &th);
            }
            gf_input_text(ui, "Profile Tag", tag_buf, sizeof(tag_buf));
            gf_separator(ui);
            gf_label_i32(ui, "Arena Used (B): ", (int32_t) gf_get_arena(ui)->used);
            gf_label_f32(ui, "Speed: ", speed, 2);
            if (gf_button_small(ui, "Send Toast")) {
              gf_toast_push(ui, tag_buf, 2.5f);
            }
          }
          gf_end_scroll(ui);
        }
        gf_end_panel(ui);
      }
    }

    const gf_draw_list* dl = gf_end_frame(ui);
    gf_gles3_render(&renderer, dl, gf_get_atlas(ui), win_w, win_h);
    eglSwapBuffers(egl_dpy, egl_surf);
  }

  gf_gles3_shutdown(&renderer);
  eglDestroySurface(egl_dpy, egl_surf);
  eglDestroyContext(egl_dpy, egl_ctx);
  eglTerminate(egl_dpy);
  XDestroyWindow(dpy, win);
  XCloseDisplay(dpy);
  free(font_data);
  return 0;
}

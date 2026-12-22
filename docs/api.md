> **Usage:** Concise index of `graft`'s public C99 API (`include/graft/graft.h`), architecture guarantees, and module responsibilities.

# API & Architecture Reference

Include the single umbrella header:

```c
#include "graft/graft.h"
```

All public symbols are exported with `GF_API` and wrapped in `extern "C"` guards. Core never calls `malloc`/`free`, keeps zero static mutable globals, and emits zero automatic log files.

## Header Overview

| Header | Purpose |
| :--- | :--- |
| [graft.h](../include/graft/graft.h) | Umbrella include + version macros (`GF_VERSION_*`). |
| [gf_types.h](../include/graft/gf_types.h) | `gf_result`, `gf_vec2`, `gf_rect`, `gf_insets`, `gf_color`, `gf_arena`, FNV-1a hashing, `gf_vertex`, `gf_draw_cmd`, `gf_draw_list`, optional `gf_log_fn`. |
| [gf_ttf.h](../include/graft/gf_ttf.h) | Zero-copy TrueType parser & analytic AA glyph rasterizer (`gf_ttf_init`, `gf_ttf_find_glyph`, `gf_ttf_get_kerning`, `gf_ttf_rasterize_glyph`). |
| [gf_atlas.h](../include/graft/gf_atlas.h) | Single-channel 8-bit alpha shelf atlas (`gf_atlas_init`, `gf_atlas_bind_font`, `gf_atlas_bake_ascii`, `gf_atlas_get_glyph`, `gf_atlas_measure_text`). |
| [gf_ui.h](../include/graft/gf_ui.h) | Context lifecycle, themes, input, ID stack, containers, widgets, popups, text input, and toasts. |
| [gf_backend_gles3.h](../include/graft/gf_backend_gles3.h) | Hook-safe GLES 3.0 / 2.0 renderer (`gf_gles3_init`, `gf_gles3_render`, `gf_gles3_shutdown`). |

## UI API Summary (`gf_ui.h`)

- **Lifecycle:** `gf_init()`, `gf_set_font()`, `gf_set_display()`, `gf_begin_frame()`, `gf_end_frame()`, `gf_get_arena()`, `gf_get_atlas()`, `gf_set_visible()`, `gf_is_visible()`.
- **Themes:** `gf_theme_dark()` (default), `gf_theme_light()`, `gf_set_theme()`, `gf_get_theme()`. Both derive from [Logo.png](../resources/images/Logo.png) (`#12302B`, `#F5B53F`, `#FFFFFF`; light accent `#C9820E` for contrast).
- **Input:** `gf_input_pointer()`, `gf_input_scroll()`, `gf_input_char()`, `gf_input_key()`, `gf_ui_wants_capture()`, `gf_ui_wants_keyboard()`.
- **ID scoping:** `gf_push_id()`, `gf_push_id_str()`, `gf_pop_id()`.
- **Containers & navigation:** `gf_floating_bubble()`, `gf_begin_panel()` / `gf_end_panel()`, `gf_group_begin()` / `gf_group_end()`, `gf_row_begin()` / `gf_row_end()`, `gf_begin_scroll()` / `gf_end_scroll()`, `gf_tabs()`.
- **Display & layout:** `gf_label()`, `gf_label_len()`, `gf_label_i32()`, `gf_label_f32()`, `gf_text_wrapped()`, `gf_section()`, `gf_separator()`, `gf_spacing()`, `gf_badge()`, `gf_progress_bar()`.
- **Interactive controls:** `gf_button()`, `gf_button_small()`, `gf_selectable()`, `gf_toggle()`, `gf_checkbox()`, `gf_radio()`, `gf_slider_float()`, `gf_slider_int()`, `gf_stepper_int()`.
- **Popups, input & notifications:** `gf_combo()`, `gf_color_edit()`, `gf_input_text()`, `gf_toast_push()`.

## Design Details

- **Memory arena:** Defaults reserve `24576` base vertices / `65536` base indices (plus foreground popup layer) and a `512×512` R8 font atlas inside `cfg->mem` (2 MB recommended). Every `gf_begin_frame()` / `gf_end_frame()` restores the scratch mark so `gf_get_arena(ctx)->used` stays flat across unlimited frames.
- **Font support:** SFNT TrueType outlines (`head`, `maxp`, `hhea`, `hmtx`, `loca`, `cmap` format 4/12, `glyf` simple + compound depth ≤ 4, optional `kern` format 0). CFF/OTF (`'OTTO'`) fonts return `GF_ERR_UNSUPPORTED`.
- **Rendering:** Single-channel `GL_R8` (GLES 3.0) or `GL_ALPHA` (GLES 2.0) atlas with a reserved `2×2` white block at `(0,0)` lets solid UI geometry and text share a single draw batch. All rounded rects, outlines, circles, lines, and logo leaves emit 1px alpha-0 AA fringes.
- **Logo:** [Logo.png](../resources/images/Logo.png) is rendered procedurally by `gf_draw_logo[_alpha]()` (98.4% IoU vector fit) — zero embedded PNG/RGBA bloat, sharp at any DPI.
- **Animations:** Fixed 64-slot `ctx->anims[]` table powers frame-rate-independent exponential smoothing on tabs, toggles, checkboxes, radios, buttons, popups, and bubble edge-snapping/tucking.


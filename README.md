<p align="center">
  <img src="resources/images/Logo.png" alt="graft logo" width="96" />
</p>

<h1 align="center">graft</h1>

<p align="center">
  Zero-dependency, pure C99 <strong>immediate-mode floating overlay GUI library</strong> for Android.
</p>

`graft` is built from scratch with zero vendored libraries, zero hidden heap allocations, zero static mutable globals, and zero automatic log files — designed to be injected into and floated/hidden over Android applications across `arm64-v8a`, `armeabi-v7a`, `x86_64`, and `x86` (`~50–66 KB` stripped `.so`).

## Highlights

- **Pure C99 & injection-safe:** Strict `-std=c99`, `-fvisibility=hidden`, explicit `GF_API` exports only, `extern "C"` guards, single caller-provided arena (`cfg->mem`).
- **From-scratch TrueType rasterizer:** Bounds-checked SFNT parser (`cmap` 4/12, simple + compound `glyf`, optional `kern`) + analytic AA coverage + R8 shelf atlas.
- **Hook-safe OpenGL ES backend:** GLES 3.0 primary with compile-time `GF_GLES2=1` fallback; saves and restores host GL state inside `eglSwapBuffers` hooks.
- **Touch-first menu kit:** Edge-snapping/auto-tucking floating logo bubble, safe-area-clamped panels, kinetic scroll areas, sliding tabs, animated toggles/checkboxes/radios/buttons, AA primitives, soft shadows, sliders, steppers, deferred combo & RGBA color popups, UTF-8 text input, toasts, and Dark/Light themes.

## Documentation

- [Building & Cross-Compiling](docs/building.md) — host setup, `ASan`/`UBSan`, `clangd`, Android NDK matrix, CMake options, `.so` sizes, and CI/CodeQL.
- [Android Mod Integration Guide](docs/integration.md) — linking, shared mod state, `eglSwapBuffers` hook example, touch/IME forwarding, and thread/DPI notes.
- [API & Architecture Reference](docs/api.md) — public headers, widget index, themes, memory arena, TTF support, and vector logo details.

## License

Project under [**Apache License 2.0**](license).

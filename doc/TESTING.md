# Testing

## Automated tests

| Suite | What | Where it runs |
|---|---|---|
| `make check` | obt unit tests; `test-decor` (geometry, hit testing, every frame state, RTL, dark variant, scale, caching against the real libmetacity), `test-accel`, `test-keybind-merge` (one owner per key), `test-displayconfig` (state serialization, validation, apply/revert on a model) | package build (both architectures), sanitizer job |
| `tests/integration` | the built or installed window manager in a private Xvfb (or Xorg dummy for display tests), D-Bus and dconf | CI test jobs, sanitizer job, autopkgtest `integration` |
| `tests/session` | the real *Budgie (Openbox Budgie)* session with budgie-session, panel, daemon, gnome-settings-daemon | CI session job, autopkgtest `budgie-session` |
| `debian/tests/smoke` | installed package starts and manages a window | CI test jobs, autopkgtest |

Integration modules:

* `test_wm` – manage/unmanage, frame extents, focus, stacking, maximize
  against struts, fullscreen, minimize, workspaces, transients/modals,
  `--replace`, restart, clean exit.
* `test_decor` – decoration geometry matches the GTK theme
  (via `openbox-budgie-decor-probe`), button clicks hit the drawn buttons,
  border resizing, composited invisible borders and shadow exclusion, live
  theme/font/layout/scale changes, screenshots.
* `test_clients` – GTK 3 HeaderBar and server-side windows, GTK 4/libadwaita,
  xterm, with and without picom: no double title bar, CSD shadows outside
  the work area edges, `_GTK_SHOW_WINDOW_MENU`, maximize/tile of CSD windows.
* `test_menus` – GTK root/client/client-list menus, keyboard navigation,
  pipe menus, the grab is released after every way a menu closes.
* `test_budgie` – D-Bus services: accelerator grabs and conflicts,
  OSD/end-session fallbacks, workspace methods, screenshots, settings
  authority (button layout, font, shortcuts, edge tiling, attach/center,
  workspaces), shortcut ownership.
* `test_display` – `GetCurrentState`, verify/temporary/persistent apply,
  confirmation and revert, stored layouts restored at startup, on an Xorg
  dummy server with multiple modes.

Screenshots and window manager logs from every run are uploaded with the
CI artifacts (`tests/`).

## What CI cannot test

GitHub's runners have no GPU, monitors, input devices or display manager.
The following were therefore not tested and need a manual check on
hardware:

1. **Login.**  LightDM (Debian's Budgie default) and GDM: the session
   appears as *Budgie (Openbox Budgie)*, logging in starts the panel,
   logging out and switching back to *Budgie Desktop* works.
2. **Panel.**  Task list (activate, minimize, close), workspace applet,
   autohide, applet popovers above windows, Raven open/close, notifications
   over fullscreen windows.
3. **Displays.**  With two monitors: arrange, change primary, resolution,
   rotation, mirroring, scale 2, "Keep changes" and revert, hotplug
   (connect/disconnect), lid close on laptops, layouts restored after login.
4. **Input.**  Two keyboard layouts and the Super+Space switch, IBus,
   touchpad gestures, touchscreen move/resize.
5. **Compositor.**  Shadows, rounded corners, no tearing with picom on the
   target GPU (Intel, AMD, Raspberry Pi V3D); switching the compositor off.
6. **Performance.**  Window drag/resize smoothness on a Raspberry Pi 4/5.

Please report results with `openbox-budgie --version`, the GPU, and the
display manager.

## Performance observations

Measured in the CI-equivalent container (Xvfb, no GPU, amd64, 2 vCPU),
compared with upstream Openbox 3.7 built from the same base commit; the
numbers are indicative, not hardware benchmarks:

* Idle: no timers or wakeups beyond upstream's when no settings change;
  GTK and the separate GDK display connection are idle.
* Memory: the GTK/libmetacity stack adds roughly 15–20 MB RSS over upstream
  Openbox (which uses ~5 MB) — about the same as any GTK 3 process.
* Decorations are rendered once per frame state and size and cached as
  pixmaps; moving a window does not re-render, resizing re-renders the
  frame strips (sub-millisecond per frame at 1080p in the measurements).

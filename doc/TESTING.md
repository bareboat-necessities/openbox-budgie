# Testing

## Automated tests

| Suite | What | Where it runs |
|---|---|---|
| `make check` | obt unit tests; `test-decor` (geometry, hit testing, every frame state, RTL, dark variant, scale, caching against the real libmetacity), `test-accel`, `test-keybind-merge` (one owner per key), `test-displayconfig` (state serialization, validation, apply/revert on a model) | package build (both architectures), sanitizer job |
| `tests/integration` | the built or installed window manager in a private Xvfb (or Xorg dummy for display tests), D-Bus and dconf | CI test jobs, sanitizer job, autopkgtest `integration` |
| `tests/session` | the real *Budgie (Openbox Budgie)* session with budgie-session, panel, daemon, gnome-settings-daemon | autopkgtest `budgie-session` (CI, both architectures) |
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

The session test runs in a container without systemd/logind: it starts a
private system bus, gnome-settings-daemon's power plugin exits (no logind,
no upower), and budgie-session therefore shows its "something went wrong"
dialog for that component.  The test checks the window manager's part: it
is the session's window manager, budgie-wm is not running, the panel,
daemon and Raven come up, the panel's work area and workspace requests
work, gnome-settings-daemon's media keys are grabbed through the window
manager, and logout ends the window manager.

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

`tests/perf.py` measurement (Xvfb 1920x1080, no GPU, no compositor, 20
plain X11 windows, both built `-O2` from the same base commit on Debian 13
amd64 in a container; a single run, indicative only, not a hardware
benchmark):

| Metric | Openbox 3.7 | Openbox Budgie |
|---|---|---|
| Idle CPU over 20 s, 20 windows | 0.00 s | 0.00 s |
| Context switches while idle (20 s) | 0 | 0 |
| RSS after start | 18 MB | 84 MB |
| RSS with 20 windows | 19 MB | 86 MB |
| Client resize round trip (request → ConfigureNotify) | 0.63 ms | 3.1 ms |
| WM CPU for 300 resizes | 0.04 s | 0.85 s |
| Client move round trip | 0.48 ms | 0.78 ms |
| WM CPU for 300 moves | 0.01 s | 0.12 s |

* Idle cost is the same as upstream: no timers or wakeups.
* Memory: GTK 3, libmetacity's theme, icon and font caches add about
  65 MB RSS (shared libraries included).
* Resizing re-renders the frame through GTK/cairo (about 3 ms of CPU per
  frame size on this machine); moves do not re-render.  Interactive resizes
  are limited by the client's own redraw in practice, but on slow ARM
  hardware this is the cost to watch.  Rendered frames are cached per
  state and size.

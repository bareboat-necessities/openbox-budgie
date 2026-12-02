# Testing

## Automated tests

| Suite | What | Where it runs |
|---|---|---|
| `make check` | obt unit tests; `test-decor` (geometry, hit testing, every frame state, RTL, dark variant, scale, caching against the real libmetacity), `test-accel`, `test-keybind-merge` (one owner per key), `test-displayconfig` (state serialization, validation, apply/revert on a model) | package builds across all six targets, sanitizer jobs |
| `tests/integration` | the built or installed window manager in a private Xvfb (or Xorg dummy for display tests), D-Bus and dconf | CI test jobs, sanitizer job, autopkgtest `integration` |
| `tests/session` | the real *Budgie (Openbox Budgie)* session with the suite's session manager, panel, daemon, and gnome-settings-daemon | autopkgtest `budgie-session` on all six targets |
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
no upower), and the session manager therefore shows its "something went wrong"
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
amd64 in a container; three runs, indicative only, not a hardware
benchmark):

| Metric | Openbox 3.7 | Openbox Budgie |
|---|---|---|
| Idle CPU over 20 s, 20 windows | 0.00 s | 0.00 s |
| Context switches while idle (20 s) | 0 | 0 |
| RSS after start | 18 MB | 29 MB |
| RSS with 20 windows | 19 MB | 33 MB |
| Client resize round trip (request → ConfigureNotify) | 0.6 ms | 3.2–3.4 ms |
| WM CPU for 300 resizes | 0.04 s | 0.9 s |
| Client move round trip | 0.5 ms | 0.8–1.0 ms |
| WM CPU for 300 moves | 0.02 s | 0.13 s |

* Idle cost is the same as upstream: no timers or wakeups.
* Resizing re-renders the frame through GTK/cairo (about 3 ms of CPU per
  frame size on this machine); moves do not re-render.  Interactive resizes
  are limited by the client's own redraw in practice, but on slow ARM
  hardware this is the cost to watch.  Rendered frames are cached per
  state and size.

### Memory

Breakdown of the window manager's memory with 20 windows (`/proc/PID/smaps`,
same setup):

| | 0.1.0 standalone | 0.1.0 Budgie mode | now standalone | now Budgie mode |
|---|---|---|---|---|
| RSS | 83 MB | 124 MB | 33 MB | 34 MB |
| Private dirty (memory only this process uses) | 16.4 MB | 23.1 MB | 7.5 MB | 7.8 MB |

A screenshot used to add about 23 MB that stayed (14 MB of heap and an
8 MB shared memory segment); now RSS is unchanged after three screenshots.

What was removed:

* **The OpenGL stack** (−49 MB RSS, −9 MB private).  GDK initialises GLX
  while opening the display to choose its visuals, which mapped Mesa and,
  for llvmpipe (no GPU) and radeonsi, LLVM.  The window manager draws
  nothing with GL, so GTK is initialised with `GDK_GL=disable`; the
  variable is restored afterwards so started programs keep their GL.
* **MIT-SHM pools** (−38 MB in Budgie mode, −8 MB after each first
  screenshot).  The wallpaper was drawn through cairo-xlib, which keeps a
  shared memory pool for the life of the connection.  The wallpaper is now
  drawn into client memory and uploaded once with `XPutImage`; screenshots
  read the screen with `XGetImage`.
* **Heap growth after large temporary buffers** (+14 MB after a
  screenshot).  glibc raises its mmap threshold each time a large block is
  freed, so later multi-megabyte buffers came from the heap and stayed; the
  threshold is now fixed at 256 KB.
* **Unused startup allocations** (about 0.6 MB): the X input method (text
  input is done by GTK) and the OSD popup windows, which are now created
  when first shown.

What remains: about 21 MB of the RSS is shared libraries (GTK, GLib,
cairo, Pango, librsvg for the symbolic title button icons), which in a
Budgie session are shared with the panel, budgie-daemon and
gnome-settings-daemon; the heap (about 4 MB) is mostly GTK's and
libmetacity's parsed theme.  Measure with:

    python3 tests/perf.py /usr/bin/openbox /usr/bin/openbox-budgie

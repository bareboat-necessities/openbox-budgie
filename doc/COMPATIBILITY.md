# Feature and compatibility matrix

States:
**tested** = implemented and covered by automated tests (unit, Xvfb/Xorg-dummy
integration, or the real Budgie session test);
**implemented** = implemented, exercised manually or indirectly, no dedicated
automated test;
**unverified** = implemented but needs hardware or an environment CI does not
have;
**unsupported** = not provided in v0.1.

## Window management (Openbox core)

| Feature | State | Test |
|---|---|---|
| Manage/unmanage, reparenting, `_NET_CLIENT_LIST` | tested | `test_wm` |
| Focus, activation, stacking | tested | `test_wm` |
| Maximize vs. work area and struts | tested | `test_wm`, `test_decor` |
| Fullscreen (no decorations) | tested | `test_wm` |
| Minimize/restore (ICCCM, `_NET_WM_STATE_HIDDEN`) | tested | `test_wm` |
| Workspaces (`_NET_CURRENT_DESKTOP`, `_NET_WM_DESKTOP`) | tested | `test_wm`, `test_budgie` |
| Transient and modal dialogs, parent exiting | tested | `test_wm` |
| `_NET_REQUEST_FRAME_EXTENTS` | tested | `test_wm` |
| Key/mouse bindings, actions, per-app rules, menus | tested (subset) | `test_menus`, `test_budgie`, `test_decor` |
| Edge tiling (left/right, top maximizes) with preview | tested | `test_budgie` |
| Dock (dockapps) | implemented | - |

## Decorations

| Feature | State | Test |
|---|---|---|
| GTK 3 rendering via libmetacity (default, only backend) | tested | `test-decor`, `test_decor` |
| Button hit targets from the shared geometry | tested | `test_decor` |
| Hover/pressed buttons | tested (hover rendered) | `test_decor` screenshots |
| Border resize; invisible resize border when composited | tested | `test_decor` |
| Shadows/rounded corners with a compositor, opaque without | tested | `test_decor` |
| No double shadow (`_OB_BUDGIE_FRAME_SHADOW` + picom rules) | tested (property) | `test_decor` |
| Live GTK theme/font/scale/layout changes | tested | `test_decor`, `test_budgie` |
| RTL button layout | tested (backend) | `test-decor` |
| Dark variant per window (`_GTK_THEME_VARIANT`) | tested (backend) | `test-decor` |
| Focused/unfocused, maximized, tiled, shaded, fullscreen, dialog, utility, border | tested (backend) | `test-decor` |
| Urgent (flashing) | implemented | - |
| HiDPI integer scale | tested (Xvfb) | `test_decor` |
| Fractional scale | unsupported | - |

## Clients

| Client | State | Test |
|---|---|---|
| GTK 3 HeaderBar (CSD), composited and not | tested | `test_clients` |
| GTK 4 / libadwaita (CSD) | tested | `test_clients` |
| GTK 3 server-side decorated | tested | `test_clients` |
| Plain X11 (xterm, Xlib test clients) | tested | `test_clients`, `test_wm` |
| `_GTK_SHOW_WINDOW_MENU` (headerbar right click) | tested | `test_clients` |
| Qt applications | unverified | Qt uses server-side decorations through EWMH like xterm |

## GTK UI

| Feature | State | Test |
|---|---|---|
| Root/client/client-list menus as GtkMenus | tested | `test_menus` |
| Keyboard navigation, mnemonics | tested | `test_menus` |
| Pipe menus | tested | `test_menus` |
| Grab hand-over and cleanup | tested | `test_menus`, `test_clients` |
| Prompts as GTK dialogs | tested (error prompt seen in screenshots) | - |
| Move/resize and desktop OSD popups | implemented | - |
| Fallback Alt+Tab switcher | implemented | - |

## Budgie session

| Feature | State | Test |
|---|---|---|
| Session starts with budgie-session, panel, daemon, gsd; no budgie-wm | tested | `budgie-session` autopkgtest |
| Panel strut / work area | tested | `budgie-session`, `test_wm` |
| Workspaces applet (`BudgieWM`) | tested | `test_budgie`, `budgie-session` |
| Raven toggle | tested | `budgie-session` |
| gsd media keys via `org.gnome.Shell` | tested | `test_budgie`, `budgie-session` |
| OSD forwarding | tested (no-OSD path) | `test_budgie` |
| End-session dialog forwarding / fallback | tested (fallback) | `test_budgie` |
| Logout ends the window manager | tested | `budgie-session` |
| Budgie settings authority (font, layout, shortcuts, tiling, attach, center, workspaces) | tested | `test_budgie` |
| Focus mode, auto-raise, titlebar click actions | implemented | - |
| Panel task list actions, autohide, popovers, Raven layering on real screens | unverified | needs an interactive session |
| Budgie window/desktop menus (MenuManager) | implemented | forwarded; fallback tested |
| Budgie Alt+Tab switcher | implemented | forwarded; bound when available |
| Screenshot service | tested | `test_budgie` |
| Input sources (XKB/IBus) | implemented | - |
| Wallpaper | implemented | - |
| Magpie animations/effects, window previews | unsupported | - |

## Display configuration

| Feature | State | Test |
|---|---|---|
| `GetCurrentState` as the control center parses it | tested | unit, `test_display` |
| Verify/temporary/persistent apply, serials, errors | tested | unit, `test_display` |
| Confirmation, 20 s revert | tested | `test_display` |
| Stored layouts restored at startup | tested | `test_display` |
| Resolution change | tested (Xorg dummy) | `test_display` |
| Rotation/reflection | tested (model) / unverified (hardware) | unit |
| Multiple monitors, arrangement, mirroring | tested (model) / unverified (hardware) | unit |
| Hotplug | unverified | needs hardware |
| DPMS (`PowerSaveMode`), `HasExternalMonitor` | tested (read) | `test_display` |
| Fractional scaling, underscan, night light | unsupported | - |

## Platforms

| Platform | State |
|---|---|
| Debian 13 amd64 | tested (CI, native) |
| Debian 13 arm64 | tested (CI, native arm64 runner) |
| Raspberry Pi graphics hardware | unverified |
| Touch input | unverified |
| Wayland / Budgie 10.10+ | unsupported |

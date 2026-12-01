# Budgie, display, compositor and input integration

Openbox Budgie targets the **X11 Budgie 10.9 desktop of Debian 13 (trixie)**:
budgie-desktop 10.9.2, budgie-session 0.9.1, budgie-control-center 1.4.0,
gnome-settings-daemon 48.  Native Wayland and Budgie 10.10+ (which uses a
Wayland compositor) are out of scope.

## The session

`openbox-budgie-session` (the "Budgie (Openbox Budgie)" login entry) runs
`budgie-session --builtin --session=org.openbox_budgie.BudgieSession`.  The
session file lists the same required components as Debian's
`org.buddiesofbudgie.BudgieDesktop` session (BudgieDaemon, BudgiePanel,
BudgiePowerDialog, BudgiePolkit and the gnome-settings-daemon plugins),
except that `org.openbox_budgie.WindowManager` replaces
`org.buddiesofbudgie.BudgieWm`.

* The window manager component is started in the *WindowManager* phase
  with `X-GNOME-Autostart-Notify=true`; budgie-session waits for it to
  register (XSMP with `DESKTOP_AUTOSTART_ID`, or D-Bus `RegisterClient`
  when XSMP is unavailable) before starting the panel.  budgie-wm is not
  listed anywhere, so there is no race in which it starts and is replaced.
* `QueryEndSession`/`EndSession`/`Stop` are answered; on logout the window
  manager exits with the session.
* The stock "Budgie Desktop" session, the stock Openbox sessions and the
  default session are not changed by installing the packages.

## D-Bus services (Budgie mode only)

| Service | Consumer in trixie | Implemented members |
|---|---|---|
| `org.gnome.Shell` at `/org/gnome/Shell` | gnome-settings-daemon media keys | `GrabAccelerator`, `GrabAccelerators`, `UngrabAccelerator`, `UngrabAccelerators`, `AcceleratorActivated`, `ShowOSD` (forwarded to `org.budgie_desktop.BudgieOSD`) |
| `org.gnome.SessionManager.EndSessionDialog` on `org.gnome.Shell` | budgie-session | `Open`, `Close`, `Confirmed*`, `Canceled`, `Closed` (forwarded to budgie-daemon's dialog; GTK fallback dialog) |
| `org.budgie_desktop.BudgieWM` | budgie-panel workspaces applet | `StoreFocused`, `RestoreFocused`, `AppendNewWorkspace`, `RemoveWorkspaceByIndex` |
| `org.gnome.Mutter.DisplayConfig` | budgie-control-center Displays, gsd power | `GetCurrentState`, `ApplyMonitorsConfig`, `MonitorsChanged`, `PowerSaveMode`, `HasExternalMonitor`, `ApplyMonitorsConfigAllowed`, `PanelOrientationManaged` (false), `NightLightSupported` (false), `Backlight` (empty) |
| `org.buddiesofbudgie.BudgieScreenshot` | Budgie's screenshot application | `Screenshot`, `ScreenshotArea`, `ScreenshotWindow`, `FlashArea` |

Accelerator grabs follow mutter's semantics: a key already used by a
window-manager shortcut or another client yields action 0; only the client
that grabbed an accelerator can release it; grabs are released when the
client leaves the bus.  Unimplemented members are not exported.

The window manager is a *client* of: `org.budgie_desktop.Panel`
(application menu), `org.budgie_desktop.Raven`, `org.budgie_desktop.TabSwitcher`
(Alt+Tab), `org.budgie_desktop.MenuManager` (window and desktop menus),
`org.buddiesofbudgie.PowerDialog`, `org.buddiesofbudgie.BudgieScreenshotControl`,
`org.budgie_desktop.BudgieOSD`, `org.budgie_desktop.Session.EndSessionDialog`.
Each is watched on the bus; when it is missing the window manager uses its
own GTK menus/switcher/dialog or logs that the component is not running.

## Settings

See [CONFIGURATION.md](CONFIGURATION.md#settings-precedence).

## Keyboard shortcuts

Shortcut settings from `org.gnome.desktop.wm.keybindings`,
`org.gnome.mutter.keybindings`, `com.solus-project.budgie-wm` and the
`org.gnome.mutter` overlay key are bound on top of rc.xml.  One owner per
key: settings beat rc.xml (a message is logged), runtime accelerators only
get free keys.  Changing a shortcut setting reconfigures the window manager.
Alt+Tab is bound to Budgie's switcher when budgie-daemon provides it, else
to Openbox's `NextWindow` with the GTK switcher, honouring
`show-all-windows-tabswitcher`.  The overlay key (Super_L) opens the panel
menu when pressed and released alone.

## Display configuration

`org.gnome.Mutter.DisplayConfig` is implemented with XRandR (≥ 1.3):

* layout mode *physical* (as mutter on X11), global integer UI scale (1 or
  2, written to `org.gnome.desktop.interface scaling-factor`), rotations
  and reflections the CRTCs support, mirroring of outputs with equal mode
  sizes;
* `ApplyMonitorsConfig` validates serials (stale → `AccessDenied`),
  connectors, modes, scales, transforms, overlaps, adjacency, origin and the
  maximum screen size (`InvalidArgs`), and supports *verify*, *temporary*
  and *persistent*;
* persistent changes show a GTK "Keep these display settings?" dialog and
  revert after 20 seconds without confirmation;
* confirmed configurations are stored per set of connected monitors in
  `~/.config/openbox-budgie/monitors.ini` and applied at startup and on
  hotplug; a new monitor set without a stored configuration extends to the
  right at preferred modes;
* `PowerSaveMode` maps to DPMS, `HasExternalMonitor` to connected
  non-builtin outputs.

Not supported (reported honestly): fractional scaling, underscanning,
night light (`NightLightSupported=false`), backlight control through the
window manager (gnome-settings-daemon uses the kernel backlight directly).

## Compositing

Compositing is done by a separate compositing manager.  In the Budgie
session the window manager starts `openbox-budgie-compositor` (picom with
`/etc/xdg/openbox-budgie/picom.conf`, xrender backend) when no compositor
owns `_NET_WM_CM_S0`, restarts it a few times if it crashes, never fights
another compositor, and stops it on exit.  Set
`<compositor><command></command></compositor>` to disable it.  Without a
compositor frames are opaque and shaped; everything works.  Magpie's
animations and effects are not reproduced.

## Input

In Budgie mode the window manager owns keyboard layouts like budgie-wm did:
`org.gnome.desktop.input-sources` `sources`/`xkb-options` are applied with
`setxkbmap` (up to four XKB groups), `current` selects the group, group
changes made by XKB options are written back, and IBus sources are activated
with `ibus engine` when IBus runs.  Pointer, touchpad, repeat rate and other
input settings stay with gnome-settings-daemon.

## Desktop background

budgie-wm drew the wallpaper.  Openbox Budgie draws it the same way into
the root window pixmap (`_XROOTPMAP_ID`), per monitor: `picture-uri` (which
Budgie's GSettings override points at `/usr/share/backgrounds/budgie/default.jpg`)
with `picture-options` over the primary/secondary colour and shading;
GNOME slideshow `.xml` files and a missing picture leave the colours.
`picture-uri-dark` is not used, as in stock Budgie (Budgie's dark theme sets
`color-scheme=prefer-dark` but leaves `picture-uri-dark` at GNOME's default).
budgie-desktop-view (desktop icons) is a separate package and was not
validated.

## Dark style

Budgie's "Dark theme" switch makes budgie-daemon set
`org.gnome.desktop.interface color-scheme` to `prefer-dark`.  Stock Budgie's
window manager then draws title bars in the GTK theme's dark variant (as
mutter does), and Budgie's own components prefer the dark variant.
Openbox Budgie does the same for its title bars, menus and popups.

## Third-party applets and previews

Budgie applets use libxfce4windowing/libwnck and EWMH, which Openbox
implements.  Window previews that need a compositor API (Magpie) are not
available.  Third-party applets are not validated.

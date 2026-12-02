# Openbox Budgie

Openbox Budgie is a window manager for the **X11 Budgie desktop on Debian 12
(Bookworm) and Debian 13 (Trixie)**, for amd64, arm64 and armhf. It is derived from
[Openbox](https://github.com/danakj/openbox) and keeps Openbox's window
management core: stacking, focus, placement, workspaces, EWMH/ICCCM, actions,
bindings and per-application rules.  What it changes:

* **GTK decorations.**  Title bars are drawn by GTK 3 through libmetacity,
  the same GTK theme engine that draws Budgie and GNOME Flashback title
  bars, so they match the theme set in Budgie Desktop Settings: colours,
  fonts, button layout, light/dark variant, scale, shadows and rounded
  corners.  Openbox themes are not used.
* **GTK UI.**  Menus are GtkMenus, prompts are GTK dialogs, and popups and
  the fallback window switcher are GTK windows.
* **Client-side decorations** (GTK 3 HeaderBar, GTK 4/libadwaita) get no
  second title bar; their shadows and resize areas are respected.
* **Budgie integration.**  The services budgie-wm provides in the X11
  session are implemented: workspace control for the panel, accelerator
  grabbing and OSD for gnome-settings-daemon, the end-session dialog, display
  configuration for the Displays panel (`org.gnome.Mutter.DisplayConfig` via
  XRandR), screenshots, keyboard layouts, the wallpaper.  Budgie settings are
  the authority for focus, button layout, fonts, shortcuts, workspaces,
  tiling and more.
* **A dedicated session**, *Budgie (Openbox Budgie)*, that runs Budgie with
  Openbox Budgie instead of budgie-wm.  The stock Budgie session is not
  changed.

Compositing is done by a separate compositor (picom); without one everything
still works with opaque frames.

## Status

Version 0.1.6. See [doc/COMPATIBILITY.md](doc/COMPATIBILITY.md) for what is
implemented and tested, and the [limitations](#limitations) below.

## Install

Packages are built by GitHub Actions for every commit and attached to
[releases](https://github.com/bareboat-necessities/openbox-budgie/releases)
for `v*` tags:

| Package | Architecture | Contents |
|---|---|---|
| `openbox-budgie` | amd64, arm64, armhf | the window manager, compositor launcher, helper tools, default config |
| `openbox-budgie-session` | all, one build per suite | the *Budgie (Openbox Budgie)* login session |
| `openbox-budgie-src` | all, one build per suite | the matching Debian source files in `/usr/src/openbox-budgie/` (v0.1.6 and newer) |

Starting with v0.1.5, use `debian-packages.json` in the release to find the
filenames for your Debian suite and architecture. Use `dpkg --print-architecture`
to check your architecture. Download the matching window manager and the same
suite's `all` session package, and verify them against `SHA256SUMS`:

    sha256sum -c --ignore-missing SHA256SUMS
    sudo apt install ./WINDOW-MANAGER.deb ./SESSION.deb

The checked-in [EmbarcOS package marker](embarcos-pkg.json) identifies which
release the EmbarcOS Debian package registry should import.

Builds from a pull request or branch are in the workflow run's artifacts
(`openbox-budgie-<suite>-<architecture>`). Their snapshot version includes the
commit ID. Debian versions and `.deb` filenames include `+deb12u1` for Bookworm
or `+deb13u1` for Trixie, followed by `+YYYYMMDDHHmm` from the source commit
time in UTC.

The packages install next to Debian's `openbox` and `budgie-desktop`
without conflicts and do not change the default session or window manager.

## Use

1. Log out.
2. On the login screen choose the session **Budgie (Openbox Budgie)**
   (LightDM: the session menu; GDM: the gear icon).
3. Log in.

To go back, choose **Budgie Desktop** on the login screen.  To remove the
packages, first make sure nothing logs in to the session automatically (with
LightDM automatic login set `autologin-session=budgie-desktop`, see below),
then run `sudo apt remove openbox-budgie-session openbox-budgie`.

### Automatic login (LightDM)

With automatic login, LightDM starts the session named in its
configuration instead of offering a choice.  The packages never change
that setting, so set it yourself in the `[Seat:*]` section of
`/etc/lightdm/lightdm.conf` (or the file in `/etc/lightdm/lightdm.conf.d/`
that sets it):

    [Seat:*]
    autologin-user=YOUR-USER
    autologin-session=openbox-budgie
    user-session=openbox-budgie

The session name is the file name of `/usr/share/xsessions/openbox-budgie.desktop`
without `.desktop`.  Then `sudo systemctl restart lightdm` or reboot.

If you remove Debian's `openbox` package (not needed by Openbox Budgie) while
autologin still names `openbox` (or another session that is no longer in
`/usr/share/xsessions/`), LightDM has nothing to start and the screen stays
blank: point `autologin-session` at `openbox-budgie` as above.  To return
to stock Budgie, use `autologin-session=budgie-desktop`.

Programs started from `~/.config/openbox/autostart` are not run by the
Budgie session; like stock Budgie it runs XDG autostart entries
(`~/.config/autostart/*.desktop`, `/etc/xdg/autostart`).

Outside the Budgie session you can run `openbox-budgie` as a standalone
window manager (`openbox-budgie --replace`), or force Budgie integration
with `--budgie`.

## Configuration

Openbox Budgie reads `~/.config/openbox-budgie/rc.xml` (defaults in
`/etc/xdg/openbox-budgie/`).  It never touches `~/.config/openbox`; import
an Openbox setup explicitly with

    openbox-budgie --import-openbox-config

In the Budgie session, Budgie Desktop Settings win over rc.xml where both
describe the same thing.  See [doc/CONFIGURATION.md](doc/CONFIGURATION.md).

## Limitations

* X11 only; Budgie 10.10 and later (Wayland) are not supported.
* No animations, window previews or other Magpie compositor effects.
* No fractional scaling, underscan or night light in display settings
  (integer scale 1 and 2 are supported).
* Multi-monitor arrangement, rotation and hotplug are implemented with
  XRandR and tested against a virtual X server, but not yet on real
  hardware; the same holds for touch input and Raspberry Pi GPUs.
* Budgie panel behaviour on real screens (autohide, popovers, task list) was
  only validated in a headless session.

## Documentation

* [Architecture](doc/ARCHITECTURE.md)
* [Feature and compatibility matrix](doc/COMPATIBILITY.md)
* [Configuration and precedence](doc/CONFIGURATION.md)
* [Budgie, display, compositor and input integration](doc/INTEGRATION.md)
* [Development, packaging, CI and releases](doc/DEVELOPMENT.md)
* [Testing](doc/TESTING.md)
* [Troubleshooting](doc/TROUBLESHOOTING.md)
* [Upstream provenance, licensing and updates](doc/UPSTREAM.md)

## License

GPL-2.0-or-later, like Openbox.  See `COPYING` and
[doc/UPSTREAM.md](doc/UPSTREAM.md).  Openbox Budgie is not affiliated with
the Openbox or Budgie projects.

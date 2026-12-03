# Troubleshooting

## Logs

* In the Budgie session the window manager's output goes to the session
  journal/`~/.xsession-errors` (depending on the display manager).
* `openbox-budgie --debug` (or `--debug-focus`, `--debug-session`) prints
  detailed output; standalone you can also run
  `openbox-budgie --replace --debug 2>&1 | tee /tmp/ob.log` from a terminal.
* `openbox-budgie --version` shows the build, the upstream base and the
  decoration backend.

## Blank screen after login (automatic login)

LightDM's automatic login starts the session named by `autologin-session`
in `/etc/lightdm/lightdm.conf` (or `/etc/lightdm/lightdm.conf.d/*.conf`).
If that session's file is gone, typically `openbox` after removing Debian's
`openbox` package, nothing starts.  From a text console (Ctrl+Alt+F2) or
SSH:

    grep -rn "session" /etc/lightdm/lightdm.conf /etc/lightdm/lightdm.conf.d/ | grep -v ":#"
    ls /usr/share/xsessions/

and set `autologin-session=openbox-budgie` (and `user-session=openbox-budgie`)
in `[Seat:*]`, then `sudo systemctl restart lightdm`.  See the README's
"Automatic login" section.

## The session does not start / falls back

* Check that `budgie-core`, `budgie-session` and `gnome-settings-daemon` are
  installed (the `openbox-budgie-session` package depends on them).
* `budgie-session` waits for the window manager to register.  If
  `openbox-budgie` fails to start (e.g. GTK cannot open the display), the
  session gives up; run `openbox-budgie --budgie --replace` in a stock Budgie
  session to see the error.
* To return to the stock session, choose "Budgie Desktop" on the login
  screen.  Installing these packages never changes the default session.

## D-Bus name ownership

Openbox Budgie owns `org.gnome.Shell`, `org.budgie_desktop.BudgieWM`,
`org.gnome.Mutter.DisplayConfig` and `org.buddiesofbudgie.BudgieScreenshot`
in Budgie mode, replacing a previous owner and allowing replacement (like
budgie-wm).  If another program (e.g. budgie-wm started by hand, or GNOME
Shell) holds them, the log says "Lost the D-Bus name ...".  Check owners
with:

    busctl --user status org.gnome.Shell
    gdbus call --session --dest org.freedesktop.DBus \
      --object-path /org/freedesktop/DBus \
      --method org.freedesktop.DBus.GetNameOwner org.gnome.Shell

## Themes and decorations

* Decorations follow the GTK theme set in Budgie Desktop Settings (via
  gnome-settings-daemon's XSETTINGS) and, like stock Budgie's window
  manager, Budgie's "Dark theme" switch (`org.gnome.desktop.interface
  color-scheme`): with `prefer-dark` title bars, menus and popups use the
  theme's dark variant.  GTK 3 applications that draw their own title bars
  follow only the GTK theme (as in stock Budgie); libadwaita applications
  follow `color-scheme`.  Standalone, run an XSETTINGS daemon
  (e.g. `xsettingsd`) or set `gtk-theme-name` in `~/.config/gtk-3.0/settings.ini`.
* Show what a theme gives the window manager:

      /usr/libexec/openbox-budgie/openbox-budgie-decor-probe --theme Arc --png /tmp/probe

  prints borders, title and button rectangles as JSON and renders frames.
* Themes without `.ssd` styling still work (libmetacity uses the generic
  headerbar styles).
* Translucent glitches or black corners: a driver problem with ARGB
  windows can be ruled out with `OPENBOX_BUDGIE_NO_ARGB=1`.
* Double shadows: make sure the compositor uses the shipped
  `/etc/xdg/openbox-budgie/picom.conf`. If you have a custom picom config,
  check that `shadow-exclude` contains `_GTK_FRAME_EXTENTS@:c` for client
  decorations and `_OB_BUDGIE_FRAME_SHADOW:c = 1` for Openbox Budgie frames.
* Fragments attached to a window border after dragging in Debian Trixie:
  older versions of Openbox Budgie reported only the visible borders to
  picom. Upgrade to a build that reports the full frame extents. If you
  need a workaround for an older build, set `force-win-blend = true;` in
  `~/.config/openbox-budgie/picom.conf` (under `$XDG_CONFIG_HOME` if set)
  and log out and back in. If the file is absent, start by copying the
  shipped config there. Forcing blending globally can increase rendering
  load, so remove the override after upgrading.

## Shortcuts

* A Budgie shortcut that uses the same key as an rc.xml binding replaces it
  ("Budgie shortcut ... replaces the rc.xml binding" in the log).
* A media key that does nothing: gnome-settings-daemon grabs media keys
  through `org.gnome.Shell`; if the key is used by a window manager
  shortcut, the grab is refused (as with mutter) and the log shows it.
* Keys the keyboard does not have (e.g. `XF86Keyboard`) are skipped.

## Display settings

* "Keep these display settings?" reverts after 20 seconds.  Confirmed
  layouts are stored in `~/.config/openbox-budgie/monitors.ini`; delete the
  file (or a section) to forget a layout.
* Fractional scaling and night light are not available on this X11 backend.
* `xrandr` changes made outside the display settings are kept until the
  monitor set changes or the window manager restarts.

## Keyboard layouts

Layouts come from Budgie/GNOME's input sources; `setxkbmap` (package
x11-xkb-utils) must be installed.  If you manage layouts another way (e.g.
`setxkbmap` in autostart), clear `org.gnome.desktop.input-sources sources`
so the window manager leaves the keymap alone.

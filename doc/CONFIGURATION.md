# Configuration

Openbox Budgie uses Openbox's configuration format (`rc.xml`, `menu.xml`)
in its own directories:

| File | Location |
|---|---|
| user configuration | `$XDG_CONFIG_HOME/openbox-budgie/rc.xml` (normally `~/.config/openbox-budgie/rc.xml`) |
| system defaults | `/etc/xdg/openbox-budgie/rc.xml`, `menu.xml`, `picom.conf` |
| stored display layouts | `~/.config/openbox-budgie/monitors.ini` |
| standalone autostart | `~/.config/openbox-budgie/autostart` |
| session environment variables | `/etc/xdg/openbox-budgie/environment`, then `~/.config/openbox-budgie/environment` (read by `openbox-budgie-session`) |

`openbox-budgie --reconfigure` reloads the configuration.

## Importing an Openbox configuration

Openbox Budgie never reads, moves or rewrites `~/.config/openbox`.  To
start from an existing Openbox setup, copy it explicitly:

    openbox-budgie --import-openbox-config          # keeps existing files
    openbox-budgie --import-openbox-config --force  # replaces them

This copies `rc.xml`, `menu.xml`, `autostart` and `environment`.  When an
Openbox configuration exists and no Openbox Budgie one does, a hint is
logged at startup.

What changes compared with Openbox:

* `<theme><name>` and Openbox themes are ignored: decorations, menus and
  popups use the GTK theme.  `<keepBorder>` is ignored.
* `<titleLayout>` is translated to a GTK button layout (`N` menu, `I`
  minimize, `M` maximize, `C` close, `L` title; `S` and `D` are dropped).
  `<buttonLayout>menu:minimize,maximize,close</buttonLayout>` sets it in GTK
  syntax directly.
* Only `<font place="ActiveWindow">` is used (window titles); menus and
  popups use the GTK font.
* New: `<theme><minBorder>`, `<resize><edgeTiling>`, `<compositor><command>`,
  actions `Tile`, `ToggleTile`, `Untile`, `SwitchInputSource` and the
  `Budgie*` actions (see below).

## Settings precedence

In **Budgie mode** (the Budgie session, or `--budgie`) Budgie's settings are
the authority for behaviour both they and rc.xml describe.  They are applied
after rc.xml and win; the window manager does not copy them into rc.xml and
does not write them (except `num-workspaces` after a workspace applet
request, as mutter does).  budgie-daemon keeps
`com.solus-project.budgie-wm` in sync with the GNOME keys below, so these
are read:

| Behaviour | Setting (Budgie mode) | rc.xml / standalone |
|---|---|---|
| Button layout | `org.gnome.desktop.wm.preferences button-layout` | `<titleLayout>`/`<buttonLayout>`, else GTK `gtk-decoration-layout` |
| Title font | `org.gnome.desktop.wm.preferences titlebar-font`, `titlebar-uses-system-font` | `<font place="ActiveWindow">`, else GTK theme |
| GTK theme, dark preference, font, DPI, scale | XSETTINGS from gnome-settings-daemon | XSETTINGS / `settings.ini` |
| Dark title bars, menus and popups | `org.gnome.desktop.interface color-scheme` = `prefer-dark` (Budgie's "Dark theme" switch) | XSETTINGS `Gtk/ApplicationPreferDarkTheme` |
| UI scale | `org.gnome.desktop.interface scaling-factor` | GDK's scale |
| Focus model | `org.gnome.desktop.wm.preferences focus-mode` (click / sloppy / mouse), `auto-raise`, `auto-raise-delay` | `<focus>` |
| Center new windows | `org.gnome.mutter center-new-windows` | `<placement>` |
| Edge tiling | `org.gnome.mutter edge-tiling` | `<resize><edgeTiling>` |
| Attach modal dialogs | `org.gnome.mutter attach-modal-dialogs` | off |
| Workspaces | `org.gnome.desktop.wm.preferences num-workspaces` (1-8), `workspace-names` | `<desktops>` |
| Titlebar double/middle/right click | `org.gnome.desktop.wm.preferences action-*-click-titlebar` | `<mouse>` Titlebar bindings |
| Shortcuts | `org.gnome.desktop.wm.keybindings`, `org.gnome.mutter.keybindings`, `com.solus-project.budgie-wm` | `<keyboard>` |
| Overlay key | `org.gnome.mutter overlay-key` | not used |
| Alt+Tab scope | `com.solus-project.budgie-wm show-all-windows-tabswitcher` | `NextWindow <allDesktops>` |
| Keyboard layouts | `org.gnome.desktop.input-sources` | not managed |
| Wallpaper | `org.gnome.desktop.background` `picture-uri`, `picture-options`, colours (Budgie points `picture-uri` at its own wallpaper; `picture-uri-dark` is not used, as in stock Budgie) | not managed |

Budgie Desktop Settings controls with no effect: `enable-unredirect`
(compositor-specific; picom decides), `org.gnome.mutter dynamic-workspaces`
(logged; static workspaces are used).  Notification pausing and night light
on fullscreen are handled by Budgie itself from the EWMH fullscreen state.

## Per-application rules

Openbox's `<applications>` rules work unchanged, in the Budgie session too.
For example, to open every resizable window maximized, put this in
`~/.config/openbox-budgie/rc.xml` (copy `/etc/xdg/openbox-budgie/rc.xml`
there first if you have no `rc.xml` yet, and replace its example
`<applications>` section):

```xml
<applications>
  <application type="normal">
    <maximized>yes</maximized>
  </application>
</applications>
```

then run `openbox-budgie --reconfigure`.  Rules apply when a window first
appears.  `type="normal"` leaves dialogs, utility windows and splash
screens alone, and windows that cannot be resized (fixed minimum = maximum
size) are never maximized.  To keep a particular application unmaximized,
add a later rule for it, e.g.
`<application class="XTerm"><maximized>no</maximized></application>`
(later matching rules win; `xprop WM_CLASS` shows a window's class).

## Budgie actions

Usable in rc.xml in any mode; each falls back when the Budgie component is
not running:

| Action | Budgie component | Fallback |
|---|---|---|
| `BudgieMainMenu` | panel application menu | `root-menu` |
| `BudgieRunDialog` | `budgie-run-dialog` | message |
| `BudgieToggleRaven`, `BudgieToggleNotifications`, `BudgieClearNotifications` | Raven | message |
| `BudgiePowerDialog` | power dialog | message |
| `BudgieScreenshot` `<mode>full\|region\|window</mode>` | screenshot settings command, screenshot control | screenshot application |
| `BudgieSwitcher` `<backward>yes</backward>` | budgie-daemon switcher | message |
| `BudgieWindowMenu` | MenuManager window menu | `client-menu` |
| `BudgieDesktopMenu` | MenuManager desktop menu | `root-menu` |
| `SwitchInputSource` `<direction>backward</direction>` | input sources | - |

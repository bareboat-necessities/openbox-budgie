# Architecture

Openbox Budgie is Openbox's window manager core (C, GLib, Xlib, autotools)
with a new visual layer and a Budgie integration layer.  The code keeps four
boundaries:

| Layer | Code | Responsibility |
|---|---|---|
| Window management and X11 protocol | `openbox/client.c`, `event.c`, `screen.c`, `focus*.c`, `stacking.c`, `place.c`, `moveresize.c`, `actions/`, `obt/` | Unchanged Openbox behaviour: ICCCM/EWMH, focus, stacking, placement, workspaces, transients, bindings, actions, per-app rules. Additions: `_GTK_FRAME_EXTENTS`, `_GTK_THEME_VARIANT`, `_GTK_SHOW_WINDOW_MENU`, edge tiling, attached modal dialogs. |
| Decoration measurement, rendering, hit testing | `openbox/decor.h`, `decor.c`, `decor_metacity.c`, `frame.c` | One geometry for drawing, input, placement and `_NET_FRAME_EXTENTS`. |
| Other GTK UI | `gtkui.c`, `menuframe.c`, `prompt.c`, `popup.c`, `focus_cycle_popup.c` | Menus, dialogs, OSD popups, the fallback window switcher. |
| Budgie settings, D-Bus, shortcuts, session | `openbox/budgie/*`, `actions/budgie.c`, `compositor.c` | Only active in Budgie mode. |

## The decoration interface

`decor.h` is the only interface between window management and appearance.
For a frame *state* (type, focus, maximized/tiled/fullscreen/shaded,
allowed actions, theme variant) a backend returns an `ObDecorGeometry`:

* `visible` borders: drawn, used by placement/maximization/struts/edge
  resistance;
* `invisible` borders: transparent margin for shadows and resizing (only
  with a compositing manager, never when maximized/fullscreen);
* `resize`: the input-sensitive part of the invisible border;
* title and button rectangles, corner radii.

The client window's `_NET_FRAME_EXTENTS` describes the full X frame,
including the invisible borders. The outer frame's `_GTK_FRAME_EXTENTS`
describes just the invisible borders when Openbox draws them.

`decor_hit_test()` classifies a point using only this geometry, so the
button you see is exactly the button you click.  Borders are cached per
state and the cache is invalidated only when a real setting changes (GTK
theme, font, icon theme, button layout, RTL, compositing, scale, DPI).

### Backend choice: libmetacity

Debian 13 ships `libmetacity-dev` 3.56.  Its `META_THEME_TYPE_GTK` backend
styles server-side decorations with `GtkStyleContext` on the active GTK
theme's `window.background.ssd > decoration`, `headerbar.titlebar`,
`label.title` and `button.titlebutton.*` CSS nodes, computes borders from
the theme's CSS (border, padding, margin, min sizes, box-shadow extents),
supports integer scaling, titlebar fonts, button layouts with RTL
inversion, theme variants, focus/maximized/tiled/fullscreen/shaded flags,
and draws shadows and rounded corners in the invisible border when
composited.  The evaluation (see `tools/decor-probe`, installed as
`/usr/libexec/openbox-budgie/openbox-budgie-decor-probe`) showed geometry
and rendering that match GTK headerbars; buttons are reported per frame
size, and the API maps cleanly onto the decoration interface, so it is
used instead of a hand-written GTK/Cairo renderer.  Limitations inherited
from it: no shade/all-desktops titlebar buttons (Openbox's `S` and `D`
layout letters are ignored), no separate disabled button state (buttons
of unavailable actions are omitted), urgency is shown by flashing the
focused appearance (Openbox behaviour).

### Frames

`frame.c` creates one frame window per client.  It holds the client and up
to four *strip* windows (top, bottom, left, right) whose background
pixmaps carry the rendered decoration.  Memory is proportional to the
decoration area, exposures are handled by the X server, and redraws happen
only on state, size, title, icon or setting changes.

* With a compositing manager (`_NET_WM_CM_Sn` owned, tracked with XFixes)
  frames use a 32-bit ARGB visual; GTK theme shadows and antialiased
  corners are drawn in the invisible border; the input shape is the
  visible frame plus the resize margin, so clicks in a shadow reach the
  window below; `_OB_BUDGIE_FRAME_SHADOW=1` tells picom not to add a second
  shadow.
* Without one, there are no invisible borders, rounded corners are cut with
  a bounding shape, and thin themes get a minimum border
  (`<theme><minBorder>`) so windows stay resizable.

### Client-side decorations

Clients that draw their own frame (GTK 3 HeaderBar, GTK 4/libadwaita) set
Motif hints without decorations and, when composited, `_GTK_FRAME_EXTENTS`.
Their frame has *negative* visible borders: the visible window is the
client minus its shadow, so smart placement, maximizing, tiling and edge
resistance work on what the user sees, and no titlebar is added.  GTK
removes its shadow when maximized and the frame follows.

## X11 event ownership

The window manager keeps Openbox's own Xlib connection and event queue
(`obt/xqueue.c`) for everything it manages.  GTK opens a second,
independent connection through GDK.  X delivers events per connection, so
GDK never drains window-manager events and vice versa; both event sources
run in the same GLib main loop.  Application windows are never embedded as
GTK widgets.

Grab hand-over for GTK menus: menus are opened from bindings while the
server holds a passive-grab-triggered grab for the window manager.  Before
popping up, the window manager releases its pointer/keyboard grabs at the
event's timestamp and gives GTK a synthetic trigger event with the same
timestamp.  While a menu is open input goes only to GTK.  Activated entries
run from an idle callback after GDK's connection is synchronised, so actions
that grab again (interactive move/resize) succeed.  Tests check that no grab
is left behind.

## Budgie adapter

See [INTEGRATION.md](INTEGRATION.md).  In Budgie mode the window manager
reads Budgie/GNOME settings, registers the D-Bus services Budgie components
and gnome-settings-daemon expect from budgie-wm, forwards menus, the
switcher, Raven, the panel menu and the power dialog to Budgie, and falls
back to its own GTK UI when a component is not running.

## Accessibility

GTK widgets (menus, dialogs, popups, the switcher) carry GTK's
accessibility.  Window decorations are custom-drawn pixmaps and are not
exposed to assistive technologies, like any X11 window manager's frames;
keyboard access to window actions is through the window menu (Alt+Space)
and shortcuts.

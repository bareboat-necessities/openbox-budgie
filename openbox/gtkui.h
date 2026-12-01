/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   gtkui.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* GTK integration for the window-manager-owned user interface.

   X11 event ownership: the window manager keeps its own Xlib connection
   (obt_display) and event queue for everything related to managing
   windows.  GTK opens a second, independent connection through GDK.  Each
   connection has its own event queue, so neither can drain the other's
   events; GTK only ever sees events for the windows it created (menus,
   dialogs, popups) and the root-window properties it reads (XSETTINGS).
   Both event sources are dispatched by the same GLib main loop. */

#ifndef __ob_gtkui_h
#define __ob_gtkui_h

#include <glib.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include "obrender/render.h"

struct _ObClient;

/*! Open GTK's display connection.  Must run after the WM's own connection
  is open and before any GTK UI is used. */
gboolean gtkui_init(gint *argc, gchar ***argv);

void gtkui_startup(gboolean reconfig);
void gtkui_shutdown(gboolean reconfig);

/*! Re-read every setting that affects decorations and apply changes to
  all frames.  Coalesced in an idle callback, so it is cheap to call from
  any change notification. */
void gtkui_queue_settings_update(void);

/*! The current integer window scaling factor */
gint gtkui_scale(void);

/*! A client's icon as a pixbuf of (at most) @size pixels square.  Returns a
  new reference, or NULL. */
GdkPixbuf *gtkui_client_icon(struct _ObClient *c, gint size);

/*! Convert an RrImage to a pixbuf, picking the best original size */
GdkPixbuf *gtkui_rrimage_to_pixbuf(RrImage *img, gint size);

/*! The default window icon in RrPixel32 format (owned by gtkui) */
const RrPixel32 *gtkui_default_icon(gint *w, gint *h);

/*! An X pixel value (default visual) for a named colour of the GTK theme,
  e.g. "theme_selected_bg_color" */
gulong gtkui_theme_pixel(const gchar *color_name);

/*! An X server timestamp for GTK grabs from the WM's current event */
guint32 gtkui_event_time(void);

#endif

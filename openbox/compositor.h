/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   compositor.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Compositing is done by a separate X11 compositing manager (picom by
   default in the Budgie session).  The window manager only

    - tracks whether a compositing manager owns _NET_WM_CM_Sn, switching
      frames between translucent (shadows, invisible resize borders,
      antialiased rounded corners) and opaque (shaped) rendering, and
    - optionally starts and stops one helper process for the session,
      never when another compositing manager is already running. */

#ifndef __ob_compositor_h
#define __ob_compositor_h

#include <glib.h>
#include <X11/Xlib.h>

void compositor_startup(gboolean reconfig);
void compositor_shutdown(gboolean reconfig);

/*! Is a compositing manager running on our screen */
gboolean compositor_active(void);

/*! Handle XFixes selection events; returns TRUE if the event was used */
gboolean compositor_handle_event(XEvent *e);

/*! The process id of the helper we started, or 0 */
GPid compositor_helper_pid(void);

#endif

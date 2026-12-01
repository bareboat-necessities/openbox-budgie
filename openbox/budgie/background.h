/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   background.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* The desktop background in Budgie mode.  budgie-wm painted the wallpaper
   itself; here it is drawn into a root window pixmap from
   org.gnome.desktop.background (picture-uri / picture-uri-dark,
   picture-options, primary-color, secondary-color, color-shading-type) and
   published through _XROOTPMAP_ID/ESETROOT_PMAP_ID so compositing managers
   and pseudo-transparent clients can use it.  It is redrawn when the
   settings or the screen layout change. */

#ifndef __ob_budgie_background_h
#define __ob_budgie_background_h

#include <glib.h>

void background_startup(void);
void background_shutdown(void);
/*! Redraw (after a screen layout change) */
void background_queue_update(void);

#endif

/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   displayconfig.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

#ifndef __ob_budgie_displayconfig_h
#define __ob_budgie_displayconfig_h

#include <gio/gio.h>
#include <X11/Xlib.h>

void displayconfig_startup(GDBusConnection *bus);
void displayconfig_shutdown(void);
/*! XRandR events; returns TRUE if used */
gboolean displayconfig_handle_xevent(XEvent *e);

#endif

/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   endsession.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* org.gnome.SessionManager.EndSessionDialog at
   /org/gnome/SessionManager/EndSessionDialog on the org.gnome.Shell name,
   which budgie-session (like gnome-session) asks to confirm logout,
   restart and shutdown.  Requests are forwarded to budgie-daemon's dialog
   (org.budgie_desktop.Session.EndSessionDialog) and its answers relayed
   back; when that dialog is not running a GTK confirmation dialog is
   shown instead, so the session can still end. */

#ifndef __ob_budgie_endsession_h
#define __ob_budgie_endsession_h

#include <gio/gio.h>

void endsession_startup(GDBusConnection *bus);
void endsession_shutdown(void);

#endif

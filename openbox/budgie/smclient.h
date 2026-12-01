/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   smclient.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Registration with budgie-session over D-Bus.

   The session starts the window manager in its WindowManager phase with
   X-GNOME-Autostart-Notify=true, and waits until the program registers
   with the DESKTOP_AUTOSTART_ID it was given before starting the panel.
   Openbox's XSMP client (session.c) does that when the session offers
   XSMP; otherwise this module registers through
   org.gnome.SessionManager.RegisterClient, answers QueryEndSession /
   EndSession, and exits on Stop. */

#ifndef __ob_budgie_smclient_h
#define __ob_budgie_smclient_h

#include <gio/gio.h>

void smclient_startup(GDBusConnection *bus);
void smclient_shutdown(void);

#endif

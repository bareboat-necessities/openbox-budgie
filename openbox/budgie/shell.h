/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   shell.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* org.gnome.Shell on the session bus, at /org/gnome/Shell, with the parts
   of the interface gnome-settings-daemon 48 uses (the same subset
   budgie-wm's ShellShim provided):

     GrabAccelerator(s accelerator, u modeFlags, u grabFlags) -> u action
     GrabAccelerators(a(suu)) -> au
     UngrabAccelerator(u action) -> b
     UngrabAccelerators(au) -> b
     ShowOSD(a{sv})                 forwarded to Budgie's OSD
     signal AcceleratorActivated(u action, a{sv} parameters)

   The end-session dialog object on the same name is in endsession.c. */

#ifndef __ob_budgie_shell_h
#define __ob_budgie_shell_h

#include <gio/gio.h>

void shell_startup(GDBusConnection *bus);
void shell_shutdown(void);

/*! Emit AcceleratorActivated for an accelerator action */
void shell_emit_accelerator_activated(guint action, guint32 timestamp);

/*! TRUE while we own org.gnome.Shell */
gboolean shell_owns_name(void);

#endif

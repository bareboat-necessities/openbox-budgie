/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   keybindings.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Keyboard shortcuts in Budgie mode.  See keymerge.h for who owns a key.
   Shortcut settings come from org.gnome.desktop.wm.keybindings,
   org.gnome.mutter.keybindings, org.gnome.mutter (overlay-key) and
   com.solus-project.budgie-wm.  Changing them triggers a reconfigure,
   which rebuilds rc.xml bindings and re-applies these on top. */

#ifndef __ob_budgie_keybindings_h
#define __ob_budgie_keybindings_h

#include <glib.h>

void keybindings_startup(gboolean reconfig);
void keybindings_shutdown(gboolean reconfig);

/*! org.gnome.Shell.GrabAccelerator: returns the action id, 0 if the key
  is invalid or already taken */
guint keybindings_grab_accelerator(const gchar *accel, const gchar *sender);
/*! org.gnome.Shell.UngrabAccelerator; only the grabbing client may */
gboolean keybindings_ungrab_accelerator(guint action, const gchar *sender);
/*! Release everything a D-Bus client grabbed (it left the bus) */
void keybindings_ungrab_accelerators_of(const gchar *sender);
/*! Run by the accelerator binding */
void keybindings_accelerator_activated(guint action, guint32 timestamp);

/*! A Budgie service that some shortcuts use appeared or vanished */
void keybindings_service_changed(void);

/*! Number of accelerators currently grabbed (diagnostics/tests) */
guint keybindings_n_accelerators(void);

#endif

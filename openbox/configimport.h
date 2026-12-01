/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   configimport.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Openbox Budgie reads its own configuration (~/.config/openbox-budgie,
   /etc/xdg/openbox-budgie) and never moves, rewrites or silently loads
   ~/.config/openbox.  Users who want their Openbox setup run
   `openbox-budgie --import-openbox-config`, which copies the files. */

#ifndef __ob_configimport_h
#define __ob_configimport_h

#include <glib.h>

/*! Copy rc.xml, menu.xml, autostart and environment from the Openbox
  configuration directory.  Existing files are only replaced with @force.
  Prints what was done.  Returns FALSE on errors. */
gboolean configimport_run(gboolean force);

/*! Log a hint when an Openbox configuration exists but ours does not */
void configimport_show_hint(void);

#endif

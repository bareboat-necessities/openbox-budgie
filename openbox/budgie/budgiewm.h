/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   budgiewm.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* org.budgie_desktop.BudgieWM at /org/budgie_desktop/BudgieWM, as provided
   by budgie-wm 10.9:

     StoreFocused()                       remember the focused window
     RestoreFocused()                     focus it again
     AppendNewWorkspace(u time) -> i      new workspace index, -1 at 8
     RemoveWorkspaceByIndex(i index, u time)

   The workspaces applet of budgie-panel uses the workspace methods. */

#ifndef __ob_budgie_budgiewm_h
#define __ob_budgie_budgiewm_h

#include <gio/gio.h>

#define BUDGIEWM_MAX_WORKSPACES 8

void budgiewm_startup(GDBusConnection *bus);
void budgiewm_shutdown(void);

/* the operations, also used by tests through D-Bus */
gint budgiewm_append_workspace(void);
gboolean budgiewm_remove_workspace(gint index);

#endif

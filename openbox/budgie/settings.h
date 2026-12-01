/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   settings.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Budgie and GNOME settings used in Budgie mode.  The window manager only
   reads these settings, with one exception: workspace changes requested
   over org.budgie_desktop.BudgieWM are written to num-workspaces, which is
   what mutter does with static workspaces; the change notification that
   follows is recognised and not applied twice.  budgie-daemon keeps
   com.solus-project.budgie-wm and the GNOME keys in sync, so the GNOME keys
   below are the effective values. */

#ifndef __ob_budgie_settings_h
#define __ob_budgie_settings_h

#include <glib.h>
#include <gio/gio.h>

void settings_startup(void);
void settings_shutdown(void);

/*! Apply behaviour settings to the window manager's configuration
  (run after rc.xml has been parsed, so these take precedence) */
void settings_apply(void);
/*! Apply settings that are expressed as mouse bindings */
void settings_apply_bindings(void);

/*! A GSettings object if the schema is installed, else NULL (owned) */
GSettings *settings_get(const gchar *schema);

gchar *budgie_settings_button_layout(void);
gchar *budgie_settings_titlebar_font(void);
gint budgie_settings_scaling_factor(void);

gboolean settings_attach_modal_dialogs(void);
gboolean settings_edge_tiling(void);
gboolean settings_center_new_windows(void);
gboolean settings_show_all_windows_tabswitcher(void);

/*! Set num-workspaces as the result of a BudgieWM request */
void settings_set_num_workspaces(guint n);

#endif

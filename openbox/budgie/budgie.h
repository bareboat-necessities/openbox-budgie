/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   budgie.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Budgie session integration.

   In Budgie mode (--budgie, or XDG_CURRENT_DESKTOP containing "Budgie"
   unless --no-budgie is given) the window manager

    - uses Budgie's GSettings as the authority for overlapping behaviour
      (settings.c),
    - provides the D-Bus services budgie-wm provided and Trixie's Budgie
      components consume: org.gnome.Shell (accelerators, OSD,
      end-session dialog forwarding: shell.c, endsession.c),
      org.budgie_desktop.BudgieWM (budgiewm.c) and
      org.gnome.Mutter.DisplayConfig (displayconfig.c),
    - binds Budgie's keyboard shortcuts (keybindings.c), manages input
      sources (inputsources.c), draws the desktop background
      (background.c), and registers with budgie-session (smclient.c),
    - forwards window/desktop menus, the window switcher, Raven, the panel
      menu and the power dialog to the Budgie components that implement
      them, falling back to its own GTK UI when they are not running.

   In standalone mode none of these services are registered. */

#ifndef __ob_budgie_h
#define __ob_budgie_h

#include <glib.h>
#include <gio/gio.h>
#include <X11/Xlib.h>

struct _ObClient;

typedef enum {
    BUDGIE_MODE_AUTO,
    BUDGIE_MODE_ON,
    BUDGIE_MODE_OFF
} BudgieModeRequest;

/*! Budgie components we talk to (clients of their services) */
typedef enum {
    BUDGIE_SERVICE_RAVEN,
    BUDGIE_SERVICE_PANEL,
    BUDGIE_SERVICE_MENU_MANAGER,
    BUDGIE_SERVICE_TAB_SWITCHER,
    BUDGIE_SERVICE_POWER_DIALOG,
    BUDGIE_SERVICE_SCREENSHOT,
    BUDGIE_SERVICE_OSD,
    BUDGIE_SERVICE_END_SESSION_DIALOG,
    BUDGIE_NUM_SERVICES
} BudgieService;

void budgie_request_mode(BudgieModeRequest req);
/*! Is Budgie integration active */
gboolean budgie_mode(void);

void budgie_startup(gboolean reconfig);
void budgie_shutdown(gboolean reconfig);

/*! Keyboard/mouse settings are applied after rc.xml bindings exist */
void budgie_bindings_startup(gboolean reconfig);
void budgie_bindings_shutdown(gboolean reconfig);

/*! X events for the display and keyboard services */
void budgie_handle_xevent(XEvent *e);

/*! The session bus, or NULL outside Budgie mode */
GDBusConnection *budgie_bus(void);

/*! Is a Budgie component currently on the bus */
gboolean budgie_service_available(BudgieService s);
const gchar *budgie_service_name(BudgieService s);

/*! Call a method of a Budgie component, asynchronously.  Returns FALSE
  (and does nothing) when the component is not running. */
gboolean budgie_service_call(BudgieService s, const gchar *method,
                             GVariant *params);

/*! Show the window menu for a client: Budgie's MenuManager in Budgie mode
  when it runs, else the GTK client-menu */
void budgie_show_window_menu(struct _ObClient *c, gint x, gint y,
                             guint button, guint32 time);

/*! Effective behaviour settings (Budgie settings in Budgie mode, rc.xml
  or defaults otherwise) */
gboolean budgie_attach_modal_dialogs(void);
gboolean budgie_edge_tiling(void);
gboolean budgie_center_new_windows(void);

/*! Request a reconfigure (debounced), e.g. after shortcut settings
  changed */
void budgie_queue_reconfigure(void);

#endif

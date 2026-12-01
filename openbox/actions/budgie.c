/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   budgie.c for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Actions that hand work to Budgie desktop components.  They can be used in
   rc.xml in any mode; each one falls back to Openbox Budgie's own UI (or
   does nothing and logs why) when the component is not running.

     BudgieMainMenu            panel application menu (overlay key)
     BudgieRunDialog           budgie-run-dialog
     BudgieToggleRaven / BudgieToggleNotifications / BudgieClearNotifications
     BudgiePowerDialog         Budgie's power dialog
     BudgieScreenshot <mode>full|region|window</mode>
     BudgieSwitcher <backward>yes|no</backward>   budgie-daemon switcher
     BudgieWindowMenu / BudgieDesktopMenu
     BudgieAccelerator <id>N</id>   (internal: org.gnome.Shell accelerators)
     SwitchInputSource <direction>forward|backward</direction>          */

#include "openbox/actions.h"
#include "openbox/client.h"
#include "openbox/menu.h"
#include "openbox/screen.h"
#include "openbox/event.h"
#include "openbox/debug.h"
#include "openbox/budgie/budgie.h"
#include "openbox/budgie/settings.h"
#include "openbox/budgie/keybindings.h"
#include "openbox/budgie/inputsources.h"
#include "obt/display.h"

#include <string.h>

typedef enum {
    B_MAIN_MENU,
    B_RUN_DIALOG,
    B_TOGGLE_RAVEN,
    B_TOGGLE_NOTIFICATIONS,
    B_CLEAR_NOTIFICATIONS,
    B_POWER_DIALOG,
    B_SCREENSHOT,
    B_SWITCHER,
    B_WINDOW_MENU,
    B_DESKTOP_MENU,
    B_ACCELERATOR,
    B_INPUT_SOURCE
} Kind;

typedef struct {
    Kind kind;
    gchar *mode;       /* screenshot mode */
    gboolean backward;
    guint id;
} Options;

static gboolean run_func(ObActionsData *data, gpointer options);

static gpointer setup(xmlNodePtr node, Kind kind)
{
    Options *o = g_slice_new0(Options);
    xmlNodePtr n;

    o->kind = kind;
    if ((n = obt_xml_find_node(node, "mode")))
        o->mode = obt_xml_node_string(n);
    if ((n = obt_xml_find_node(node, "backward")))
        o->backward = obt_xml_node_bool(n);
    if ((n = obt_xml_find_node(node, "direction"))) {
        gchar *s = obt_xml_node_string(n);
        o->backward = !g_ascii_strcasecmp(s, "backward") ||
            !g_ascii_strcasecmp(s, "previous");
        g_free(s);
    }
    if ((n = obt_xml_find_node(node, "id")))
        o->id = obt_xml_node_int(n);
    return o;
}

#define SETUP(name, kind) \
    static gpointer setup_##name(xmlNodePtr node) { return setup(node, kind); }
SETUP(main_menu, B_MAIN_MENU)
SETUP(run_dialog, B_RUN_DIALOG)
SETUP(toggle_raven, B_TOGGLE_RAVEN)
SETUP(toggle_notifications, B_TOGGLE_NOTIFICATIONS)
SETUP(clear_notifications, B_CLEAR_NOTIFICATIONS)
SETUP(power_dialog, B_POWER_DIALOG)
SETUP(screenshot, B_SCREENSHOT)
SETUP(switcher, B_SWITCHER)
SETUP(window_menu, B_WINDOW_MENU)
SETUP(desktop_menu, B_DESKTOP_MENU)
SETUP(accelerator, B_ACCELERATOR)
SETUP(input_source, B_INPUT_SOURCE)

static void free_func(gpointer options)
{
    Options *o = options;
    g_free(o->mode);
    g_slice_free(Options, o);
}

void action_budgie_startup(void)
{
    actions_register("BudgieMainMenu", setup_main_menu, free_func, run_func);
    actions_register("BudgieRunDialog", setup_run_dialog, free_func,
                     run_func);
    actions_register("BudgieToggleRaven", setup_toggle_raven, free_func,
                     run_func);
    actions_register("BudgieToggleNotifications", setup_toggle_notifications,
                     free_func, run_func);
    actions_register("BudgieClearNotifications", setup_clear_notifications,
                     free_func, run_func);
    actions_register("BudgiePowerDialog", setup_power_dialog, free_func,
                     run_func);
    actions_register("BudgieScreenshot", setup_screenshot, free_func,
                     run_func);
    actions_register("BudgieSwitcher", setup_switcher, free_func, run_func);
    actions_register("BudgieWindowMenu", setup_window_menu, free_func,
                     run_func);
    actions_register("BudgieDesktopMenu", setup_desktop_menu, free_func,
                     run_func);
    actions_register("BudgieAccelerator", setup_accelerator, free_func,
                     run_func);
    actions_register("SwitchInputSource", setup_input_source, free_func,
                     run_func);
}

static void spawn(const gchar *cmd)
{
    GError *e = NULL;
    if (!g_spawn_command_line_async(cmd, &e)) {
        g_message("Unable to run \"%s\": %s", cmd, e->message);
        g_error_free(e);
    }
}

static gboolean have_program(const gchar *name)
{
    gchar *p = g_find_program_in_path(name);
    gboolean r = p != NULL;
    g_free(p);
    return r;
}

static gchar *budgie_wm_string(const gchar *key)
{
    GSettings *gs = budgie_mode() ?
        settings_get("com.solus-project.budgie-wm") : NULL;
    GSettingsSchema *schema;
    gchar *v = NULL;

    if (!gs) return NULL;
    g_object_get(gs, "settings-schema", &schema, NULL);
    if (g_settings_schema_has_key(schema, key))
        v = g_settings_get_string(gs, key);
    g_settings_schema_unref(schema);
    return v;
}

static gboolean budgie_wm_bool(const gchar *key)
{
    GSettings *gs = budgie_mode() ?
        settings_get("com.solus-project.budgie-wm") : NULL;
    GSettingsSchema *schema;
    gboolean v = FALSE;

    if (!gs) return FALSE;
    g_object_get(gs, "settings-schema", &schema, NULL);
    if (g_settings_schema_has_key(schema, key))
        v = g_settings_get_boolean(gs, key);
    g_settings_schema_unref(schema);
    return v;
}

static void show_menu_at_pointer(const gchar *name, ObClient *c)
{
    GravityPoint pos;
    gint x, y;

    screen_pointer_pos(&x, &y);
    GRAVITY_COORD_SET(pos.x, x, FALSE, FALSE);
    GRAVITY_COORD_SET(pos.y, y, FALSE, FALSE);
    menu_show((gchar*)name, &pos, screen_monitor_pointer(), TRUE, FALSE, c);
}

static void screenshot(const gchar *mode)
{
    const gchar *cmd_key, *method;
    gchar *cmd;

    if (!g_strcmp0(mode, "region")) {
        cmd_key = "take-region-screenshot-cmd";
        method = "StartAreaSelect";
    } else if (!g_strcmp0(mode, "window")) {
        cmd_key = "take-window-screenshot-cmd";
        method = "StartWindowScreenshot";
    } else {
        cmd_key = "full-screenshot-cmd";
        method = "StartFullScreenshot";
    }
    /* a configured command wins, as with budgie-wm */
    cmd = budgie_wm_string(cmd_key);
    if (cmd && *cmd)
        spawn(cmd);
    else if (!budgie_service_call(BUDGIE_SERVICE_SCREENSHOT, method, NULL)) {
        if (have_program("org.buddiesofbudgie.BudgieScreenshot"))
            spawn("org.buddiesofbudgie.BudgieScreenshot -i");
        else
            g_message("No screenshot tool: Budgie's screenshot service is "
                      "not running");
    }
    g_free(cmd);
}

static gboolean run_func(ObActionsData *data, gpointer options)
{
    Options *o = options;

    switch (o->kind) {
    case B_MAIN_MENU:
        if (budgie_wm_bool("experimental-enable-run-dialog-as-menu"))
            spawn("budgie-run-dialog");
        /* PanelAction.MENU = 1 << 1 */
        else if (!budgie_service_call(BUDGIE_SERVICE_PANEL, "ActivateAction",
                                      g_variant_new("(i)", 1 << 1)))
            show_menu_at_pointer("root-menu", NULL);
        break;
    case B_RUN_DIALOG:
        if (have_program("budgie-run-dialog"))
            spawn("budgie-run-dialog");
        else
            g_message("budgie-run-dialog is not installed");
        break;
    case B_TOGGLE_RAVEN:
        if (!budgie_service_call(BUDGIE_SERVICE_RAVEN, "Toggle", NULL))
            g_message("Raven is not running");
        break;
    case B_TOGGLE_NOTIFICATIONS:
        if (!budgie_service_call(BUDGIE_SERVICE_RAVEN,
                                 "ToggleNotificationsView", NULL))
            g_message("Raven is not running");
        break;
    case B_CLEAR_NOTIFICATIONS:
        if (!budgie_service_call(BUDGIE_SERVICE_RAVEN, "ClearNotifications",
                                 NULL))
            g_message("Raven is not running");
        break;
    case B_POWER_DIALOG:
        if (!budgie_service_call(BUDGIE_SERVICE_POWER_DIALOG, "Toggle", NULL))
            g_message("Budgie's power dialog is not running");
        break;
    case B_SCREENSHOT:
        screenshot(o->mode);
        break;
    case B_SWITCHER:
        if (!budgie_service_call(BUDGIE_SERVICE_TAB_SWITCHER, "ShowSwitcher",
                                 g_variant_new("(b)", o->backward)))
            g_message("Budgie's window switcher is not running");
        break;
    case B_WINDOW_MENU:
        if (data->client) {
            gint x = data->x, y = data->y;
            if (x < 0 || y < 0) screen_pointer_pos(&x, &y);
            budgie_show_window_menu(data->client, x, y,
                                    data->button ? data->button : 3,
                                    event_time());
        }
        break;
    case B_DESKTOP_MENU:
        if (budgie_service_call(BUDGIE_SERVICE_MENU_MANAGER,
                                "ShowDesktopMenu",
                                g_variant_new("(uu)",
                                              data->button ? data->button : 3,
                                              (guint32)event_time())))
        {
            XUngrabPointer(obt_display, event_time());
            XFlush(obt_display);
        } else
            show_menu_at_pointer("root-menu", NULL);
        break;
    case B_ACCELERATOR:
        keybindings_accelerator_activated(o->id, event_time());
        break;
    case B_INPUT_SOURCE:
        inputsources_switch(o->backward);
        break;
    }
    return FALSE;
}

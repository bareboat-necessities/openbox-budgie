/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   budgiewm.c for the Openbox Budgie window manager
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

#include "budgiewm.h"
#include "settings.h"
#include "../openbox.h"
#include "../client.h"
#include "../focus.h"
#include "../screen.h"
#include "../debug.h"
#include "obt/prop.h"
#include "obt/display.h"

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define NAME "org.budgie_desktop.BudgieWM"
#define PATH "/org/budgie_desktop/BudgieWM"

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='org.budgie_desktop.BudgieWM'>"
    "    <method name='StoreFocused'/>"
    "    <method name='RestoreFocused'/>"
    "    <method name='RemoveWorkspaceByIndex'>"
    "      <arg type='i' direction='in' name='index'/>"
    "      <arg type='u' direction='in' name='time'/>"
    "    </method>"
    "    <method name='AppendNewWorkspace'>"
    "      <arg type='u' direction='in' name='time'/>"
    "      <arg type='i' direction='out' name='result'/>"
    "    </method>"
    "  </interface>"
    "</node>";

static GDBusConnection *conn = NULL;
static GDBusNodeInfo *node_info = NULL;
static guint reg_id = 0, own_id = 0;
static Window stored_focus = None;

gint budgiewm_append_workspace(void)
{
    guint n = screen_num_desktops;

    if (n >= BUDGIEWM_MAX_WORKSPACES)
        return -1;
    screen_set_num_desktops(n + 1);
    settings_set_num_workspaces(n + 1);
    return (gint)n;
}

gboolean budgiewm_remove_workspace(gint index)
{
    guint n = screen_num_desktops, i;
    guint target;
    GList *it;
    gchar **names;

    if (index < 0 || (guint)index >= n || n <= 1)
        return FALSE;

    /* windows go to the neighbouring workspace, like mutter */
    target = index > 0 ? (guint)index - 1 : 0;
    for (it = client_list; it; it = g_list_next(it)) {
        ObClient *c = it->data;
        if (c->desktop == DESKTOP_ALL) continue;
        if (c->desktop == (guint)index)
            client_set_desktop(c, target, TRUE, TRUE);
        else if (c->desktop > (guint)index)
            client_set_desktop(c, c->desktop - 1, TRUE, TRUE);
    }

    /* shift the names of the following workspaces down */
    if (screen_desktop_names) {
        names = g_new0(gchar*, n);
        for (i = 0; i < n && screen_desktop_names[i]; ++i)
            if (i != (guint)index)
                names[i < (guint)index ? i : i - 1] =
                    g_strdup(screen_desktop_names[i]);
        OBT_PROP_SETSS(obt_root(ob_screen), NET_DESKTOP_NAMES,
                       (const gchar*const*)names);
        g_strfreev(names);
    }

    if (screen_desktop == (guint)index)
        screen_set_desktop(target, TRUE);
    else if (screen_desktop > (guint)index)
        screen_set_desktop(screen_desktop - 1, TRUE);

    screen_set_num_desktops(n - 1);
    settings_set_num_workspaces(n - 1);
    return TRUE;
}

static void method_call(GDBusConnection *c, const gchar *sender,
                        const gchar *path, const gchar *iface,
                        const gchar *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(method, "StoreFocused")) {
        stored_focus = focus_client ? focus_client->window : None;
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else if (!g_strcmp0(method, "RestoreFocused")) {
        if (stored_focus) {
            GList *it;
            for (it = client_list; it; it = g_list_next(it)) {
                ObClient *cl = it->data;
                if (cl->window == stored_focus) {
                    client_focus(cl);
                    break;
                }
            }
        }
        stored_focus = None;
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else if (!g_strcmp0(method, "AppendNewWorkspace")) {
        guint32 t;
        g_variant_get(params, "(u)", &t);
        g_dbus_method_invocation_return_value(
            inv, g_variant_new("(i)", budgiewm_append_workspace()));
    }
    else if (!g_strcmp0(method, "RemoveWorkspaceByIndex")) {
        gint idx;
        guint32 t;
        g_variant_get(params, "(iu)", &idx, &t);
        /* budgie-wm ignores invalid indexes silently */
        budgiewm_remove_workspace(idx);
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method);
}

static const GDBusInterfaceVTable vtable = { method_call, NULL, NULL, {0} };

static void name_lost(GDBusConnection *c, const gchar *name, gpointer d)
{
    (void)c; (void)d;
    g_message("Unable to own (or lost) the D-Bus name %s", name);
}

void budgiewm_startup(GDBusConnection *bus)
{
    GError *e = NULL;

    conn = g_object_ref(bus);
    node_info = g_dbus_node_info_new_for_xml(introspection_xml, &e);
    g_assert_no_error(e);
    reg_id = g_dbus_connection_register_object(conn, PATH,
                                               node_info->interfaces[0],
                                               &vtable, NULL, NULL, &e);
    if (!reg_id) {
        g_message("Unable to register %s: %s", PATH, e->message);
        g_clear_error(&e);
    }
    own_id = g_bus_own_name_on_connection(conn, NAME,
                                          G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT |
                                          G_BUS_NAME_OWNER_FLAGS_REPLACE,
                                          NULL, name_lost, NULL, NULL);
}

void budgiewm_shutdown(void)
{
    if (!conn) return;
    if (own_id) g_bus_unown_name(own_id);
    own_id = 0;
    if (reg_id) g_dbus_connection_unregister_object(conn, reg_id);
    reg_id = 0;
    g_dbus_node_info_unref(node_info);
    node_info = NULL;
    g_object_unref(conn);
    conn = NULL;
}

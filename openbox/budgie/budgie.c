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

#include "budgie.h"
#include "settings.h"
#include "shell.h"
#include "budgiewm.h"
#include "endsession.h"
#include "displayconfig.h"
#include "inputsources.h"
#include "keybindings.h"
#include "background.h"
#include "smclient.h"
#include "screenshot.h"
#include "../openbox.h"
#include "../client.h"
#include "../config.h"
#include "../menu.h"
#include "../debug.h"
#include "../screen.h"
#include "../gtkui.h"

#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

static BudgieModeRequest requested = BUDGIE_MODE_AUTO;
static gboolean active = FALSE;
static gboolean decided = FALSE;
static GDBusConnection *bus = NULL;
static guint reconfigure_id = 0;

static const struct {
    const gchar *name;
    const gchar *path;
    const gchar *iface;
} services[BUDGIE_NUM_SERVICES] = {
    [BUDGIE_SERVICE_RAVEN] = { "org.budgie_desktop.Raven",
                               "/org/budgie_desktop/Raven",
                               "org.budgie_desktop.Raven" },
    [BUDGIE_SERVICE_PANEL] = { "org.budgie_desktop.Panel",
                               "/org/budgie_desktop/Panel",
                               "org.budgie_desktop.Panel" },
    [BUDGIE_SERVICE_MENU_MANAGER] = { "org.budgie_desktop.MenuManager",
                                      "/org/budgie_desktop/MenuManager",
                                      "org.budgie_desktop.MenuManager" },
    [BUDGIE_SERVICE_TAB_SWITCHER] = { "org.budgie_desktop.TabSwitcher",
                                      "/org/budgie_desktop/TabSwitcher",
                                      "org.budgie_desktop.TabSwitcher" },
    [BUDGIE_SERVICE_POWER_DIALOG] = { "org.buddiesofbudgie.PowerDialog",
                                      "/org/buddiesofbudgie/PowerDialog",
                                      "org.buddiesofbudgie.PowerDialog" },
    [BUDGIE_SERVICE_SCREENSHOT] = {
        "org.buddiesofbudgie.BudgieScreenshotControl",
        "/org/buddiesofbudgie/ScreenshotControl",
        "org.buddiesofbudgie.BudgieScreenshotControl" },
    [BUDGIE_SERVICE_OSD] = { "org.budgie_desktop.BudgieOSD",
                             "/org/budgie_desktop/BudgieOSD",
                             "org.budgie_desktop.BudgieOSD" },
    [BUDGIE_SERVICE_END_SESSION_DIALOG] = {
        "org.budgie_desktop.Session.EndSessionDialog",
        "/org/budgie_desktop/Session/EndSessionDialog",
        "org.budgie_desktop.Session.EndSessionDialog" },
};

static guint watch_ids[BUDGIE_NUM_SERVICES];
static gboolean present[BUDGIE_NUM_SERVICES];
static guint switcher_probe;

void budgie_request_mode(BudgieModeRequest req)
{
    requested = req;
}

static gboolean desktop_is_budgie(void)
{
    const gchar *d = g_getenv("XDG_CURRENT_DESKTOP");
    gchar **parts;
    gboolean ret = FALSE;
    gint i;

    if (!d) return FALSE;
    parts = g_strsplit(d, ":", -1);
    for (i = 0; parts[i]; ++i)
        if (!g_ascii_strcasecmp(parts[i], "Budgie")) ret = TRUE;
    g_strfreev(parts);
    return ret;
}

gboolean budgie_mode(void)
{
    if (!decided) {
        active = requested == BUDGIE_MODE_ON ||
            (requested == BUDGIE_MODE_AUTO && desktop_is_budgie());
        decided = TRUE;
    }
    return active;
}

GDBusConnection *budgie_bus(void)
{
    return bus;
}

const gchar *budgie_service_name(BudgieService s)
{
    return services[s].name;
}

gboolean budgie_service_available(BudgieService s)
{
    return bus && present[s];
}

static void switcher_probed(GObject *src, GAsyncResult *result, gpointer data)
{
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),
                                                   result, NULL);
    if (reply && bus == G_DBUS_CONNECTION(src) &&
        GPOINTER_TO_UINT(data) == switcher_probe)
    {
        const gchar *xml;
        GDBusNodeInfo *node;

        g_variant_get(reply, "(&s)", &xml);
        node = g_dbus_node_info_new_for_xml(xml, NULL);
        if (node) {
            const gchar *iface = services[BUDGIE_SERVICE_TAB_SWITCHER].iface;
            GDBusInterfaceInfo *info = g_dbus_node_info_lookup_interface(node,
                                                                        iface);
            GDBusMethodInfo *show = info ? g_dbus_interface_info_lookup_method(
                info, "ShowSwitcher") : NULL;
            /* Budgie 10.7 requires a window list and ShowSwitcher(u). Use
               our own switcher unless the daemon accepts ShowSwitcher(b). */
            present[BUDGIE_SERVICE_TAB_SWITCHER] = show && show->in_args &&
                show->in_args[0] && !show->in_args[1] &&
                !g_strcmp0(show->in_args[0]->signature, "b");
            g_dbus_node_info_unref(node);
            keybindings_service_changed();
        }
    }
    if (reply) g_variant_unref(reply);
}

static void service_appeared(GDBusConnection *c, const gchar *name,
                             const gchar *owner, gpointer data)
{
    BudgieService s = GPOINTER_TO_INT(data);
    ob_debug("Budgie service %s appeared", name);
    if (s == BUDGIE_SERVICE_TAB_SWITCHER) {
        g_dbus_connection_call(c, owner, services[s].path,
                               "org.freedesktop.DBus.Introspectable",
                               "Introspect", NULL, G_VARIANT_TYPE("(s)"),
                               G_DBUS_CALL_FLAGS_NO_AUTO_START, 3000, NULL,
                               switcher_probed, GUINT_TO_POINTER(++switcher_probe));
        return;
    }
    present[s] = TRUE;
}

static void service_vanished(GDBusConnection *c, const gchar *name,
                             gpointer data)
{
    BudgieService s = GPOINTER_TO_INT(data);
    (void)c;
    if (present[s]) ob_debug("Budgie service %s vanished", name);
    present[s] = FALSE;
    if (s == BUDGIE_SERVICE_TAB_SWITCHER) {
        ++switcher_probe;
        keybindings_service_changed();
    }
}

static void call_done(GObject *src, GAsyncResult *res, gpointer data)
{
    GError *e = NULL;
    GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),
                                                res, &e);
    if (r) g_variant_unref(r);
    else {
        g_message("Budgie call %s failed: %s", (gchar*)data, e->message);
        g_error_free(e);
    }
    g_free(data);
}

gboolean budgie_service_call(BudgieService s, const gchar *method,
                             GVariant *params)
{
    if (!budgie_service_available(s)) {
        if (params) g_variant_unref(g_variant_ref_sink(params));
        return FALSE;
    }
    g_dbus_connection_call(bus, services[s].name, services[s].path,
                           services[s].iface, method, params, NULL,
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, NULL,
                           call_done,
                           g_strdup_printf("%s.%s", services[s].iface,
                                           method));
    return TRUE;
}

void budgie_startup(gboolean reconfig)
{
    GError *e = NULL;
    gint i;

    if (!budgie_mode()) return;

    if (reconfig) {
        settings_apply();
        return;
    }

    ob_debug("Budgie integration enabled");

    bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &e);
    if (!bus) {
        g_message("Budgie mode without a session bus: %s; D-Bus services "
                  "are unavailable", e->message);
        g_clear_error(&e);
    }

    settings_startup();
    settings_apply();

    if (bus) {
        smclient_startup(bus);
        shell_startup(bus);
        endsession_startup(bus);
        budgiewm_startup(bus);
        displayconfig_startup(bus);
        screenshot_startup(bus);
        for (i = 0; i < BUDGIE_NUM_SERVICES; ++i)
            watch_ids[i] = g_bus_watch_name_on_connection(
                bus, services[i].name, G_BUS_NAME_WATCHER_FLAGS_NONE,
                service_appeared, service_vanished,
                GINT_TO_POINTER(i), NULL);
    }
    inputsources_startup();
    background_startup();
}

void budgie_shutdown(gboolean reconfig)
{
    gint i;

    if (!budgie_mode() || reconfig) return;

    if (reconfigure_id) g_source_remove(reconfigure_id);
    reconfigure_id = 0;

    background_shutdown();
    inputsources_shutdown();
    if (bus) {
        ++switcher_probe;
        for (i = 0; i < BUDGIE_NUM_SERVICES; ++i) {
            if (watch_ids[i]) g_bus_unwatch_name(watch_ids[i]);
            present[i] = FALSE;
        }
        screenshot_shutdown();
        displayconfig_shutdown();
        budgiewm_shutdown();
        endsession_shutdown();
        shell_shutdown();
        smclient_shutdown();
    }
    settings_shutdown();
    if (bus) {
        g_dbus_connection_flush_sync(bus, NULL, NULL);
        g_object_unref(bus);
    }
    bus = NULL;
}

void budgie_bindings_startup(gboolean reconfig)
{
    if (!budgie_mode()) return;
    settings_apply_bindings();
    keybindings_startup(reconfig);
}

void budgie_bindings_shutdown(gboolean reconfig)
{
    if (!budgie_mode()) return;
    keybindings_shutdown(reconfig);
}

void budgie_handle_xevent(XEvent *e)
{
    if (!budgie_mode()) return;
    if (displayconfig_handle_xevent(e)) return;
    inputsources_handle_xevent(e);
}

void budgie_show_window_menu(ObClient *c, gint x, gint y, guint button,
                             guint32 time)
{
    GravityPoint pos;

    if (!c) return;
    if (budgie_mode() &&
        budgie_service_call(BUDGIE_SERVICE_MENU_MANAGER, "ShowWindowMenu",
                            g_variant_new("(uuu)", (guint32)c->window,
                                          button, time)))
    {
        /* Budgie's menu pops up at the pointer and grabs it itself */
        XUngrabPointer(obt_display, time ? time : CurrentTime);
        XUngrabKeyboard(obt_display, time ? time : CurrentTime);
        XFlush(obt_display);
        return;
    }

    GRAVITY_COORD_SET(pos.x, x, FALSE, FALSE);
    GRAVITY_COORD_SET(pos.y, y, FALSE, FALSE);
    menu_show("client-menu", &pos, screen_monitor_pointer(), TRUE, FALSE, c);
}

gboolean budgie_attach_modal_dialogs(void)
{
    if (budgie_mode()) return settings_attach_modal_dialogs();
    return FALSE;
}

gboolean budgie_edge_tiling(void)
{
    if (budgie_mode()) return settings_edge_tiling();
    return config_edge_tiling;
}

gboolean budgie_center_new_windows(void)
{
    if (budgie_mode()) return settings_center_new_windows();
    return FALSE;
}

static gboolean do_reconfigure(gpointer data)
{
    (void)data;
    reconfigure_id = 0;
    ob_reconfigure();
    return FALSE;
}

void budgie_queue_reconfigure(void)
{
    if (reconfigure_id) g_source_remove(reconfigure_id);
    reconfigure_id = g_timeout_add(250, do_reconfigure, NULL);
}

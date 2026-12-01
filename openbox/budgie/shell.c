/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   shell.c for the Openbox Budgie window manager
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

#include "shell.h"
#include "budgie.h"
#include "keybindings.h"
#include "../debug.h"

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define SHELL_NAME "org.gnome.Shell"
#define SHELL_PATH "/org/gnome/Shell"

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='org.gnome.Shell'>"
    "    <method name='GrabAccelerator'>"
    "      <arg type='s' direction='in' name='accelerator'/>"
    "      <arg type='u' direction='in' name='modeFlags'/>"
    "      <arg type='u' direction='in' name='grabFlags'/>"
    "      <arg type='u' direction='out' name='action'/>"
    "    </method>"
    "    <method name='GrabAccelerators'>"
    "      <arg type='a(suu)' direction='in' name='accelerators'/>"
    "      <arg type='au' direction='out' name='actions'/>"
    "    </method>"
    "    <method name='UngrabAccelerator'>"
    "      <arg type='u' direction='in' name='action'/>"
    "      <arg type='b' direction='out' name='success'/>"
    "    </method>"
    "    <method name='UngrabAccelerators'>"
    "      <arg type='au' direction='in' name='actions'/>"
    "      <arg type='b' direction='out' name='success'/>"
    "    </method>"
    "    <method name='ShowOSD'>"
    "      <arg type='a{sv}' direction='in' name='params'/>"
    "    </method>"
    "    <signal name='AcceleratorActivated'>"
    "      <arg type='u' name='action'/>"
    "      <arg type='a{sv}' name='parameters'/>"
    "    </signal>"
    "  </interface>"
    "</node>";

static GDBusConnection *conn = NULL;
static GDBusNodeInfo *node_info = NULL;
static guint reg_id = 0;
static guint own_id = 0;
static gboolean owned = FALSE;
/* sender -> name watch id, to clean up after clients that leave */
static GHashTable *watches = NULL;

static void sender_vanished(GDBusConnection *c, const gchar *name,
                            gpointer data)
{
    (void)c; (void)data;
    ob_debug("org.gnome.Shell client %s left; releasing its accelerators",
             name);
    keybindings_ungrab_accelerators_of(name);
    g_hash_table_remove(watches, name);
}

static void watch_sender(const gchar *sender)
{
    guint id;

    if (!sender || g_hash_table_contains(watches, sender)) return;
    id = g_bus_watch_name_on_connection(conn, sender,
                                        G_BUS_NAME_WATCHER_FLAGS_NONE,
                                        NULL, sender_vanished, NULL, NULL);
    g_hash_table_insert(watches, g_strdup(sender), GUINT_TO_POINTER(id));
}

static void method_call(GDBusConnection *c, const gchar *sender,
                        const gchar *path, const gchar *iface,
                        const gchar *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(method, "GrabAccelerator")) {
        const gchar *accel;
        guint32 mode, flags, action;

        g_variant_get(params, "(&suu)", &accel, &mode, &flags);
        action = keybindings_grab_accelerator(accel, sender);
        if (action) watch_sender(sender);
        g_dbus_method_invocation_return_value(inv,
                                              g_variant_new("(u)", action));
    }
    else if (!g_strcmp0(method, "GrabAccelerators")) {
        GVariantIter *it;
        GVariantBuilder b;
        const gchar *accel;
        guint32 mode, flags;
        gboolean any = FALSE;

        g_variant_builder_init(&b, G_VARIANT_TYPE("au"));
        g_variant_get(params, "(a(suu))", &it);
        while (g_variant_iter_next(it, "(&suu)", &accel, &mode, &flags)) {
            guint32 action = keybindings_grab_accelerator(accel, sender);
            any |= action != 0;
            g_variant_builder_add(&b, "u", action);
        }
        g_variant_iter_free(it);
        if (any) watch_sender(sender);
        g_dbus_method_invocation_return_value(
            inv, g_variant_new("(au)", &b));
    }
    else if (!g_strcmp0(method, "UngrabAccelerator")) {
        guint32 action;
        gboolean ok;

        g_variant_get(params, "(u)", &action);
        ok = keybindings_ungrab_accelerator(action, sender);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", ok));
    }
    else if (!g_strcmp0(method, "UngrabAccelerators")) {
        GVariantIter *it;
        guint32 action;
        gboolean ok = TRUE;

        g_variant_get(params, "(au)", &it);
        while (g_variant_iter_next(it, "u", &action))
            ok &= keybindings_ungrab_accelerator(action, sender);
        g_variant_iter_free(it);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", ok));
    }
    else if (!g_strcmp0(method, "ShowOSD")) {
        GVariant *p = g_variant_get_child_value(params, 0);
        if (!budgie_service_call(BUDGIE_SERVICE_OSD, "ShowOSD",
                                 g_variant_new("(@a{sv})", p)))
            ob_debug("ShowOSD dropped: Budgie OSD is not running");
        g_variant_unref(p);
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method);
}

static const GDBusInterfaceVTable vtable = { method_call, NULL, NULL, {0} };

static void name_acquired(GDBusConnection *c, const gchar *name, gpointer d)
{
    (void)c; (void)d;
    ob_debug("Acquired %s", name);
    owned = TRUE;
}

static void name_lost(GDBusConnection *c, const gchar *name, gpointer d)
{
    (void)c; (void)d;
    if (owned)
        g_message("Lost the D-Bus name %s to another process", name);
    else
        g_message("Unable to own the D-Bus name %s", name);
    owned = FALSE;
}

void shell_startup(GDBusConnection *bus)
{
    GError *e = NULL;

    conn = g_object_ref(bus);
    watches = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    node_info = g_dbus_node_info_new_for_xml(introspection_xml, &e);
    g_assert_no_error(e);
    reg_id = g_dbus_connection_register_object(conn, SHELL_PATH,
                                               node_info->interfaces[0],
                                               &vtable, NULL, NULL, &e);
    if (!reg_id) {
        g_message("Unable to register %s: %s", SHELL_PATH, e->message);
        g_clear_error(&e);
    }
    /* like budgie-wm: replace a previous owner, allow being replaced */
    own_id = g_bus_own_name_on_connection(conn, SHELL_NAME,
                                          G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT |
                                          G_BUS_NAME_OWNER_FLAGS_REPLACE,
                                          name_acquired, name_lost,
                                          NULL, NULL);
}

void shell_shutdown(void)
{
    GHashTableIter it;
    gpointer k, v;

    if (!conn) return;
    if (own_id) g_bus_unown_name(own_id);
    own_id = 0;
    if (reg_id) g_dbus_connection_unregister_object(conn, reg_id);
    reg_id = 0;
    g_hash_table_iter_init(&it, watches);
    while (g_hash_table_iter_next(&it, &k, &v))
        g_bus_unwatch_name(GPOINTER_TO_UINT(v));
    g_hash_table_destroy(watches);
    watches = NULL;
    g_dbus_node_info_unref(node_info);
    node_info = NULL;
    g_object_unref(conn);
    conn = NULL;
    owned = FALSE;
}

gboolean shell_owns_name(void)
{
    return owned;
}

void shell_emit_accelerator_activated(guint action, guint32 timestamp)
{
    GVariantBuilder b;

    if (!conn) return;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&b, "{sv}", "timestamp",
                          g_variant_new_uint32(timestamp));
    /* ShellActionMode NORMAL */
    g_variant_builder_add(&b, "{sv}", "action-mode",
                          g_variant_new_uint32(1));
    g_variant_builder_add(&b, "{sv}", "device-id", g_variant_new_uint32(0));
    g_variant_builder_add(&b, "{sv}", "device-node",
                          g_variant_new_string(""));
    g_dbus_connection_emit_signal(conn, NULL, SHELL_PATH, SHELL_NAME,
                                  "AcceleratorActivated",
                                  g_variant_new("(u@a{sv})", action,
                                                g_variant_builder_end(&b)),
                                  NULL);
}

/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   smclient.c for the Openbox Budgie window manager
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

#include "smclient.h"
#include "../openbox.h"
#include "../session.h"
#include "../debug.h"

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define SM_NAME  "org.gnome.SessionManager"
#define SM_PATH  "/org/gnome/SessionManager"
#define SM_IFACE "org.gnome.SessionManager"
#define CLIENT_PRIVATE "org.gnome.SessionManager.ClientPrivate"

static GDBusConnection *conn = NULL;
static gchar *client_path = NULL;
static guint sub_id = 0;

static void respond(gboolean ok)
{
    GError *e = NULL;
    GVariant *r;

    if (!client_path) return;
    r = g_dbus_connection_call_sync(conn, SM_NAME, client_path,
                                    CLIENT_PRIVATE, "EndSessionResponse",
                                    g_variant_new("(bs)", ok, ""), NULL,
                                    G_DBUS_CALL_FLAGS_NONE, 5000, NULL, &e);
    if (r) g_variant_unref(r);
    else {
        g_message("EndSessionResponse failed: %s", e->message);
        g_error_free(e);
    }
}

static void client_signal(GDBusConnection *c, const gchar *sender,
                          const gchar *path, const gchar *iface,
                          const gchar *signal, GVariant *params,
                          gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)params;
    (void)data;
    ob_debug_type(OB_DEBUG_SM, "Session manager: %s", signal);
    if (!g_strcmp0(signal, "QueryEndSession"))
        respond(TRUE);
    else if (!g_strcmp0(signal, "EndSession")) {
        respond(TRUE);
        ob_exit(0);
    } else if (!g_strcmp0(signal, "Stop"))
        ob_exit(0);
}

void smclient_startup(GDBusConnection *bus)
{
    GError *e = NULL;
    GVariant *r;

    /* XSMP (session.c) already registered us with the startup id */
    if (session_connected() || !ob_sm_id || !*ob_sm_id)
        return;

    conn = g_object_ref(bus);
    r = g_dbus_connection_call_sync(conn, SM_NAME, SM_PATH, SM_IFACE,
                                    "RegisterClient",
                                    g_variant_new("(ss)", "openbox-budgie",
                                                  ob_sm_id),
                                    G_VARIANT_TYPE("(o)"),
                                    G_DBUS_CALL_FLAGS_NO_AUTO_START, 5000,
                                    NULL, &e);
    if (!r) {
        g_message("Unable to register with the session manager: %s",
                  e->message);
        g_clear_error(&e);
        g_object_unref(conn);
        conn = NULL;
        return;
    }
    g_variant_get(r, "(o)", &client_path);
    g_variant_unref(r);
    ob_debug_type(OB_DEBUG_SM, "Registered with the session manager as %s",
                  client_path);

    sub_id = g_dbus_connection_signal_subscribe(conn, SM_NAME,
                                                CLIENT_PRIVATE, NULL,
                                                client_path, NULL,
                                                G_DBUS_SIGNAL_FLAGS_NONE,
                                                client_signal, NULL, NULL);
}

void smclient_shutdown(void)
{
    if (!conn) return;
    if (sub_id) g_dbus_connection_signal_unsubscribe(conn, sub_id);
    sub_id = 0;
    g_free(client_path);
    client_path = NULL;
    g_object_unref(conn);
    conn = NULL;
}

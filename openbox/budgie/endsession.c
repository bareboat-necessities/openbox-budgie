/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   endsession.c for the Openbox Budgie window manager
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

#include "endsession.h"
#include "budgie.h"
#include "../debug.h"
#include "gettext.h"

#include <gtk/gtk.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define PATH  "/org/gnome/SessionManager/EndSessionDialog"
#define IFACE "org.gnome.SessionManager.EndSessionDialog"

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='org.gnome.SessionManager.EndSessionDialog'>"
    "    <method name='Open'>"
    "      <arg type='u' direction='in' name='type'/>"
    "      <arg type='u' direction='in' name='timestamp'/>"
    "      <arg type='u' direction='in' name='seconds_to_stay_open'/>"
    "      <arg type='ao' direction='in' name='inhibitor_object_paths'/>"
    "    </method>"
    "    <method name='Close'/>"
    "    <signal name='ConfirmedLogout'/>"
    "    <signal name='ConfirmedReboot'/>"
    "    <signal name='ConfirmedShutdown'/>"
    "    <signal name='Canceled'/>"
    "    <signal name='Closed'/>"
    "  </interface>"
    "</node>";

static GDBusConnection *conn = NULL;
static GDBusNodeInfo *node_info = NULL;
static guint reg_id = 0;
static guint sub_id = 0;
static GtkWidget *fallback = NULL;

static void emit(const gchar *signal)
{
    ob_debug("EndSessionDialog: %s", signal);
    g_dbus_connection_emit_signal(conn, NULL, PATH, IFACE, signal, NULL,
                                  NULL);
}

/* relay the Budgie dialog's answers (only signals from its owner) */
static void budgie_signal(GDBusConnection *c, const gchar *sender,
                          const gchar *path, const gchar *iface,
                          const gchar *signal, GVariant *params,
                          gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)params;
    (void)data;
    if (!g_strcmp0(signal, "ConfirmedLogout") ||
        !g_strcmp0(signal, "ConfirmedReboot") ||
        !g_strcmp0(signal, "ConfirmedShutdown") ||
        !g_strcmp0(signal, "Canceled") || !g_strcmp0(signal, "Closed"))
        emit(signal);
}

enum { RESP_LOGOUT = 1, RESP_REBOOT, RESP_SHUTDOWN };

static void fallback_response(GtkDialog *d, gint response, gpointer data)
{
    (void)data;
    switch (response) {
    case RESP_LOGOUT:   emit("ConfirmedLogout"); break;
    case RESP_REBOOT:   emit("ConfirmedReboot"); break;
    case RESP_SHUTDOWN: emit("ConfirmedShutdown"); break;
    default:            emit("Canceled"); break;
    }
    emit("Closed");
    gtk_widget_destroy(GTK_WIDGET(d));
    fallback = NULL;
}

static void show_fallback(guint type, guint inhibitors)
{
    const gchar *msg;
    GtkWidget *d;

    if (fallback) {
        gtk_window_present(GTK_WINDOW(fallback));
        return;
    }
    /* types: 0 logout, 1 shutdown, 2 restart (gnome-session) */
    msg = type == 0 ? _("Log out of this session?") :
          type == 1 ? _("Shut down this computer?") :
                      _("Restart this computer?");
    d = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                               "%s", msg);
    if (inhibitors)
        gtk_message_dialog_format_secondary_text(
            GTK_MESSAGE_DIALOG(d),
            _("Some applications are busy or have unsaved work."));
    gtk_window_set_title(GTK_WINDOW(d), _("End Session"));
    gtk_window_set_keep_above(GTK_WINDOW(d), TRUE);
    gtk_window_set_position(GTK_WINDOW(d), GTK_WIN_POS_CENTER_ALWAYS);
    gtk_dialog_add_button(GTK_DIALOG(d), _("_Cancel"), GTK_RESPONSE_CANCEL);
    if (type == 0)
        gtk_dialog_add_button(GTK_DIALOG(d), _("_Log Out"), RESP_LOGOUT);
    else if (type == 1) {
        gtk_dialog_add_button(GTK_DIALOG(d), _("_Restart"), RESP_REBOOT);
        gtk_dialog_add_button(GTK_DIALOG(d), _("_Shut Down"), RESP_SHUTDOWN);
    } else
        gtk_dialog_add_button(GTK_DIALOG(d), _("_Restart"), RESP_REBOOT);
    g_signal_connect(d, "response", G_CALLBACK(fallback_response), NULL);
    fallback = d;
    gtk_widget_show(d);
}

static void method_call(GDBusConnection *c, const gchar *sender,
                        const gchar *path, const gchar *iface,
                        const gchar *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(method, "Open")) {
        guint32 type, ts, secs;
        GVariant *inhib;

        g_variant_get(params, "(uuu@ao)", &type, &ts, &secs, &inhib);
        if (!budgie_service_call(BUDGIE_SERVICE_END_SESSION_DIALOG, "Open",
                                 g_variant_new("(uuu@ao)", type, ts, secs,
                                               inhib)))
            show_fallback(type, g_variant_n_children(inhib));
        g_variant_unref(inhib);
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else if (!g_strcmp0(method, "Close")) {
        if (!budgie_service_call(BUDGIE_SERVICE_END_SESSION_DIALOG, "Close",
                                 NULL) && fallback)
        {
            gtk_widget_destroy(fallback);
            fallback = NULL;
            emit("Closed");
        }
        g_dbus_method_invocation_return_value(inv, NULL);
    }
    else
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method);
}

static const GDBusInterfaceVTable vtable = { method_call, NULL, NULL, {0} };

void endsession_startup(GDBusConnection *bus)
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
    sub_id = g_dbus_connection_signal_subscribe(
        conn, budgie_service_name(BUDGIE_SERVICE_END_SESSION_DIALOG),
        "org.budgie_desktop.Session.EndSessionDialog", NULL,
        "/org/budgie_desktop/Session/EndSessionDialog", NULL,
        G_DBUS_SIGNAL_FLAGS_NONE, budgie_signal, NULL, NULL);
}

void endsession_shutdown(void)
{
    if (!conn) return;
    if (fallback) gtk_widget_destroy(fallback);
    fallback = NULL;
    if (sub_id) g_dbus_connection_signal_unsubscribe(conn, sub_id);
    sub_id = 0;
    if (reg_id) g_dbus_connection_unregister_object(conn, reg_id);
    reg_id = 0;
    g_dbus_node_info_unref(node_info);
    node_info = NULL;
    g_object_unref(conn);
    conn = NULL;
}

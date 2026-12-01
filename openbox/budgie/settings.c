/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   settings.c for the Openbox Budgie window manager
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

#include "settings.h"
#include <gtk/gtk.h>
#include "budgie.h"
#include "../openbox.h"
#include "../config.h"
#include "../client.h"
#include "../screen.h"
#include "../mouse.h"
#include "../actions.h"
#include "../frame.h"
#include "../debug.h"
#include "../gtkui.h"
#include "obt/prop.h"
#include "obt/display.h"

#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define WM_PREFS   "org.gnome.desktop.wm.preferences"
#define MUTTER     "org.gnome.mutter"
#define INTERFACE  "org.gnome.desktop.interface"
#define BUDGIE_WM  "com.solus-project.budgie-wm"

static GSettings *wm_prefs = NULL;
static GSettings *mutter = NULL;
static GSettings *iface = NULL;
static GSettings *budgie_wm = NULL;
static GHashTable *extra = NULL;  /* schema -> GSettings for settings_get */
static gint pending_num_workspaces = -1;

GSettings *settings_get(const gchar *schema)
{
    GSettingsSchemaSource *src;
    GSettingsSchema *s;
    GSettings *gs;

    if (!extra)
        extra = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                      g_object_unref);
    if ((gs = g_hash_table_lookup(extra, schema)))
        return gs;

    src = g_settings_schema_source_get_default();
    s = src ? g_settings_schema_source_lookup(src, schema, TRUE) : NULL;
    if (!s) {
        ob_debug("GSettings schema %s is not installed", schema);
        return NULL;
    }
    gs = g_settings_new_full(s, NULL, NULL);
    g_settings_schema_unref(s);
    g_hash_table_insert(extra, g_strdup(schema), gs);
    return gs;
}

static gboolean has_key(GSettings *s, const gchar *key)
{
    GSettingsSchema *schema;
    gboolean r;

    if (!s) return FALSE;
    g_object_get(s, "settings-schema", &schema, NULL);
    r = g_settings_schema_has_key(schema, key);
    g_settings_schema_unref(schema);
    return r;
}

gchar *budgie_settings_button_layout(void)
{
    if (has_key(wm_prefs, "button-layout"))
        return g_settings_get_string(wm_prefs, "button-layout");
    return g_strdup("appmenu:minimize,maximize,close");
}

gchar *budgie_settings_titlebar_font(void)
{
    if (has_key(wm_prefs, "titlebar-uses-system-font") &&
        g_settings_get_boolean(wm_prefs, "titlebar-uses-system-font"))
        return NULL;
    if (has_key(wm_prefs, "titlebar-font"))
        return g_settings_get_string(wm_prefs, "titlebar-font");
    return NULL;
}

gint budgie_settings_scaling_factor(void)
{
    if (has_key(iface, "scaling-factor"))
        return (gint)g_settings_get_uint(iface, "scaling-factor");
    return 0;
}

gboolean settings_attach_modal_dialogs(void)
{
    return has_key(mutter, "attach-modal-dialogs") &&
        g_settings_get_boolean(mutter, "attach-modal-dialogs");
}

gboolean settings_edge_tiling(void)
{
    return has_key(mutter, "edge-tiling") &&
        g_settings_get_boolean(mutter, "edge-tiling");
}

gboolean settings_center_new_windows(void)
{
    return has_key(mutter, "center-new-windows") &&
        g_settings_get_boolean(mutter, "center-new-windows");
}

gboolean settings_show_all_windows_tabswitcher(void)
{
    return has_key(budgie_wm, "show-all-windows-tabswitcher") &&
        g_settings_get_boolean(budgie_wm, "show-all-windows-tabswitcher");
}

static void apply_focus(void)
{
    gchar *mode;

    if (has_key(wm_prefs, "focus-mode")) {
        /* click: focus on click; sloppy: focus follows the mouse;
           mouse: focus follows the mouse and leaves with it */
        mode = g_settings_get_string(wm_prefs, "focus-mode");
        config_focus_follow = g_strcmp0(mode, "click") != 0;
        config_unfocus_leave = g_strcmp0(mode, "mouse") == 0;
        g_free(mode);
    }
    if (has_key(wm_prefs, "auto-raise"))
        config_focus_raise = g_settings_get_boolean(wm_prefs, "auto-raise");
    if (has_key(wm_prefs, "auto-raise-delay") && config_focus_raise)
        config_focus_delay = MIN(g_settings_get_int(wm_prefs,
                                                    "auto-raise-delay"),
                                 2000);
}

static void apply_workspace_names(void)
{
    gchar **names;

    if (!has_key(wm_prefs, "workspace-names")) return;
    names = g_settings_get_strv(wm_prefs, "workspace-names");
    if (names && names[0])
        OBT_PROP_SETSS(obt_root(ob_screen), NET_DESKTOP_NAMES,
                       (const gchar*const*)names);
    g_strfreev(names);
}

static void apply_num_workspaces(void)
{
    gint n;

    if (!has_key(wm_prefs, "num-workspaces")) return;
    n = g_settings_get_int(wm_prefs, "num-workspaces");
    if (n == pending_num_workspaces) {
        /* our own write from a BudgieWM request */
        pending_num_workspaces = -1;
        return;
    }
    /* budgie-wm limited the number of workspaces to 8 */
    n = CLAMP(n, 1, 8);
    if ((guint)n != screen_num_desktops) {
        ob_debug("num-workspaces = %d", n);
        screen_set_num_desktops(n);
    }
}

void settings_set_num_workspaces(guint n)
{
    if (!has_key(wm_prefs, "num-workspaces")) return;
    if (g_settings_get_int(wm_prefs, "num-workspaces") == (gint)n) return;
    pending_num_workspaces = n;
    g_settings_set_int(wm_prefs, "num-workspaces", n);
    g_settings_sync();
}

static void update_attached(void)
{
    GList *it;
    for (it = client_list; it; it = g_list_next(it))
        client_update_attached(it->data);
}

static void wm_prefs_changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    if (!strcmp(key, "button-layout") || !strcmp(key, "titlebar-font") ||
        !strcmp(key, "titlebar-uses-system-font"))
        gtkui_queue_settings_update();
    else if (!strcmp(key, "focus-mode") || !strcmp(key, "auto-raise") ||
             !strcmp(key, "auto-raise-delay"))
        apply_focus();
    else if (!strcmp(key, "num-workspaces"))
        apply_num_workspaces();
    else if (!strcmp(key, "workspace-names"))
        apply_workspace_names();
    else if (g_str_has_prefix(key, "action-") ||
             !strcmp(key, "mouse-button-modifier") ||
             !strcmp(key, "resize-with-right-button"))
        /* expressed as mouse bindings: rebuild them with the config */
        budgie_queue_reconfigure();
}

static void mutter_changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    if (!strcmp(key, "attach-modal-dialogs"))
        update_attached();
    else if (!strcmp(key, "overlay-key"))
        budgie_queue_reconfigure();
    /* edge-tiling and center-new-windows are read when used */
}

/* Budgie's dark theme switch sets org.gnome.desktop.interface color-scheme
   (budgie-daemon), and the stock window manager, like mutter, then draws
   title bars in the theme's dark variant; Budgie's own components prefer
   the dark variant in-process (libbudgietheme).  Do both: the decorations,
   menus and popups follow color-scheme. */
static void apply_color_scheme(void)
{
    GtkSettings *gtk = gtk_settings_get_default();
    gchar *scheme;

    if (!gtk || !has_key(iface, "color-scheme")) return;
    scheme = g_settings_get_string(iface, "color-scheme");
    g_object_set(gtk, "gtk-application-prefer-dark-theme",
                 !g_strcmp0(scheme, "prefer-dark"), NULL);
    g_free(scheme);
}

static void iface_changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    if (!strcmp(key, "scaling-factor"))
        gtkui_queue_settings_update();
    else if (!strcmp(key, "color-scheme"))
        apply_color_scheme();   /* notifies gtkui, which redraws */
}

void settings_startup(void)
{
    wm_prefs = settings_get(WM_PREFS);
    mutter = settings_get(MUTTER);
    iface = settings_get(INTERFACE);
    budgie_wm = settings_get(BUDGIE_WM);

    if (wm_prefs)
        g_signal_connect(wm_prefs, "changed",
                         G_CALLBACK(wm_prefs_changed), NULL);
    if (mutter)
        g_signal_connect(mutter, "changed", G_CALLBACK(mutter_changed), NULL);
    if (iface) {
        g_signal_connect(iface, "changed", G_CALLBACK(iface_changed), NULL);
        apply_color_scheme();
    }

    if (has_key(mutter, "dynamic-workspaces") &&
        g_settings_get_boolean(mutter, "dynamic-workspaces"))
        g_message("org.gnome.mutter dynamic-workspaces is not supported; "
                  "using num-workspaces");
}

void settings_shutdown(void)
{
    if (wm_prefs)
        g_signal_handlers_disconnect_by_func(wm_prefs, wm_prefs_changed, NULL);
    if (mutter)
        g_signal_handlers_disconnect_by_func(mutter, mutter_changed, NULL);
    if (iface)
        g_signal_handlers_disconnect_by_func(iface, iface_changed, NULL);
    wm_prefs = mutter = iface = budgie_wm = NULL;
    if (extra) g_hash_table_destroy(extra);
    extra = NULL;
}

void settings_apply(void)
{
    apply_focus();
    /* desktops: num-workspaces is the authority in Budgie mode */
    if (has_key(wm_prefs, "num-workspaces"))
        config_desktops_num = CLAMP(g_settings_get_int(wm_prefs,
                                                       "num-workspaces"),
                                    1, 8);
    if (screen_num_desktops)
        apply_num_workspaces();
    apply_workspace_names();
}

/* ---------------------------------------------------------------------- */
/* titlebar click actions                                                  */

static const gchar *titlebar_action_xml(const gchar *v)
{
    if (!g_strcmp0(v, "toggle-shade"))
        return "<action name=\"ToggleShade\"/>";
    if (!g_strcmp0(v, "toggle-maximize"))
        return "<action name=\"ToggleMaximize\"/>";
    if (!g_strcmp0(v, "toggle-maximize-horizontally"))
        return "<action name=\"ToggleMaximize\"><direction>horizontal"
               "</direction></action>";
    if (!g_strcmp0(v, "toggle-maximize-vertically"))
        return "<action name=\"ToggleMaximize\"><direction>vertical"
               "</direction></action>";
    if (!g_strcmp0(v, "minimize"))
        return "<action name=\"Iconify\"/>";
    if (!g_strcmp0(v, "lower"))
        return "<action name=\"Lower\"/>";
    if (!g_strcmp0(v, "menu"))
        return "<action name=\"BudgieWindowMenu\"/>";
    return NULL; /* "none" */
}

static void bind_titlebar(const gchar *key, const gchar *button,
                          ObMouseAction mact)
{
    gchar *v;
    const gchar *xml;

    if (!has_key(wm_prefs, key)) return;
    v = g_settings_get_string(wm_prefs, key);
    xml = titlebar_action_xml(v);

    /* the setting replaces whatever rc.xml bound to this click */
    mouse_unbind_button(button, OB_FRAME_CONTEXT_TITLEBAR, mact);
    if (xml) {
        ObActionsAct *act = actions_parse_xml_string(xml);
        if (act)
            mouse_bind(button, OB_FRAME_CONTEXT_TITLEBAR, mact, act);
    }
    ob_debug("%s = %s", key, v);
    g_free(v);
}

void settings_apply_bindings(void)
{
    bind_titlebar("action-double-click-titlebar", "Left",
                  OB_MOUSE_ACTION_DOUBLE_CLICK);
    bind_titlebar("action-middle-click-titlebar", "Middle",
                  OB_MOUSE_ACTION_CLICK);
    bind_titlebar("action-right-click-titlebar", "Right",
                  OB_MOUSE_ACTION_PRESS);
}

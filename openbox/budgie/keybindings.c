/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   keybindings.c for the Openbox Budgie window manager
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

#include "keybindings.h"
#include "keymerge.h"
#include "settings.h"
#include "budgie.h"
#include "shell.h"
#include "../openbox.h"
#include "../keyboard.h"
#include "../actions.h"
#include "../translate.h"
#include "../accel.h"
#include "../debug.h"
#include "obt/display.h"

#include <string.h>
#include <X11/Xlib.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define WM_KEYS     "org.gnome.desktop.wm.keybindings"
#define MUTTER_KEYS "org.gnome.mutter.keybindings"
#define MUTTER      "org.gnome.mutter"
#define BUDGIE_WM   "com.solus-project.budgie-wm"

typedef struct {
    const gchar *schema;
    const gchar *key;
    const gchar *xml;  /* NULL: computed by special_xml() */
} Binding;

static const Binding bindings[] = {
    /* window management */
    { WM_KEYS, "close", "<action name=\"Close\"/>" },
    { WM_KEYS, "minimize", "<action name=\"Iconify\"/>" },
    { WM_KEYS, "maximize", "<action name=\"Maximize\"/>" },
    { WM_KEYS, "unmaximize", "<action name=\"Unmaximize\"/>" },
    { WM_KEYS, "toggle-maximized", "<action name=\"ToggleMaximize\"/>" },
    { WM_KEYS, "maximize-horizontally",
      "<action name=\"Maximize\"><direction>horizontal</direction></action>" },
    { WM_KEYS, "maximize-vertically",
      "<action name=\"Maximize\"><direction>vertical</direction></action>" },
    { WM_KEYS, "toggle-fullscreen", "<action name=\"ToggleFullscreen\"/>" },
    { WM_KEYS, "toggle-shaded", "<action name=\"ToggleShade\"/>" },
    { WM_KEYS, "toggle-above", "<action name=\"ToggleAlwaysOnTop\"/>" },
    { WM_KEYS, "toggle-on-all-workspaces",
      "<action name=\"ToggleOmnipresent\"/>" },
    { WM_KEYS, "begin-move", "<action name=\"Move\"/>" },
    { WM_KEYS, "begin-resize", "<action name=\"Resize\"/>" },
    { WM_KEYS, "raise", "<action name=\"Raise\"/>" },
    { WM_KEYS, "lower", "<action name=\"Lower\"/>" },
    { WM_KEYS, "raise-or-lower", "<action name=\"RaiseLower\"/>" },
    { WM_KEYS, "show-desktop", "<action name=\"ToggleShowDesktop\"/>" },
    { WM_KEYS, "activate-window-menu", "<action name=\"BudgieWindowMenu\"/>" },
    { WM_KEYS, "move-to-center",
      "<action name=\"MoveResizeTo\"><x>center</x><y>center</y></action>" },
    { WM_KEYS, "move-to-monitor-left",
      "<action name=\"MoveResizeTo\"><monitor>prev</monitor></action>" },
    { WM_KEYS, "move-to-monitor-right",
      "<action name=\"MoveResizeTo\"><monitor>next</monitor></action>" },
    /* switching */
    { WM_KEYS, "switch-windows", NULL },
    { WM_KEYS, "switch-windows-backward", NULL },
    { WM_KEYS, "switch-applications", NULL },
    { WM_KEYS, "switch-applications-backward", NULL },
    { WM_KEYS, "cycle-windows",
      "<action name=\"NextWindow\"><dialog>none</dialog></action>" },
    { WM_KEYS, "cycle-windows-backward",
      "<action name=\"PreviousWindow\"><dialog>none</dialog></action>" },
    /* workspaces */
    { WM_KEYS, "switch-to-workspace-left",
      "<action name=\"GoToDesktop\"><to>left</to><wrap>no</wrap></action>" },
    { WM_KEYS, "switch-to-workspace-right",
      "<action name=\"GoToDesktop\"><to>right</to><wrap>no</wrap></action>" },
    { WM_KEYS, "switch-to-workspace-up",
      "<action name=\"GoToDesktop\"><to>up</to><wrap>no</wrap></action>" },
    { WM_KEYS, "switch-to-workspace-down",
      "<action name=\"GoToDesktop\"><to>down</to><wrap>no</wrap></action>" },
    { WM_KEYS, "switch-to-workspace-last",
      "<action name=\"GoToDesktop\"><to>last</to></action>" },
    { WM_KEYS, "move-to-workspace-left",
      "<action name=\"SendToDesktop\"><to>left</to><wrap>no</wrap></action>" },
    { WM_KEYS, "move-to-workspace-right",
      "<action name=\"SendToDesktop\"><to>right</to><wrap>no</wrap></action>" },
    { WM_KEYS, "move-to-workspace-up",
      "<action name=\"SendToDesktop\"><to>up</to><wrap>no</wrap></action>" },
    { WM_KEYS, "move-to-workspace-down",
      "<action name=\"SendToDesktop\"><to>down</to><wrap>no</wrap></action>" },
    /* desktop */
    { WM_KEYS, "panel-main-menu", "<action name=\"BudgieMainMenu\"/>" },
    { WM_KEYS, "panel-run-dialog", "<action name=\"BudgieRunDialog\"/>" },
    { WM_KEYS, "switch-input-source",
      "<action name=\"SwitchInputSource\"/>" },
    { WM_KEYS, "switch-input-source-backward",
      "<action name=\"SwitchInputSource\"><direction>backward</direction>"
      "</action>" },
    /* tiling */
    { MUTTER_KEYS, "toggle-tiled-left",
      "<action name=\"ToggleTile\"><side>left</side></action>" },
    { MUTTER_KEYS, "toggle-tiled-right",
      "<action name=\"ToggleTile\"><side>right</side></action>" },
    /* Budgie */
    { BUDGIE_WM, "toggle-raven", "<action name=\"BudgieToggleRaven\"/>" },
    { BUDGIE_WM, "toggle-notifications",
      "<action name=\"BudgieToggleNotifications\"/>" },
    { BUDGIE_WM, "clear-notifications",
      "<action name=\"BudgieClearNotifications\"/>" },
    { BUDGIE_WM, "take-full-screenshot",
      "<action name=\"BudgieScreenshot\"><mode>full</mode></action>" },
    { BUDGIE_WM, "take-region-screenshot",
      "<action name=\"BudgieScreenshot\"><mode>region</mode></action>" },
    { BUDGIE_WM, "take-window-screenshot",
      "<action name=\"BudgieScreenshot\"><mode>window</mode></action>" },
    { BUDGIE_WM, "show-power-dialog", "<action name=\"BudgiePowerDialog\"/>" },
};

typedef struct {
    guint id;
    gchar *key;      /* Openbox key string */
    gchar *sender;   /* D-Bus unique name */
    gboolean bound;  /* currently has a key binding */
} Accel;

static KeyMerge *km = NULL;
static GHashTable *accels = NULL; /* id -> Accel */
static guint next_accel_id = 1;
static GPtrArray *watched = NULL; /* GSettings with handlers */
static gboolean switcher_bound_to_budgie = FALSE;

static void accel_free(gpointer p)
{
    Accel *a = p;
    g_free(a->key);
    g_free(a->sender);
    g_free(a);
}

static gchar *special_xml(const gchar *key)
{
    gboolean backward = g_str_has_suffix(key, "-backward");
    gboolean all = settings_show_all_windows_tabswitcher();

    /* Budgie's switcher when budgie-daemon provides it, else our own */
    if (budgie_service_available(BUDGIE_SERVICE_TAB_SWITCHER))
        return g_strdup_printf("<action name=\"BudgieSwitcher\">"
                               "<backward>%s</backward></action>",
                               backward ? "yes" : "no");
    return g_strdup_printf("<action name=\"%s\"><allDesktops>%s"
                           "</allDesktops><dialog>icons</dialog>"
                           "<finalactions><action name=\"Focus\"/>"
                           "<action name=\"Raise\"/>"
                           "<action name=\"Unshade\"/></finalactions>"
                           "</action>",
                           backward ? "PreviousWindow" : "NextWindow",
                           all ? "yes" : "no");
}

static gboolean bind_key(const gchar *key, const gchar *xml,
                         const gchar *source, KeyOwner owner)
{
    ObActionsAct *act;
    GList *keylist;
    gchar *displaced = NULL;
    guint state, code;

    {
        /* keys this keyboard does not have (e.g. XF86Keyboard) are
           normal; do not let translate_key() warn about them */
        const gchar *sym = strrchr(key, '-');
        KeySym ks;

        sym = sym && sym[1] ? sym + 1 : key;
        /* "0x.." is a raw keycode, which translate_key() handles */
        ks = g_ascii_strncasecmp(sym, "0x", 2) ? XStringToKeysym(sym) : 0;
        if (g_ascii_strncasecmp(sym, "0x", 2) &&
            (ks == NoSymbol || !XKeysymToKeycode(obt_display, ks))) {
            ob_debug("Shortcut %s for %s is not on this keyboard", key,
                     source);
            return FALSE;
        }
    }
    if (!translate_key(key, &state, &code) || !code) {
        ob_debug("Shortcut %s for %s is not on this keyboard", key, source);
        return FALSE;
    }
    {
        /* a raw keycode must exist on this display */
        int min_code, max_code;

        XDisplayKeycodes(obt_display, &min_code, &max_code);
        if ((int)code < min_code || (int)code > max_code) {
            ob_debug("Shortcut %s for %s is not on this keyboard", key,
                     source);
            return FALSE;
        }
    }
    if (!keymerge_claim(km, key, owner, source, &displaced)) {
        g_message("Shortcut %s for %s is already used by %s", key, source,
                  keymerge_source(km, key));
        return FALSE;
    }
    g_free(displaced);

    if (keyboard_key_bound(key)) {
        if (owner == KEY_OWNER_ACCELERATOR) {
            /* rc.xml uses it; accelerators only get free keys */
            keymerge_release(km, key, source);
            return FALSE;
        }
        g_message("Budgie shortcut %s (%s) replaces the rc.xml binding",
                  key, source);
        keyboard_remove_key(key);
    }

    if (!(act = actions_parse_xml_string(xml))) {
        keymerge_release(km, key, source);
        return FALSE;
    }
    keylist = g_list_append(NULL, (gpointer)key);
    if (!keyboard_bind(keylist, act, TRUE, FALSE)) {
        actions_act_unref(act);
        keymerge_release(km, key, source);
        g_list_free(keylist);
        return FALSE;
    }
    g_list_free(keylist);
    return TRUE;
}

static void bind_setting(GSettings *gs, const Binding *b)
{
    gchar **accs;
    gchar *xml, *source;
    gint i;
    GSettingsSchema *schema;
    gboolean has;

    g_object_get(gs, "settings-schema", &schema, NULL);
    has = g_settings_schema_has_key(schema, b->key);
    g_settings_schema_unref(schema);
    if (!has) return;

    accs = g_settings_get_strv(gs, b->key);
    xml = b->xml ? g_strdup(b->xml) : special_xml(b->key);
    source = g_strdup_printf("%s %s", b->schema, b->key);
    for (i = 0; accs && accs[i]; ++i) {
        gchar *ob = accel_to_openbox(accs[i]);
        if (ob) bind_key(ob, xml, source, KEY_OWNER_SETTINGS);
        g_free(ob);
    }
    g_free(source);
    g_free(xml);
    g_strfreev(accs);
}

static void bind_numbered_workspaces(GSettings *gs)
{
    gint n;
    GSettingsSchema *schema;

    g_object_get(gs, "settings-schema", &schema, NULL);
    for (n = 1; n <= 12; ++n) {
        gchar *k1 = g_strdup_printf("switch-to-workspace-%d", n);
        gchar *k2 = g_strdup_printf("move-to-workspace-%d", n);
        Binding b;

        if (g_settings_schema_has_key(schema, k1)) {
            gchar *xml = g_strdup_printf(
                "<action name=\"GoToDesktop\"><to>%d</to></action>", n);
            b.schema = WM_KEYS; b.key = k1; b.xml = xml;
            bind_setting(gs, &b);
            g_free(xml);
        }
        if (g_settings_schema_has_key(schema, k2)) {
            gchar *xml = g_strdup_printf(
                "<action name=\"SendToDesktop\"><to>%d</to>"
                "<follow>no</follow></action>", n);
            b.schema = WM_KEYS; b.key = k2; b.xml = xml;
            bind_setting(gs, &b);
            g_free(xml);
        }
        g_free(k1);
        g_free(k2);
    }
    g_settings_schema_unref(schema);
}

static void overlay_activated(void)
{
    ObActionsAct *act = actions_parse_xml_string(
        "<action name=\"BudgieMainMenu\"/>");
    if (act) {
        GSList *l = g_slist_append(NULL, act);
        actions_run_acts(l, OB_USER_ACTION_KEYBOARD_KEY, 0, -1, -1, 0,
                         OB_FRAME_CONTEXT_NONE, NULL);
        g_slist_free(l);
        actions_act_unref(act);
    }
}

static void setup_overlay_key(void)
{
    GSettings *m = settings_get(MUTTER);
    gchar *key = NULL;
    KeySym sym;
    KeyCode code = 0;

    if (m) {
        GSettingsSchema *schema;
        g_object_get(m, "settings-schema", &schema, NULL);
        if (g_settings_schema_has_key(schema, "overlay-key"))
            key = g_settings_get_string(m, "overlay-key");
        g_settings_schema_unref(schema);
    }
    if (key && *key && (sym = XStringToKeysym(key)) != NoSymbol)
        code = XKeysymToKeycode(obt_display, sym);
    if (code && keyboard_key_bound(key)) {
        g_message("overlay-key %s is bound in rc.xml; not using it", key);
        code = 0;
    }
    keyboard_set_overlay_key(code, code ? overlay_activated : NULL);
    g_free(key);
}

static void bind_accelerator(Accel *a)
{
    gchar *xml = g_strdup_printf("<action name=\"BudgieAccelerator\">"
                                 "<id>%u</id></action>", a->id);
    gchar *source = g_strdup_printf("%s/%u", a->sender, a->id);
    a->bound = bind_key(a->key, xml, source, KEY_OWNER_ACCELERATOR);
    g_free(source);
    g_free(xml);
}

static void settings_changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    ob_debug("Shortcut setting %s changed", key);
    budgie_queue_reconfigure();
}

static void watch(const gchar *schema)
{
    GSettings *gs = settings_get(schema);
    if (!gs) return;
    g_signal_connect(gs, "changed", G_CALLBACK(settings_changed), NULL);
    g_ptr_array_add(watched, gs);
}

void keybindings_startup(gboolean reconfig)
{
    GSettings *gs;
    guint i;
    GHashTableIter it;
    gpointer k, v;

    if (!reconfig) {
        accels = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                       accel_free);
        watched = g_ptr_array_new();
        watch(WM_KEYS);
        watch(MUTTER_KEYS);
        watch(BUDGIE_WM);
    }
    keymerge_free(km);
    km = keymerge_new();

    for (i = 0; i < G_N_ELEMENTS(bindings); ++i)
        if ((gs = settings_get(bindings[i].schema)))
            bind_setting(gs, &bindings[i]);
    if ((gs = settings_get(WM_KEYS)))
        bind_numbered_workspaces(gs);
    switcher_bound_to_budgie =
        budgie_service_available(BUDGIE_SERVICE_TAB_SWITCHER);

    /* accelerators survive reconfigures; bind them again where free */
    g_hash_table_iter_init(&it, accels);
    while (g_hash_table_iter_next(&it, &k, &v))
        bind_accelerator(v);

    setup_overlay_key();
    keyboard_rebind();
}

void keybindings_shutdown(gboolean reconfig)
{
    guint i;

    keyboard_set_overlay_key(0, NULL);
    if (reconfig) return;

    for (i = 0; watched && i < watched->len; ++i)
        g_signal_handlers_disconnect_by_func(g_ptr_array_index(watched, i),
                                             settings_changed, NULL);
    if (watched) g_ptr_array_free(watched, TRUE);
    watched = NULL;
    if (accels) g_hash_table_destroy(accels);
    accels = NULL;
    keymerge_free(km);
    km = NULL;
}

guint keybindings_grab_accelerator(const gchar *accel, const gchar *sender)
{
    Accel *a;
    gchar *key;

    if (!accels || !(key = accel_to_openbox(accel)))
        return 0;
    a = g_new0(Accel, 1);
    a->id = next_accel_id++;
    a->key = key;
    a->sender = g_strdup(sender ? sender : "");
    bind_accelerator(a);
    if (!a->bound) {
        /* mutter returns META_KEYBINDING_ACTION_NONE for taken keys */
        ob_debug("GrabAccelerator %s for %s: taken", accel, a->sender);
        accel_free(a);
        return 0;
    }
    keyboard_rebind();
    g_hash_table_insert(accels, GUINT_TO_POINTER(a->id), a);
    ob_debug("GrabAccelerator %s for %s -> %u", accel, a->sender, a->id);
    return a->id;
}

static void unbind_accel(Accel *a)
{
    gchar *source = g_strdup_printf("%s/%u", a->sender, a->id);
    if (a->bound && keymerge_release(km, a->key, source))
        keyboard_remove_key(a->key);
    g_free(source);
    a->bound = FALSE;
}

gboolean keybindings_ungrab_accelerator(guint action, const gchar *sender)
{
    Accel *a;

    if (!accels ||
        !(a = g_hash_table_lookup(accels, GUINT_TO_POINTER(action))))
        return FALSE;
    if (sender && g_strcmp0(sender, a->sender))
        return FALSE; /* not theirs */
    unbind_accel(a);
    g_hash_table_remove(accels, GUINT_TO_POINTER(action));
    keyboard_rebind();
    return TRUE;
}

void keybindings_ungrab_accelerators_of(const gchar *sender)
{
    GHashTableIter it;
    gpointer k, v;
    gboolean any = FALSE;

    if (!accels) return;
    g_hash_table_iter_init(&it, accels);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Accel *a = v;
        if (!g_strcmp0(a->sender, sender)) {
            unbind_accel(a);
            g_hash_table_iter_remove(&it);
            any = TRUE;
        }
    }
    if (any) keyboard_rebind();
}

void keybindings_accelerator_activated(guint action, guint32 timestamp)
{
    if (accels && g_hash_table_contains(accels, GUINT_TO_POINTER(action)))
        shell_emit_accelerator_activated(action, timestamp);
}

void keybindings_service_changed(void)
{
    /* rebind the switcher shortcuts to whichever switcher exists */
    if (km && switcher_bound_to_budgie !=
        budgie_service_available(BUDGIE_SERVICE_TAB_SWITCHER))
        budgie_queue_reconfigure();
}

guint keybindings_n_accelerators(void)
{
    return accels ? g_hash_table_size(accels) : 0;
}

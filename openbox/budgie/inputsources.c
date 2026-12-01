/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   inputsources.c for the Openbox Budgie window manager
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

#include "inputsources.h"
#include "settings.h"
#include "../openbox.h"
#include "../debug.h"
#include "obt/display.h"

#include <X11/XKBlib.h>
#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define SCHEMA "org.gnome.desktop.input-sources"

typedef struct {
    gchar *type;     /* "xkb" or "ibus" */
    gchar *id;       /* "us+intl" or an IBus engine name */
    gchar *layout;
    gchar *variant;
} Source;

static GSettings *gs = NULL;
static GPtrArray *sources = NULL;
static gchar *applied_keymap = NULL;
static guint current = 0;
static gboolean writing_current = FALSE;

static void source_free(gpointer p)
{
    Source *s = p;
    g_free(s->type);
    g_free(s->id);
    g_free(s->layout);
    g_free(s->variant);
    g_free(s);
}

static void read_sources(void)
{
    GVariant *v;
    GVariantIter it;
    const gchar *type, *id;

    if (sources) g_ptr_array_free(sources, TRUE);
    sources = g_ptr_array_new_with_free_func(source_free);

    v = g_settings_get_value(gs, "sources");
    g_variant_iter_init(&it, v);
    while (g_variant_iter_next(&it, "(&s&s)", &type, &id)) {
        Source *s = g_new0(Source, 1);
        s->type = g_strdup(type);
        s->id = g_strdup(id);
        if (!strcmp(type, "xkb")) {
            gchar **p = g_strsplit(id, "+", 2);
            s->layout = g_strdup(p[0]);
            s->variant = g_strdup(p[0] && p[1] ? p[1] : "");
            g_strfreev(p);
        } else {
            /* an IBus engine; keep the group indexes aligned with the
               sources list using the default layout for it */
            s->layout = g_strdup("us");
            s->variant = g_strdup("");
        }
        g_ptr_array_add(sources, s);
    }
    g_variant_unref(v);
}

static void apply_keymap(void)
{
    GString *layouts = g_string_new(NULL), *variants = g_string_new(NULL);
    gchar **options, *opts, *key;
    guint i;

    if (!sources->len) {
        /* nothing configured: leave the server's keymap alone */
        g_string_free(layouts, TRUE);
        g_string_free(variants, TRUE);
        return;
    }
    for (i = 0; i < sources->len && i < 4; ++i) {
        Source *s = g_ptr_array_index(sources, i);
        if (i) {
            g_string_append_c(layouts, ',');
            g_string_append_c(variants, ',');
        }
        g_string_append(layouts, s->layout);
        g_string_append(variants, s->variant);
    }
    if (sources->len > 4)
        g_message("XKB supports 4 layout groups; using the first 4 input "
                  "sources");
    options = g_settings_get_strv(gs, "xkb-options");
    opts = g_strjoinv(",", options);
    g_strfreev(options);

    key = g_strdup_printf("%s|%s|%s", layouts->str, variants->str, opts);
    if (g_strcmp0(key, applied_keymap)) {
        gchar *argv[] = { (gchar*)"setxkbmap", (gchar*)"-layout",
                          layouts->str, (gchar*)"-variant", variants->str,
                          (gchar*)"-option", (gchar*)"", (gchar*)"-option",
                          opts, NULL };
        GError *e = NULL;
        gint status = 0;

        ob_debug("setxkbmap -layout %s -variant %s -option %s",
                 layouts->str, variants->str, opts);
        if (!g_spawn_sync(NULL, argv, NULL,
                          G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL,
                          NULL, NULL, NULL, NULL, &status, &e) ||
            !g_spawn_check_wait_status(status, &e))
        {
            g_message("Unable to apply the keyboard layouts: %s",
                      e ? e->message : "setxkbmap failed");
            g_clear_error(&e);
        } else {
            g_free(applied_keymap);
            applied_keymap = key;
            key = NULL;
        }
    }
    g_free(key);
    g_free(opts);
    g_string_free(layouts, TRUE);
    g_string_free(variants, TRUE);
}

static void activate_ibus(Source *s)
{
    gchar *ibus = g_find_program_in_path("ibus");
    gchar *argv[4];

    if (!ibus) return;
    argv[0] = ibus;
    argv[1] = (gchar*)"engine";
    /* xkb sources use IBus' matching xkb engine so IBus does not keep a
       previously selected input method active */
    argv[2] = !strcmp(s->type, "ibus") ? s->id : NULL;
    argv[3] = NULL;
    if (argv[2])
        g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL |
                      G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
    g_free(ibus);
}

static void apply_current(void)
{
    guint idx = g_settings_get_uint(gs, "current");

    if (!sources->len) return;
    if (idx >= sources->len) idx = 0;
    current = idx;
    if (idx < 4)
        XkbLockGroup(obt_display, XkbUseCoreKbd, idx);
    XFlush(obt_display);
    activate_ibus(g_ptr_array_index(sources, idx));
}

static void write_current(guint idx)
{
    if (g_settings_get_uint(gs, "current") == idx) return;
    writing_current = TRUE;
    g_settings_set_uint(gs, "current", idx);
    writing_current = FALSE;
}

void inputsources_switch(gboolean backward)
{
    guint n;

    if (!gs || !sources || !(n = sources->len)) return;
    current = backward ? (current + n - 1) % n : (current + 1) % n;
    write_current(current);
    apply_current();
}

static void changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    if (!strcmp(key, "sources") || !strcmp(key, "xkb-options")) {
        read_sources();
        apply_keymap();
        apply_current();
    } else if (!strcmp(key, "current") && !writing_current)
        apply_current();
}

void inputsources_handle_xevent(XEvent *e)
{
    XkbEvent *xe = (XkbEvent*)e;

    if (!gs || !obt_display_extension_xkb ||
        e->type != obt_display_extension_xkb_basep)
        return;
    if (xe->any.xkb_type == XkbStateNotify &&
        (xe->state.changed & XkbGroupLockMask))
    {
        /* the group changed by other means (e.g. a grp: xkb option) */
        guint g = xe->state.locked_group;
        if (g != current && sources && g < sources->len) {
            current = g;
            write_current(g);
            activate_ibus(g_ptr_array_index(sources, g));
        }
    }
}

void inputsources_startup(void)
{
    if (!(gs = settings_get(SCHEMA))) return;
    read_sources();
    apply_keymap();
    apply_current();
    g_signal_connect(gs, "changed", G_CALLBACK(changed), NULL);
    if (obt_display_extension_xkb)
        XkbSelectEventDetails(obt_display, XkbUseCoreKbd, XkbStateNotify,
                              XkbGroupLockMask, XkbGroupLockMask);
}

void inputsources_shutdown(void)
{
    if (gs) g_signal_handlers_disconnect_by_func(gs, changed, NULL);
    gs = NULL;
    if (sources) g_ptr_array_free(sources, TRUE);
    sources = NULL;
    g_free(applied_keymap);
    applied_keymap = NULL;
}

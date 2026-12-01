/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   accel.c for the Openbox Budgie window manager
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

#include "accel.h"

#include <string.h>

typedef enum {
    MOD_SHIFT = 1 << 0,
    MOD_CONTROL = 1 << 1,
    MOD_ALT = 1 << 2,
    MOD_SUPER = 1 << 3,
    MOD_HYPER = 1 << 4,
    MOD_META = 1 << 5
} Mods;

static guint parse_mod(const gchar *name, gsize len)
{
    static const struct { const gchar *n; guint m; } mods[] = {
        { "primary", MOD_CONTROL }, { "control", MOD_CONTROL },
        { "ctrl", MOD_CONTROL }, { "ctl", MOD_CONTROL },
        { "shift", MOD_SHIFT }, { "shft", MOD_SHIFT },
        { "alt", MOD_ALT }, { "mod1", MOD_ALT },
        { "super", MOD_SUPER }, { "mod4", MOD_SUPER },
        { "hyper", MOD_HYPER }, { "meta", MOD_META },
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS(mods); ++i)
        if (strlen(mods[i].n) == len &&
            !g_ascii_strncasecmp(name, mods[i].n, len))
            return mods[i].m;
    return 0;
}

gchar *accel_to_openbox(const gchar *accel)
{
    const gchar *p;
    guint mods = 0;
    GString *s;

    if (!accel) return NULL;
    while (g_ascii_isspace(*accel)) ++accel;
    if (!*accel || !g_ascii_strcasecmp(accel, "disabled"))
        return NULL;

    p = accel;
    while (*p == '<') {
        const gchar *end = strchr(p, '>');
        guint m;

        if (!end) return NULL;
        m = parse_mod(p + 1, end - p - 1);
        if (!m) return NULL;       /* unknown modifier */
        mods |= m;
        p = end + 1;
    }
    if (!*p) return NULL;          /* modifiers without a key */
    for (; *p && g_ascii_isspace(*p); ++p);
    if (!*p || strchr(p, '<') || strchr(p, '>') || strchr(p, '-') ||
        strchr(p, ' '))
        return NULL;

    s = g_string_new(NULL);
    if (mods & MOD_CONTROL) g_string_append(s, "C-");
    if (mods & MOD_ALT)     g_string_append(s, "A-");
    if (mods & MOD_SHIFT)   g_string_append(s, "S-");
    if (mods & MOD_SUPER)   g_string_append(s, "W-");
    if (mods & MOD_HYPER)   g_string_append(s, "H-");
    if (mods & MOD_META)    g_string_append(s, "M-");
    /* GTK accepts lower case keyval names for letters, so does X */
    g_string_append(s, p);
    return g_string_free(s, FALSE);
}

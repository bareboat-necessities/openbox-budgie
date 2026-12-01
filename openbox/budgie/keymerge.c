/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   keymerge.c for the Openbox Budgie window manager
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

#include "keymerge.h"

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

typedef struct {
    KeyOwner owner;
    gchar *source;
} Claim;

struct _KeyMerge {
    GHashTable *claims; /* key -> Claim */
};

static void claim_free(gpointer p)
{
    Claim *c = p;
    g_free(c->source);
    g_free(c);
}

KeyMerge *keymerge_new(void)
{
    KeyMerge *m = g_new0(KeyMerge, 1);
    m->claims = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                      claim_free);
    return m;
}

void keymerge_free(KeyMerge *m)
{
    if (!m) return;
    g_hash_table_destroy(m->claims);
    g_free(m);
}

gboolean keymerge_claim(KeyMerge *m, const gchar *key, KeyOwner owner,
                        const gchar *source, gchar **displaced)
{
    Claim *c;

    if (displaced) *displaced = NULL;
    g_return_val_if_fail(key && source, FALSE);

    if ((c = g_hash_table_lookup(m->claims, key))) {
        if (c->owner >= owner)
            return FALSE;            /* taken by an equal or higher owner */
        if (displaced) *displaced = g_strdup(c->source);
    }
    c = g_new(Claim, 1);
    c->owner = owner;
    c->source = g_strdup(source);
    g_hash_table_replace(m->claims, g_strdup(key), c);
    return TRUE;
}

gboolean keymerge_release(KeyMerge *m, const gchar *key, const gchar *source)
{
    Claim *c = g_hash_table_lookup(m->claims, key);

    if (!c || g_strcmp0(c->source, source)) return FALSE;
    g_hash_table_remove(m->claims, key);
    return TRUE;
}

const gchar *keymerge_source(KeyMerge *m, const gchar *key)
{
    Claim *c = g_hash_table_lookup(m->claims, key);
    return c ? c->source : NULL;
}

KeyOwner keymerge_owner(KeyMerge *m, const gchar *key)
{
    Claim *c = g_hash_table_lookup(m->claims, key);
    return c ? c->owner : KEY_OWNER_ACCELERATOR;
}

static gboolean match_owner(gpointer key, gpointer value, gpointer data)
{
    (void)key;
    return (gint)((Claim*)value)->owner == GPOINTER_TO_INT(data);
}

void keymerge_release_owner(KeyMerge *m, KeyOwner owner)
{
    g_hash_table_foreach_remove(m->claims, match_owner,
                                GINT_TO_POINTER(owner));
}

guint keymerge_size(KeyMerge *m)
{
    return g_hash_table_size(m->claims);
}

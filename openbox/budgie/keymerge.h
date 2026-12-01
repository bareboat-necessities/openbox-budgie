/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   keymerge.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* One owner per key combination.

   In Budgie mode three sources want key grabs:
    1. Budgie/GNOME window-manager keybinding settings
       (org.gnome.desktop.wm.keybindings, org.gnome.mutter.keybindings,
       com.solus-project.budgie-wm) - highest priority, they are what the
       Budgie settings UI shows;
    2. rc.xml <keyboard> bindings - kept unless a setting uses the key;
    3. accelerators registered at runtime over org.gnome.Shell
       (gnome-settings-daemon media keys) - granted only when the key is
       free, exactly like mutter, which returns action 0 otherwise.
   The registry is independent of X so it can be unit tested; the window
   manager uses "state:keycode" strings as key identities. */

#ifndef __ob_budgie_keymerge_h
#define __ob_budgie_keymerge_h

#include <glib.h>

typedef enum {
    KEY_OWNER_ACCELERATOR = 0,  /* lowest */
    KEY_OWNER_RCXML = 1,
    KEY_OWNER_SETTINGS = 2      /* highest */
} KeyOwner;

typedef struct _KeyMerge KeyMerge;

KeyMerge *keymerge_new(void);
void keymerge_free(KeyMerge *m);

/*! Ask for a key.  Returns TRUE if @source now owns @key.  A claim by a
  higher priority owner displaces a lower one; the displaced source is
  returned in @displaced (newly allocated) when not NULL.  A claim by an
  equal or lower priority owner of a taken key fails. */
gboolean keymerge_claim(KeyMerge *m, const gchar *key, KeyOwner owner,
                        const gchar *source, gchar **displaced);

/*! Release a key held by @source; returns TRUE if it was held */
gboolean keymerge_release(KeyMerge *m, const gchar *key, const gchar *source);

/*! The source owning @key, or NULL */
const gchar *keymerge_source(KeyMerge *m, const gchar *key);
/*! The owner class of @key; only valid if keymerge_source() != NULL */
KeyOwner keymerge_owner(KeyMerge *m, const gchar *key);

/*! Drop every claim of an owner class (e.g. before re-reading settings) */
void keymerge_release_owner(KeyMerge *m, KeyOwner owner);

guint keymerge_size(KeyMerge *m);

#endif

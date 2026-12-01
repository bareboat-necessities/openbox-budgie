/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   configimport.c for the Openbox Budgie window manager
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

#include "configimport.h"
#include "openbox.h"
#include "gettext.h"

#include <gio/gio.h>
#include <string.h>

static const gchar *files[] = { "rc.xml", "menu.xml", "autostart",
                                "environment", NULL };

gboolean configimport_run(gboolean force)
{
    gchar *src_dir, *dst_dir;
    gboolean ok = TRUE, any = FALSE;
    gint i;

    src_dir = g_build_filename(g_get_user_config_dir(), "openbox", NULL);
    dst_dir = g_build_filename(g_get_user_config_dir(), OB_CONFIG_DIR_NAME,
                               NULL);

    if (!g_file_test(src_dir, G_FILE_TEST_IS_DIR)) {
        g_print(_("There is no Openbox configuration in %s\n"), src_dir);
        g_free(src_dir);
        g_free(dst_dir);
        return FALSE;
    }
    if (g_mkdir_with_parents(dst_dir, 0700) != 0) {
        g_printerr(_("Unable to create %s\n"), dst_dir);
        g_free(src_dir);
        g_free(dst_dir);
        return FALSE;
    }

    for (i = 0; files[i]; ++i) {
        gchar *s = g_build_filename(src_dir, files[i], NULL);
        gchar *d = g_build_filename(dst_dir, files[i], NULL);
        GFile *sf, *df;
        GError *e = NULL;

        if (!g_file_test(s, G_FILE_TEST_EXISTS)) {
            g_free(s);
            g_free(d);
            continue;
        }
        any = TRUE;
        if (g_file_test(d, G_FILE_TEST_EXISTS) && !force) {
            g_print(_("Keeping existing %s (use --force to replace it)\n"), d);
            g_free(s);
            g_free(d);
            continue;
        }
        sf = g_file_new_for_path(s);
        df = g_file_new_for_path(d);
        if (g_file_copy(sf, df, G_FILE_COPY_OVERWRITE |
                        G_FILE_COPY_ALL_METADATA, NULL, NULL, NULL, &e))
            g_print(_("Copied %s to %s\n"), s, d);
        else {
            g_printerr(_("Unable to copy %s: %s\n"), s, e->message);
            g_error_free(e);
            ok = FALSE;
        }
        g_object_unref(sf);
        g_object_unref(df);
        g_free(s);
        g_free(d);
    }
    if (!any)
        g_print(_("No Openbox configuration files were found in %s\n"),
                src_dir);
    else
        g_print(_("The Openbox configuration in %s was not modified.\n"
                  "Note: <theme> settings are ignored; decorations follow "
                  "the GTK theme.\n"), src_dir);
    g_free(src_dir);
    g_free(dst_dir);
    return ok;
}

void configimport_show_hint(void)
{
    gchar *ours = g_build_filename(g_get_user_config_dir(),
                                   OB_CONFIG_DIR_NAME, "rc.xml", NULL);
    gchar *theirs = g_build_filename(g_get_user_config_dir(), "openbox",
                                     "rc.xml", NULL);

    if (!g_file_test(ours, G_FILE_TEST_EXISTS) &&
        g_file_test(theirs, G_FILE_TEST_EXISTS))
        g_message(_("An Openbox configuration exists in %s but is not used. "
                    "Run \"openbox-budgie --import-openbox-config\" to copy "
                    "it."), theirs);
    g_free(ours);
    g_free(theirs);
}

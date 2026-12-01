/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   compositor.c for the Openbox Budgie window manager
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

#include "compositor.h"

#include <string.h>
#include "openbox.h"
#include "config.h"
#include "debug.h"
#include "gtkui.h"
#include "budgie/budgie.h"
#include "obt/display.h"

#include <X11/extensions/Xfixes.h>
#include <signal.h>
#include <sys/types.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

static gboolean have_xfixes = FALSE;
static gint xfixes_event_base = 0;
static Atom cm_atom = None;
static gboolean active = FALSE;
static GPid helper = 0;
static guint helper_watch = 0;
static guint helper_restarts = 0;
static gboolean shutting_down = FALSE;

static void start_helper(void);

static gboolean query_active(void)
{
    return XGetSelectionOwner(obt_display, cm_atom) != None;
}

static void set_active(gboolean a)
{
    if (a == active) return;
    active = a;
    ob_debug("Compositing manager %s", a ? "started" : "stopped");
    gtkui_queue_settings_update();
}

gboolean compositor_active(void)
{
    return active;
}

GPid compositor_helper_pid(void)
{
    return helper;
}

static void helper_exited(GPid pid, gint status, gpointer data)
{
    GError *e = NULL;

    (void)data;
    g_spawn_close_pid(pid);
    helper = 0;
    helper_watch = 0;
    if (shutting_down) return;

    if (!g_spawn_check_wait_status(status, &e)) {
        g_message("The compositing manager helper exited: %s", e->message);
        g_clear_error(&e);
    }
    /* Restart a crashed compositor a few times, but never fight another
       compositing manager that took over the selection. */
    if (helper_restarts < 3 && !query_active()) {
        ++helper_restarts;
        start_helper();
    }
}

static void start_helper(void)
{
    gchar **argv = NULL;
    GError *e = NULL;

    /* only the Budgie session starts a compositor; standalone users run
       their own */
    if (!budgie_mode()) return;
    if (!config_compositor_command || !*config_compositor_command) return;
    if (helper || query_active()) return;

    if (!g_shell_parse_argv(config_compositor_command, NULL, &argv, &e)) {
        g_message("Invalid compositor command \"%s\": %s",
                  config_compositor_command, e->message);
        g_clear_error(&e);
        return;
    }
    /* the shipped launcher lives in the helper directory, which is not in
       PATH: look there for commands PATH does not have */
    if (argv[0] && !strchr(argv[0], '/')) {
        gchar *found = g_find_program_in_path(argv[0]);
        if (!found) {
            gchar *helper_path = g_build_filename(HELPERDIR, argv[0], NULL);
            if (g_file_test(helper_path, G_FILE_TEST_IS_EXECUTABLE)) {
                g_free(argv[0]);
                argv[0] = helper_path;
            } else
                g_free(helper_path);
        }
        g_free(found);
    }
    if (!g_spawn_async(NULL, argv, NULL,
                       G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
                       NULL, NULL, &helper, &e))
    {
        g_message("Unable to start the compositing manager \"%s\": %s",
                  config_compositor_command, e->message);
        g_clear_error(&e);
        helper = 0;
    } else {
        ob_debug("Started compositing manager helper pid %d", (gint)helper);
        helper_watch = g_child_watch_add(helper, helper_exited, NULL);
    }
    g_strfreev(argv);
}

void compositor_startup(gboolean reconfig)
{
    gint error_base;
    gchar *name;

    if (reconfig) {
        /* the command may have been changed or enabled */
        if (!helper && !active) start_helper();
        return;
    }

    name = g_strdup_printf("_NET_WM_CM_S%d", ob_screen);
    cm_atom = XInternAtom(obt_display, name, False);
    g_free(name);

    have_xfixes = XFixesQueryExtension(obt_display, &xfixes_event_base,
                                       &error_base);
    if (have_xfixes) {
        XFixesSelectSelectionInput(obt_display, obt_root(ob_screen), cm_atom,
                                   XFixesSetSelectionOwnerNotifyMask |
                                   XFixesSelectionWindowDestroyNotifyMask |
                                   XFixesSelectionClientCloseNotifyMask);
    } else
        g_message("XFixes is unavailable; compositing manager changes "
                  "are only detected at startup");

    active = query_active();
    shutting_down = FALSE;
    start_helper();
}

void compositor_shutdown(gboolean reconfig)
{
    if (reconfig) return;

    shutting_down = TRUE;
    if (helper_watch) g_source_remove(helper_watch);
    helper_watch = 0;
    if (helper) {
        kill(helper, SIGTERM);
        g_spawn_close_pid(helper);
        helper = 0;
    }
}

gboolean compositor_handle_event(XEvent *e)
{
    if (have_xfixes && e->type == xfixes_event_base + XFixesSelectionNotify) {
        XFixesSelectionNotifyEvent *se = (XFixesSelectionNotifyEvent*)e;
        if (se->selection == cm_atom) {
            set_active(se->subtype == XFixesSetSelectionOwnerNotify &&
                       se->owner != None);
            return TRUE;
        }
    }
    return FALSE;
}

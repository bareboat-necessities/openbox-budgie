/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   focus_cycle_popup.c for the Openbox Budgie window manager
   Copyright (c) 2006        Mikael Magnusson
   Copyright (c) 2003-2007   Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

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

/* The window switcher used when Budgie's own switcher
   (org.budgie_desktop.TabSwitcher in budgie-daemon) is not available, and
   in standalone mode.  It is display-only: while cycling, the window
   manager holds the keyboard grab and drives the selection. */

#include "focus_cycle_popup.h"
#include "focus_cycle.h"
#include "popup.h"
#include "client.h"
#include "screen.h"
#include "focus.h"
#include "openbox.h"
#include "config.h"
#include "event.h"
#include "gtkui.h"
#include "obt/display.h"

#include <gtk/gtk.h>
#include <X11/Xutil.h>

#define ICON_SIZE (gint)config_theme_window_list_icon_size

typedef struct {
    ObClient *client;
    gchar *text;
    GtkWidget *row;     /* flowbox child or listbox row */
} Target;

static struct {
    GtkWidget *window;
    GtkWidget *container;   /* GtkFlowBox (icons) or GtkListBox (list) */
    GtkWidget *title;       /* the selected window's title (icons mode) */
    GList *targets;
    ObFocusCyclePopupMode mode;
    gboolean mapped;
    ObClient *last_target;
} popup;

static ObPopup *single_popup = NULL;

static gchar *popup_get_name(ObClient *c)
{
    ObClient *p;
    gchar *title;
    const gchar *desk = NULL;

    /* find our highest direct parent */
    p = client_search_top_direct_parent(c);

    if (c->desktop != DESKTOP_ALL && c->desktop != screen_desktop)
        desk = screen_desktop_names[c->desktop];

    title = c->iconic ? c->icon_title : c->title;

    /* use the transient's parent's title/icon if we don't have one */
    if (p != c && title[0] == '\0')
        title = p->iconic ? p->icon_title : p->title;

    if (desk)
        return g_strdup_printf("%s [%s]", title, desk);
    return g_strdup(title);
}

void focus_cycle_popup_startup(gboolean reconfig)
{
    (void)reconfig;
    single_popup = popup_new();
    popup_set_text_align(single_popup, OB_POPUP_ALIGN_CENTER);
}

static void target_free(Target *t)
{
    g_free(t->text);
    g_slice_free(Target, t);
}

static void popup_cleanup(void)
{
    if (popup.window) {
        gtk_widget_destroy(popup.window);
        popup.window = NULL;
    }
    while (popup.targets) {
        target_free(popup.targets->data);
        popup.targets = g_list_delete_link(popup.targets, popup.targets);
    }
    popup.container = NULL;
    popup.title = NULL;
    popup.last_target = NULL;
}

void focus_cycle_popup_shutdown(gboolean reconfig)
{
    (void)reconfig;
    popup_cleanup();
    popup.mapped = FALSE;
    popup_free(single_popup);
    single_popup = NULL;
}

static GtkWidget *make_entry(Target *t)
{
    GtkWidget *box, *img, *label;
    GdkPixbuf *pb;
    gboolean icons = popup.mode == OB_FOCUS_CYCLE_POPUP_MODE_ICONS;
    gint size = icons ? ICON_SIZE : 24;

    box = gtk_box_new(icons ? GTK_ORIENTATION_VERTICAL
                            : GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 4);
    pb = gtkui_client_icon(t->client, size * gtkui_scale());
    img = pb ? gtk_image_new_from_pixbuf(pb)
             : gtk_image_new_from_icon_name("application-x-executable",
                                            GTK_ICON_SIZE_DND);
    if (pb) {
        cairo_surface_t *s =
            gdk_cairo_surface_create_from_pixbuf(pb, gtkui_scale(), NULL);
        gtk_image_set_from_surface(GTK_IMAGE(img), s);
        cairo_surface_destroy(s);
        g_object_unref(pb);
    }
    gtk_widget_set_size_request(img, size, size);
    gtk_box_pack_start(GTK_BOX(box), img, FALSE, FALSE, 0);
    if (!icons) {
        label = gtk_label_new(t->text);
        gtk_label_set_xalign(GTK_LABEL(label), 0.0);
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(label), 60);
        if (t->client->iconic)
            gtk_style_context_add_class(gtk_widget_get_style_context(label),
                                        "dim-label");
        gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);
    }
    gtk_widget_set_tooltip_text(box, t->text);
    return box;
}

/* build the target list, in cycling order */
static GList *collect_targets(gboolean linear)
{
    GList *it, *list = NULL;

    for (it = g_list_last(linear ? client_list : focus_order); it;
         it = g_list_previous(it))
    {
        ObClient *ft = it->data;
        if (focus_cycle_valid(ft)) {
            Target *t = g_slice_new0(Target);
            t->client = ft;
            t->text = popup_get_name(ft);
            list = g_list_prepend(list, t);
        }
    }
    return list;
}

static void build_window(void)
{
    GtkWidget *win, *box;
    GtkStyleContext *ctx;
    GdkScreen *screen;
    GdkVisual *v;
    GList *it;
    const Rect *a;

    win = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_type_hint(GTK_WINDOW(win),
                             GDK_WINDOW_TYPE_HINT_NOTIFICATION);
    gtk_window_set_accept_focus(GTK_WINDOW(win), FALSE);
    screen = gtk_widget_get_screen(win);
    v = gdk_screen_get_rgba_visual(screen);
    if (v && gdk_screen_is_composited(screen))
        gtk_widget_set_visual(win, v);
    ctx = gtk_widget_get_style_context(win);
    gtk_style_context_add_class(ctx, "osd");
    gtk_style_context_add_class(ctx, "openbox-budgie-switcher");

    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    gtk_container_add(GTK_CONTAINER(win), box);

    a = screen_physical_area_primary(FALSE);

    if (popup.mode == OB_FOCUS_CYCLE_POPUP_MODE_ICONS) {
        popup.container = gtk_flow_box_new();
        gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(popup.container),
                                        GTK_SELECTION_SINGLE);
        gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(popup.container), TRUE);
        gtk_flow_box_set_max_children_per_line(
            GTK_FLOW_BOX(popup.container),
            MAX(1, (a->width * 2 / 3) / (ICON_SIZE + 24)));
        gtk_box_pack_start(GTK_BOX(box), popup.container, TRUE, TRUE, 0);
        popup.title = gtk_label_new(NULL);
        gtk_label_set_ellipsize(GTK_LABEL(popup.title), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(popup.title), 60);
        gtk_box_pack_start(GTK_BOX(box), popup.title, FALSE, FALSE, 0);
    } else {
        popup.container = gtk_list_box_new();
        gtk_list_box_set_selection_mode(GTK_LIST_BOX(popup.container),
                                        GTK_SELECTION_SINGLE);
        gtk_box_pack_start(GTK_BOX(box), popup.container, TRUE, TRUE, 0);
    }
    gtk_widget_set_name(popup.container, "openbox-budgie-switcher-list");

    for (it = popup.targets; it; it = g_list_next(it)) {
        Target *t = it->data;
        GtkWidget *e = make_entry(t);
        if (popup.mode == OB_FOCUS_CYCLE_POPUP_MODE_ICONS) {
            t->row = gtk_flow_box_child_new();
            gtk_container_add(GTK_CONTAINER(t->row), e);
            gtk_flow_box_insert(GTK_FLOW_BOX(popup.container), t->row, -1);
        } else {
            t->row = gtk_list_box_row_new();
            gtk_container_add(GTK_CONTAINER(t->row), e);
            gtk_list_box_insert(GTK_LIST_BOX(popup.container), t->row, -1);
        }
    }

    gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
    gtk_widget_show_all(box);
    popup.window = win;

    /* center on the primary monitor */
    {
        GtkRequisition req;
        gtk_widget_get_preferred_size(win, NULL, &req);
        gtk_window_move(GTK_WINDOW(win),
                        a->x + (a->width - req.width) / 2,
                        a->y + (a->height - req.height) / 2);
    }
}

static void select_target(ObClient *c)
{
    GList *it;

    for (it = popup.targets; it; it = g_list_next(it)) {
        Target *t = it->data;
        if (t->client != c) continue;
        if (popup.mode == OB_FOCUS_CYCLE_POPUP_MODE_ICONS) {
            gtk_flow_box_select_child(GTK_FLOW_BOX(popup.container),
                                      GTK_FLOW_BOX_CHILD(t->row));
            gtk_label_set_text(GTK_LABEL(popup.title), t->text);
        } else
            gtk_list_box_select_row(GTK_LIST_BOX(popup.container),
                                    GTK_LIST_BOX_ROW(t->row));
        popup.last_target = c;
        return;
    }
}

void focus_cycle_popup_show(ObClient *c, ObFocusCyclePopupMode mode,
                            gboolean linear)
{
    g_assert(c != NULL);

    if (mode == OB_FOCUS_CYCLE_POPUP_MODE_NONE) {
        focus_cycle_popup_hide();
        return;
    }

    /* do this stuff only when the dialog is first showing */
    if (!popup.mapped) {
        popup_cleanup();
        popup.mode = mode;
        popup.targets = collect_targets(linear);
        build_window();
    }
    g_assert(popup.targets != NULL);

    select_target(c);

    if (!popup.mapped) {
        gtk_widget_show(popup.window);
        popup.mapped = TRUE;
        screen_hide_desktop_popup();
    }
}

void focus_cycle_popup_hide(void)
{
    gulong ignore_start;

    ignore_start = event_start_ignore_all_enters();
    popup_cleanup();
    event_end_ignore_all_enters(ignore_start);
    popup.mapped = FALSE;
}

void focus_cycle_popup_single_show(struct _ObClient *c)
{
    gchar *text;

    g_assert(c != NULL);

    if (!single_popup->mapped) {
        const Rect *a;

        /* position the popup */
        a = screen_physical_area_primary(FALSE);
        popup_position(single_popup, CenterGravity,
                       a->x + a->width / 2, a->y + a->height / 2);
        popup_height(single_popup, POPUP_HEIGHT);
        popup_min_width(single_popup, POPUP_WIDTH);
        popup_max_width(single_popup, MAX(a->width/3, POPUP_WIDTH));
    }

    text = popup_get_name(c);
    popup_show(single_popup, text);
    g_free(text);
    screen_hide_desktop_popup();
}

void focus_cycle_popup_single_hide(void)
{
    popup_hide(single_popup);
}

gboolean focus_cycle_popup_is_showing(ObClient *c)
{
    GList *it;

    if (!popup.mapped) return FALSE;
    for (it = popup.targets; it; it = g_list_next(it))
        if (((Target*)it->data)->client == c)
            return TRUE;
    return FALSE;
}

static ObClient* popup_revert(ObClient *target)
{
    GList *it, *itt;

    for (it = popup.targets; it; it = g_list_next(it)) {
        Target *t = it->data;
        if (t->client == target) {
            /* move to a previous window if possible */
            for (itt = it->prev; itt; itt = g_list_previous(itt)) {
                Target *t2 = itt->data;
                if (focus_cycle_valid(t2->client))
                    return t2->client;
            }

            /* otherwise move to a following window if possible */
            for (itt = it->next; itt; itt = g_list_next(itt)) {
                Target *t2 = itt->data;
                if (focus_cycle_valid(t2->client))
                    return t2->client;
            }

            /* otherwise, we can't go anywhere there is nowhere valid to go */
            return NULL;
        }
    }
    return NULL;
}

static gboolean same_targets(GList *a, GList *b)
{
    for (; a && b; a = a->next, b = b->next)
        if (((Target*)a->data)->client != ((Target*)b->data)->client)
            return FALSE;
    return a == NULL && b == NULL;
}

ObClient* focus_cycle_popup_refresh(ObClient *target,
                                    gboolean redraw,
                                    gboolean linear)
{
    GList *fresh;

    if (!popup.mapped) return NULL;

    if (!focus_cycle_valid(target))
        target = popup_revert(target);

    fresh = collect_targets(linear);
    if (!same_targets(fresh, popup.targets)) {
        ObFocusCyclePopupMode mode = popup.mode;

        popup_cleanup();
        popup.mode = mode;
        popup.targets = fresh;
        if (!popup.targets) {
            popup.mapped = FALSE;
            return NULL;
        }
        build_window();
        gtk_widget_show(popup.window);
    } else {
        g_list_free_full(fresh, (GDestroyNotify)target_free);
    }

    if (!target && popup.targets)
        target = ((Target*)popup.targets->data)->client;

    if (target && redraw)
        select_target(target);

    return target;
}

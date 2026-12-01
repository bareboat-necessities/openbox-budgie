/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   menuframe.c for the Openbox Budgie window manager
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

/* GTK presentation of Openbox menus.

   Grab ownership: a menu is usually opened from a mouse or key binding,
   while the X server holds an active (passive-grab-triggered) grab for the
   window manager's own connection.  GTK must own the pointer and keyboard
   while its menu is open, so before popping up we release the WM's grabs at
   the triggering event's timestamp and hand GTK a synthetic trigger event
   carrying the same timestamp.  While the GtkMenu is up, the X server sends
   input only to GTK's connection, so the WM's bindings cannot fire.  When
   an item is activated, GTK drops its grab first; the entry's actions run
   from an idle callback after GDK's connection has been synchronised, so
   actions that grab again (interactive move/resize, cycling) succeed. */

#include "menuframe.h"
#include "client.h"
#include "menu.h"
#include "screen.h"
#include "actions.h"
#include "event.h"
#include "grab.h"
#include "openbox.h"
#include "config.h"
#include "debug.h"
#include "gtkui.h"
#include "gettext.h"
#include "obt/display.h"

#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <string.h>

GList *menu_frame_visible = NULL;

static void build_items(ObMenuFrame *self);
static void submenu_show(GtkWidget *w, gpointer data);

typedef struct {
    ObMenuEntry *entry;
    ObMenu *menu;
    ObClient *client;
    ObMenuFrame *frame;   /* may be gone by the time we run */
    guint state;
} PendingExec;

static PendingExec *pending = NULL;
static guint pending_id = 0;

void menu_frame_startup(gboolean reconfig)
{
    (void)reconfig;
}

void menu_frame_shutdown(gboolean reconfig)
{
    (void)reconfig;
    menu_frame_hide_all();
    if (pending_id) g_source_remove(pending_id);
    pending_id = 0;
    if (pending) {
        menu_entry_unref(pending->entry);
        g_free(pending);
        pending = NULL;
    }
}

ObMenuFrame* menu_frame_new(ObMenu *menu, guint show_from, ObClient *client)
{
    ObMenuFrame *self;

    self = g_slice_new0(ObMenuFrame);
    self->menu = menu;
    self->client = client;
    self->show_from = show_from;
    self->monitor = -1;
    return self;
}

static void free_entries(ObMenuFrame *self)
{
    while (self->entries) {
        ObMenuEntryFrame *e = self->entries->data;
        menu_entry_unref(e->entry);
        g_slice_free(ObMenuEntryFrame, e);
        self->entries = g_list_delete_link(self->entries, self->entries);
    }
    self->selected = NULL;
}

void menu_frame_free(ObMenuFrame *self)
{
    if (!self) return;
    self->dying = TRUE;
    /* submenu frames are owned by their GtkMenu widgets (object data) and
       are freed when the widget is destroyed below */
    self->child = NULL;
    if (self->parent && self->parent->child == self)
        self->parent->child = NULL;

    menu_frame_visible = g_list_remove(menu_frame_visible, self);

    if (self->menu->hide_func)
        self->menu->hide_func(self, self->menu->data);

    if (self->widget && !self->parent) {
        /* top-level menus own a reference to their widget; submenus belong
           to their menu item */
        gtk_widget_destroy(GTK_WIDGET(self->widget));
        g_object_unref(self->widget);
    }
    self->widget = NULL;
    free_entries(self);

    if (!self->parent && self->menu->cleanup_func)
        self->menu->cleanup_func(self->menu, self->menu->data);

    g_slice_free(ObMenuFrame, self);
}

void menu_frame_move_on_screen(ObMenuFrame *self, gint x, gint y,
                               gint *dx, gint *dy)
{
    const Rect *a;

    *dx = *dy = 0;
    a = screen_physical_area_monitor(self->monitor >= 0 ? self->monitor :
                                     screen_monitor_pointer());

    if (x + self->area.width > a->x + a->width)
        *dx = (a->x + a->width) - (x + self->area.width);
    if (x + *dx < a->x)
        *dx = a->x - x;
    if (y + self->area.height > a->y + a->height)
        *dy = (a->y + a->height) - (y + self->area.height);
    if (y + *dy < a->y)
        *dy = a->y - y;
}

/* ---------------------------------------------------------------------- */
/* executing                                                               */

static gboolean run_pending(gpointer data)
{
    PendingExec *p = pending;
    GSList *acts;
    ObClient *client;

    (void)data;
    pending = NULL;
    pending_id = 0;
    if (!p) return FALSE;

    /* make sure GTK's ungrab reached the server before actions grab */
    gdk_display_sync(gdk_display_get_default());

    client = p->client;
    if (client && !g_list_find(client_list, client))
        client = NULL; /* it went away while the menu was open */

    if (p->entry->type == OB_MENU_ENTRY_TYPE_NORMAL &&
        p->entry->data.normal.enabled)
    {
        if (p->menu->execute_func)
            p->menu->execute_func(p->entry, NULL, client, p->state,
                                  p->menu->data);
        else {
            acts = p->entry->data.normal.actions;
            actions_run_acts(acts, OB_USER_ACTION_MENU_SELECTION, p->state,
                             -1, -1, 0, OB_FRAME_CONTEXT_NONE, client);
        }
    }
    menu_entry_unref(p->entry);
    g_free(p);
    return FALSE;
}

void menu_entry_frame_execute(ObMenuEntryFrame *self, guint state)
{
    ObMenuEntry *entry = self->entry;
    ObMenuFrame *top;

    if (entry->type != OB_MENU_ENTRY_TYPE_NORMAL ||
        !entry->data.normal.enabled)
        return;

    for (top = self->frame; top->parent; top = top->parent);

    if (pending) {
        menu_entry_unref(pending->entry);
        g_free(pending);
    }
    pending = g_new0(PendingExec, 1);
    pending->entry = entry;
    menu_entry_ref(entry);
    pending->menu = entry->menu;
    pending->client = top->client;
    pending->state = state;
    if (!pending_id)
        pending_id = g_idle_add(run_pending, NULL);
}

static void item_activate(GtkMenuItem *item, gpointer data)
{
    ObMenuEntryFrame *self = data;
    GdkEvent *ev = gtk_get_current_event();
    GdkModifierType mods = 0;
    guint state = 0;

    (void)item;
    if (ev) {
        gdk_event_get_state(ev, &mods);
        gdk_event_free(ev);
        /* the X modifier state, as Openbox actions expect */
        state = mods & (GDK_SHIFT_MASK | GDK_LOCK_MASK | GDK_CONTROL_MASK |
                        GDK_MOD1_MASK | GDK_MOD2_MASK | GDK_MOD3_MASK |
                        GDK_MOD4_MASK | GDK_MOD5_MASK);
    }
    menu_entry_frame_execute(self, state);
}

static void item_select(GtkMenuItem *item, gpointer data)
{
    ObMenuEntryFrame *self = data;
    (void)item;
    self->frame->selected = self;
}

/* ---------------------------------------------------------------------- */
/* building                                                                */

/* Openbox labels store the shortcut separately; GTK wants a mnemonic */
static gchar *mnemonic_label(const gchar *label, gunichar shortcut,
                             guint position)
{
    GString *s = g_string_new(NULL);
    const gchar *p;

    if (!label) return g_string_free(s, FALSE);
    for (p = label; *p; ++p) {
        if (shortcut && (guint)(p - label) == position)
            g_string_append_c(s, '_');
        if (*p == '_')
            g_string_append(s, "__");
        else
            g_string_append_c(s, *p);
    }
    return g_string_free(s, FALSE);
}

static GtkWidget *item_with_icon(GtkWidget *item, RrImage *icon,
                                 const gchar *icon_name,
                                 const gchar *text, gboolean mnemonic)
{
    GtkWidget *box, *label;
    GdkPixbuf *pb = NULL;
    gint size = 16;

    gtk_icon_size_lookup(GTK_ICON_SIZE_MENU, &size, NULL);
    box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    if (icon && (pb = gtkui_rrimage_to_pixbuf(icon, size))) {
        GtkWidget *img = gtk_image_new_from_pixbuf(pb);
        g_object_unref(pb);
        gtk_box_pack_start(GTK_BOX(box), img, FALSE, FALSE, 0);
    } else if (icon_name) {
        GtkWidget *img = gtk_image_new_from_icon_name(icon_name,
                                                      GTK_ICON_SIZE_MENU);
        gtk_box_pack_start(GTK_BOX(box), img, FALSE, FALSE, 0);
    }
    label = mnemonic ? gtk_label_new_with_mnemonic(text) : gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 60);
    gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(item), box);
    return item;
}

static GtkWidget *make_item(ObMenuFrame *self, ObMenuEntryFrame *ef)
{
    ObMenuEntry *e = ef->entry;
    GtkWidget *item = NULL;
    gchar *text;

    switch (e->type) {
    case OB_MENU_ENTRY_TYPE_NORMAL:
        text = mnemonic_label(e->data.normal.label, e->data.normal.shortcut,
                              e->data.normal.shortcut_position);
        if (e->data.normal.radio) {
            /* e.g. the window's desktop in the client menu */
            item = gtk_check_menu_item_new_with_mnemonic(text);
            gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(item),
                                                  TRUE);
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item),
                                           e->data.normal.checked);
        } else
            item = item_with_icon(gtk_menu_item_new(), e->data.normal.icon,
                                  e->data.normal.icon_name, text, TRUE);
        g_free(text);
        gtk_widget_set_sensitive(item, e->data.normal.enabled);
        g_signal_connect(item, "activate", G_CALLBACK(item_activate), ef);
        break;
    case OB_MENU_ENTRY_TYPE_SUBMENU:
    {
        ObMenu *sub = e->data.submenu.submenu;
        GtkWidget *submenu;
        ObMenuFrame *sf;

        if (!sub) return NULL;
        text = mnemonic_label(sub->title ? sub->title : sub->name,
                              sub->shortcut, sub->shortcut_position);
        item = item_with_icon(gtk_menu_item_new(), e->data.submenu.icon,
                              NULL, text, TRUE);
        g_free(text);

        /* the submenu's contents are built when it opens, so pipe menus
           and dynamic menus are always current */
        submenu = gtk_menu_new();
        sf = menu_frame_new(sub, e->data.submenu.show_from, self->client);
        sf->parent = self;
        sf->parent_entry = ef;
        sf->widget = submenu;
        g_object_set_data_full(G_OBJECT(submenu), "ob-menu-frame", sf,
                               (GDestroyNotify)menu_frame_free);
        g_signal_connect(submenu, "show", G_CALLBACK(submenu_show), sf);
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), submenu);
        break;
    }
    case OB_MENU_ENTRY_TYPE_SEPARATOR:
        if (e->data.separator.label) {
            /* a labelled separator is a menu header */
            GtkWidget *label;
            gchar *markup;

            item = gtk_menu_item_new();
            markup = g_markup_printf_escaped("<b>%s</b>",
                                             e->data.separator.label);
            label = gtk_label_new(NULL);
            gtk_label_set_markup(GTK_LABEL(label), markup);
            gtk_label_set_xalign(GTK_LABEL(label), 0.0);
            g_free(markup);
            gtk_container_add(GTK_CONTAINER(item), label);
            gtk_widget_set_sensitive(item, FALSE);
        } else
            item = gtk_separator_menu_item_new();
        break;
    }
    if (item)
        g_signal_connect(item, "select", G_CALLBACK(item_select), ef);
    return item;
}

static void clear_widget(ObMenuFrame *self)
{
    GList *children, *it;

    children = gtk_container_get_children(GTK_CONTAINER(self->widget));
    for (it = children; it; it = g_list_next(it))
        gtk_widget_destroy(GTK_WIDGET(it->data));
    g_list_free(children);
}

static void build_items(ObMenuFrame *self)
{
    GList *it;
    guint i;

    clear_widget(self);
    free_entries(self);

    /* Openbox's "more" menus split huge menus; GTK menus scroll, so show
       everything from show_from on */
    for (i = 0, it = self->menu->entries; it; it = g_list_next(it), ++i) {
        ObMenuEntryFrame *ef;
        GtkWidget *w;

        if (i < self->show_from) continue;

        ef = g_slice_new0(ObMenuEntryFrame);
        ef->entry = it->data;
        ef->frame = self;
        menu_entry_ref(ef->entry);
        self->entries = g_list_append(self->entries, ef);

        if ((w = make_item(self, ef))) {
            ef->widget = w;
            gtk_menu_shell_append(GTK_MENU_SHELL(self->widget), w);
            gtk_widget_show_all(w);
        }
    }

    if (!self->entries) {
        /* GTK does not show empty menus; say so instead */
        GtkWidget *w = gtk_menu_item_new_with_label(_("(empty)"));
        gtk_widget_set_sensitive(w, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(self->widget), w);
        gtk_widget_show(w);
    }
}

static gboolean update_model(ObMenuFrame *self)
{
    /* pipe menus run their command when they are shown */
    if (self->menu->execute)
        menu_pipe_execute(self->menu);

    if (self->menu->update_func)
        if (!self->menu->update_func(self, self->menu->data))
            return FALSE;
    /* submenus added by name (client menu, menu.xml) are linked lazily */
    menu_find_submenus(self->menu);
    return TRUE;
}

static void submenu_show(GtkWidget *w, gpointer data)
{
    ObMenuFrame *self = data;

    (void)w;
    if (self->dying) return;
    if (self->parent) {
        if (self->parent->child && self->parent->child != self)
            menu_frame_visible = g_list_remove(menu_frame_visible,
                                               self->parent->child);
        self->parent->child = self;
        self->parent->child_entry = self->parent_entry;
    }
    if (!update_model(self)) {
        clear_widget(self);
        free_entries(self);
    } else
        build_items(self);
    if (self->menu->show_func)
        self->menu->show_func(self, self->menu->data);
    if (!g_list_find(menu_frame_visible, self))
        menu_frame_visible = g_list_append(menu_frame_visible, self);
}

void menu_frame_render(ObMenuFrame *self)
{
    if (self->widget && gtk_widget_get_visible(GTK_WIDGET(self->widget)))
        build_items(self);
}

void menu_frame_select(ObMenuFrame *self, ObMenuEntryFrame *entry,
                       gboolean immediate)
{
    (void)immediate;
    if (entry && entry->widget && self->widget)
        gtk_menu_shell_select_item(GTK_MENU_SHELL(self->widget),
                                   GTK_WIDGET(entry->widget));
    self->selected = entry;
}

/* ---------------------------------------------------------------------- */
/* showing                                                                 */

static gboolean free_later(gpointer data)
{
    menu_frame_free(data);
    return FALSE;
}

static void top_deactivate(GtkMenuShell *shell, gpointer data)
{
    ObMenuFrame *self = data;
    (void)shell;
    /* destroying from inside the signal would upset GtkMenu, so do it from
       an idle; the frame is no longer considered visible right away */
    menu_frame_visible = g_list_remove(menu_frame_visible, self);
    if (self->child)
        menu_frame_visible = g_list_remove(menu_frame_visible, self->child);
    g_idle_add(free_later, self);
}

static void release_wm_grabs(void)
{
    Time t = event_time();

    /* passive grabs from the binding that opened the menu */
    XUngrabPointer(obt_display, t ? t : CurrentTime);
    XUngrabKeyboard(obt_display, t ? t : CurrentTime);
    XFlush(obt_display);
}

gboolean menu_frame_show_topmenu(ObMenuFrame *self, const GravityPoint *pos,
                                 gint monitor, gboolean mouse,
                                 gboolean user_positioned)
{
    GdkDisplay *display = gdk_display_get_default();
    GdkWindow *root;
    GdkEvent *trigger;
    GdkSeat *seat;
    GdkRectangle rect;
    GtkRequisition req;
    gint x, y;

    (void)user_positioned;
    if (!display) return FALSE;

    if (grab_on_keyboard() || grab_on_pointer()) {
        /* an interactive action owns the input */
        return FALSE;
    }

    self->monitor = monitor;
    self->widget = gtk_menu_new();
    gtk_menu_set_reserve_toggle_size(GTK_MENU(self->widget), TRUE);
    g_object_ref_sink(self->widget);

    if (!update_model(self)) {
        gtk_widget_destroy(GTK_WIDGET(self->widget));
        g_object_unref(self->widget);
        self->widget = NULL;
        return FALSE;
    }
    build_items(self);

    gtk_widget_show_all(GTK_WIDGET(self->widget));
    gtk_widget_get_preferred_size(GTK_WIDGET(self->widget), NULL, &req);
    self->area.width = req.width;
    self->area.height = req.height;

    if (pos->x.center)
        x = screen_physical_area_monitor(monitor)->x +
            (screen_physical_area_monitor(monitor)->width - req.width) / 2;
    else if (pos->x.opposite)
        x = screen_physical_area_monitor(monitor)->x +
            screen_physical_area_monitor(monitor)->width - pos->x.pos -
            req.width;
    else
        x = pos->x.pos;
    if (pos->y.center)
        y = screen_physical_area_monitor(monitor)->y +
            (screen_physical_area_monitor(monitor)->height - req.height) / 2;
    else if (pos->y.opposite)
        y = screen_physical_area_monitor(monitor)->y +
            screen_physical_area_monitor(monitor)->height - pos->y.pos -
            req.height;
    else
        y = pos->y.pos;

    if (self->menu->place_func)
        self->menu->place_func(self, &x, &y, mouse, self->menu->data);

    self->area.x = x;
    self->area.y = y;

    if (self->menu->show_func)
        self->menu->show_func(self, self->menu->data);

    g_signal_connect(self->widget, "deactivate", G_CALLBACK(top_deactivate),
                     self);

    release_wm_grabs();

    root = gdk_screen_get_root_window(gdk_display_get_default_screen(display));
    seat = gdk_display_get_default_seat(display);
    trigger = gdk_event_new(mouse ? GDK_BUTTON_PRESS : GDK_KEY_PRESS);
    if (mouse) {
        trigger->button.window = g_object_ref(root);
        trigger->button.time = gtkui_event_time();
        trigger->button.button = 3;
        trigger->button.x_root = x;
        trigger->button.y_root = y;
    } else {
        trigger->key.window = g_object_ref(root);
        trigger->key.time = gtkui_event_time();
    }
    gdk_event_set_device(trigger, mouse ? gdk_seat_get_pointer(seat)
                                        : gdk_seat_get_keyboard(seat));

    rect.x = x;
    rect.y = y;
    rect.width = 1;
    rect.height = 1;
    gtk_menu_popup_at_rect(GTK_MENU(self->widget), root, &rect,
                           GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_NORTH_WEST,
                           trigger);
    gdk_event_free(trigger);

    if (!gtk_widget_get_visible(GTK_WIDGET(self->widget))) {
        g_message("Unable to show the menu \"%s\"", self->menu->name);
        return FALSE;
    }

    if (!mouse)
        gtk_menu_shell_select_first(GTK_MENU_SHELL(self->widget), TRUE);

    menu_frame_visible = g_list_prepend(menu_frame_visible, self);
    return TRUE;
}

void menu_frame_hide_all(void)
{
    GList *it;

    for (it = menu_frame_visible; it; it = g_list_next(it)) {
        ObMenuFrame *f = it->data;
        if (!f->parent && f->widget) {
            gtk_menu_popdown(GTK_MENU(f->widget));
            /* deactivate does the rest */
            break;
        }
    }
}

void menu_frame_hide_all_client(ObClient *client)
{
    GList *it;

    for (it = menu_frame_visible; it; it = g_list_next(it)) {
        ObMenuFrame *f = it->data;
        if (!f->parent && f->client == client) {
            menu_frame_hide_all();
            return;
        }
    }
}

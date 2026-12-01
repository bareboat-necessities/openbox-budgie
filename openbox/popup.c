/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   popup.c for the Openbox Budgie window manager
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

#include "popup.h"
#include "openbox.h"
#include "screen.h"
#include "compositor.h"

#include <gtk/gtk.h>
#include <string.h>
#include <X11/Xutil.h>

static void setup_visual(GtkWidget *w)
{
    GdkScreen *s = gtk_widget_get_screen(w);
    GdkVisual *v = gdk_screen_get_rgba_visual(s);
    if (v && gdk_screen_is_composited(s))
        gtk_widget_set_visual(w, v);
}

ObPopup *popup_new(void)
{
    ObPopup *self = g_slice_new0(ObPopup);

    self->gravity = NorthWestGravity;
    self->maxw = G_MAXINT;
    self->align = -1;
    /* the GTK window is created when the popup is first shown: most
       popups (move/resize, desktop switch, key chains) never are */
    return self;
}

static void apply_align(ObPopup *self)
{
    gfloat x;

    if (self->align < 0) return;
    x = self->align == OB_POPUP_ALIGN_LEFT ? 0.0 :
        (self->align == OB_POPUP_ALIGN_RIGHT ? 1.0 : 0.5);
    gtk_label_set_xalign(GTK_LABEL(self->label), x);
    gtk_label_set_justify(GTK_LABEL(self->label),
                          self->align == OB_POPUP_ALIGN_LEFT ?
                          GTK_JUSTIFY_LEFT :
                          (self->align == OB_POPUP_ALIGN_RIGHT ?
                           GTK_JUSTIFY_RIGHT : GTK_JUSTIFY_CENTER));
}

static void measure_strings(ObPopup *self)
{
    PangoLayout *l;
    guint i;
    gint w, maxw = 0;

    if (!self->measure) return;
    l = gtk_widget_create_pango_layout(GTK_WIDGET(self->label), NULL);
    for (i = 0; i < self->measure->len; ++i) {
        pango_layout_set_text(l, g_ptr_array_index(self->measure, i), -1);
        pango_layout_get_pixel_size(l, &w, NULL);
        maxw = MAX(maxw, w);
    }
    g_object_unref(l);
    g_ptr_array_unref(self->measure);
    self->measure = NULL;
    /* plus the box border on both sides */
    self->minw = MAX(self->minw, maxw + 24);
}

static void popup_realize(ObPopup *self)
{
    GtkWidget *win, *box, *label;
    GtkStyleContext *ctx;

    if (self->window) return;

    win = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_type_hint(GTK_WINDOW(win), GDK_WINDOW_TYPE_HINT_NOTIFICATION);
    gtk_window_set_accept_focus(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    gtk_widget_set_app_paintable(win, FALSE);
    setup_visual(win);
    ctx = gtk_widget_get_style_context(win);
    gtk_style_context_add_class(ctx, "osd");
    gtk_style_context_add_class(ctx, "openbox-budgie-popup");

    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    label = gtk_label_new(NULL);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), box);
    gtk_widget_show_all(box);

    self->window = win;
    self->box = box;
    self->label = label;
    apply_align(self);
    measure_strings(self);
}

void popup_free(ObPopup *self)
{
    if (!self) return;
    popup_hide(self);
    if (self->window)
        gtk_widget_destroy(GTK_WIDGET(self->window));
    if (self->measure)
        g_ptr_array_unref(self->measure);
    g_slice_free(ObPopup, self);
}

void popup_position(ObPopup *self, gint gravity, gint x, gint y)
{
    self->gravity = gravity;
    self->x = x;
    self->y = y;
}

void popup_height(ObPopup *self, gint h)
{
    self->h = h;
}

void popup_min_width(ObPopup *self, gint minw)
{
    self->minw = minw;
}

void popup_max_width(ObPopup *self, gint maxw)
{
    self->maxw = maxw > 0 ? maxw : G_MAXINT;
}

void popup_text_width_to_strings(ObPopup *self, gchar **strings, gint num)
{
    gint i;

    if (!self->measure)
        self->measure = g_ptr_array_new_with_free_func(g_free);
    for (i = 0; i < num; ++i) {
        guint j;
        gboolean seen = FALSE;

        if (!strings[i]) continue;
        /* desktop names are measured again on every update: keep each
           string once, so the list stays bounded until the popup exists */
        for (j = 0; j < self->measure->len && !seen; ++j)
            seen = !strcmp(g_ptr_array_index(self->measure, j), strings[i]);
        if (!seen)
            g_ptr_array_add(self->measure, g_strdup(strings[i]));
    }
    if (self->window)
        measure_strings(self);
}

void popup_text_width_to_string(ObPopup *self, gchar *text)
{
    popup_text_width_to_strings(self, &text, 1);
}

void popup_set_text_align(ObPopup *self, ObPopupAlign align)
{
    self->align = align;
    if (self->label)
        apply_align(self);
}

static void place_and_map(ObPopup *self)
{
    GtkRequisition req;
    gint w, h, x, y;
    const Rect *area;

    gtk_widget_set_size_request(GTK_WIDGET(self->window),
                                self->minw > 0 ? self->minw : -1,
                                self->h > 0 ? self->h : -1);
    gtk_widget_get_preferred_size(GTK_WIDGET(self->window), NULL, &req);
    w = MIN(MAX(req.width, self->minw), self->maxw);
    h = MAX(req.height, self->h);

    x = self->x;
    y = self->y;
    switch (self->gravity) {
    case NorthGravity:     x -= w / 2; break;
    case NorthEastGravity: x -= w - 1; break;
    case WestGravity:      y -= h / 2; break;
    case CenterGravity:    x -= w / 2; y -= h / 2; break;
    case EastGravity:      x -= w - 1; y -= h / 2; break;
    case SouthWestGravity: y -= h - 1; break;
    case SouthGravity:     x -= w / 2; y -= h - 1; break;
    case SouthEastGravity: x -= w - 1; y -= h - 1; break;
    default: break;
    }

    /* keep it on the monitor it is meant for */
    {
        Rect r;
        RECT_SET(r, self->x, self->y, 1, 1);
        area = screen_physical_area_monitor(screen_find_monitor(&r));
        x = MAX(area->x, MIN(x, area->x + area->width - w));
        y = MAX(area->y, MIN(y, area->y + area->height - h));
    }

    gtk_window_move(GTK_WINDOW(self->window), x, y);
    gtk_window_resize(GTK_WINDOW(self->window), w, h);
    if (!self->mapped) {
        gtk_widget_show(GTK_WIDGET(self->window));
        self->mapped = TRUE;
    }
}

static gboolean popup_show_timeout(gpointer data)
{
    ObPopup *self = data;

    self->delay_timer = 0;
    place_and_map(self);
    return FALSE;
}

void popup_delay_show(ObPopup *self, gulong msec, gchar *text)
{
    popup_realize(self);
    gtk_label_set_text(GTK_LABEL(self->label), text ? text : "");

    if (msec && !self->mapped) {
        if (!self->delay_timer)
            self->delay_timer = g_timeout_add(msec, popup_show_timeout, self);
    } else {
        if (self->delay_timer) g_source_remove(self->delay_timer);
        self->delay_timer = 0;
        place_and_map(self);
    }
}

void popup_hide(ObPopup *self)
{
    if (self->delay_timer) g_source_remove(self->delay_timer);
    self->delay_timer = 0;
    if (self->mapped) {
        gtk_widget_hide(GTK_WIDGET(self->window));
        self->mapped = FALSE;
    }
    self->client = NULL;
}

/* ---------------------------------------------------------------------- */
/* pager popup: the desktop name and a row of desktop indicators          */

static gboolean pager_draw(GtkWidget *w, cairo_t *cr, gpointer data)
{
    ObPagerPopup *self = data;
    GtkStyleContext *ctx = gtk_widget_get_style_context(w);
    GdkRGBA fg;
    gint width, height, n, i, size, gap, x0;

    n = MAX(1, (gint)self->desks);
    width = gtk_widget_get_allocated_width(w);
    height = gtk_widget_get_allocated_height(w);
    gtk_style_context_get_color(ctx, gtk_style_context_get_state(ctx), &fg);

    gap = 4;
    size = MIN(height, (width - gap * (n - 1)) / n);
    size = MAX(4, size);
    x0 = (width - (size * n + gap * (n - 1))) / 2;

    for (i = 0; i < n; ++i) {
        gdouble x = x0 + i * (size + gap) + 0.5;
        cairo_rectangle(cr, x, 0.5, size - 1, size - 1);
        if ((guint)i == self->curdesk) {
            gdk_cairo_set_source_rgba(cr, &fg);
            cairo_fill(cr);
        } else {
            cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue,
                                  fg.alpha * 0.5);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
        }
    }
    return FALSE;
}

ObPagerPopup *pager_popup_new(void)
{
    ObPagerPopup *self = g_slice_new0(ObPagerPopup);

    self->popup = popup_new();
    popup_set_text_align(self->popup, OB_POPUP_ALIGN_CENTER);
    return self;
}

static void pager_popup_realize(ObPagerPopup *self)
{
    GtkWidget *area;

    if (self->popup->extra) return;
    popup_realize(self->popup);
    area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, -1, 16);
    g_signal_connect(area, "draw", G_CALLBACK(pager_draw), self);
    gtk_box_pack_start(GTK_BOX(self->popup->box), area, FALSE, FALSE, 0);
    gtk_widget_show(area);
    self->popup->extra = area;
}

void pager_popup_free(ObPagerPopup *self)
{
    if (!self) return;
    popup_free(self->popup);
    g_slice_free(ObPagerPopup, self);
}

void pager_popup_delay_show(ObPagerPopup *self, gulong msec,
                            gchar *text, guint desk)
{
    pager_popup_realize(self);
    self->desks = screen_num_desktops;
    self->curdesk = desk;
    gtk_widget_set_size_request(GTK_WIDGET(self->popup->extra),
                                MIN(16 * (gint)self->desks + 4 *
                                    ((gint)self->desks - 1), 400), 16);
    gtk_widget_queue_draw(GTK_WIDGET(self->popup->extra));
    popup_delay_show(self->popup, msec, text);
}

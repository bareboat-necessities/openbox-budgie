/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   screenshot.c for the Openbox Budgie window manager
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

#include "screenshot.h"
#include "../openbox.h"
#include "../client.h"
#include "../focus.h"
#include "../frame.h"
#include "../debug.h"
#include "../gtkui.h"
#include "obt/display.h"

#include <gtk/gtk.h>
#include <X11/extensions/Xfixes.h>
#include <X11/Xutil.h>
#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define NAME "org.buddiesofbudgie.BudgieScreenshot"
#define PATH "/org/buddiesofbudgie/Screenshot"

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='org.buddiesofbudgie.BudgieScreenshot'>"
    "    <method name='Screenshot'>"
    "      <arg type='b' direction='in' name='include_cursor'/>"
    "      <arg type='b' direction='in' name='flash'/>"
    "      <arg type='s' direction='in' name='filename'/>"
    "      <arg type='b' direction='out' name='success'/>"
    "      <arg type='s' direction='out' name='filename_used'/>"
    "    </method>"
    "    <method name='ScreenshotArea'>"
    "      <arg type='i' direction='in' name='x'/>"
    "      <arg type='i' direction='in' name='y'/>"
    "      <arg type='i' direction='in' name='width'/>"
    "      <arg type='i' direction='in' name='height'/>"
    "      <arg type='b' direction='in' name='include_cursor'/>"
    "      <arg type='b' direction='in' name='flash'/>"
    "      <arg type='s' direction='in' name='filename'/>"
    "      <arg type='b' direction='out' name='success'/>"
    "      <arg type='s' direction='out' name='filename_used'/>"
    "    </method>"
    "    <method name='ScreenshotWindow'>"
    "      <arg type='b' direction='in' name='include_frame'/>"
    "      <arg type='b' direction='in' name='include_cursor'/>"
    "      <arg type='b' direction='in' name='flash'/>"
    "      <arg type='s' direction='in' name='filename'/>"
    "      <arg type='b' direction='out' name='success'/>"
    "      <arg type='s' direction='out' name='filename_used'/>"
    "    </method>"
    "    <method name='FlashArea'>"
    "      <arg type='i' direction='in' name='x'/>"
    "      <arg type='i' direction='in' name='y'/>"
    "      <arg type='i' direction='in' name='width'/>"
    "      <arg type='i' direction='in' name='height'/>"
    "    </method>"
    "  </interface>"
    "</node>";

static GDBusConnection *conn = NULL;
static GDBusNodeInfo *node_info = NULL;
static guint reg_id = 0, own_id = 0;

static gboolean flash_hide(gpointer data)
{
    gtk_widget_destroy(GTK_WIDGET(data));
    return FALSE;
}

static void flash_area(gint x, gint y, gint w, gint h)
{
    GtkWidget *win = gtk_window_new(GTK_WINDOW_POPUP);
    GtkCssProvider *css = gtk_css_provider_new();

    gtk_css_provider_load_from_data(css, "* { background-color: white; }",
                                    -1, NULL);
    gtk_style_context_add_provider(gtk_widget_get_style_context(win),
                                   GTK_STYLE_PROVIDER(css),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    gtk_window_move(GTK_WINDOW(win), x, y);
    gtk_window_resize(GTK_WINDOW(win), MAX(1, w), MAX(1, h));
    gtk_widget_show(win);
    g_timeout_add(150, flash_hide, win);
}

static void add_cursor(GdkPixbuf *pb, gint ox, gint oy)
{
    XFixesCursorImage *ci;
    gint ev, er, x, y;
    gint w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
    gint stride = gdk_pixbuf_get_rowstride(pb);
    guchar *px = gdk_pixbuf_get_pixels(pb);

    if (!XFixesQueryExtension(obt_display, &ev, &er)) return;
    if (!(ci = XFixesGetCursorImage(obt_display))) return;
    for (y = 0; y < ci->height; ++y)
        for (x = 0; x < ci->width; ++x) {
            gint dx = ci->x - ci->xhot - ox + x, dy = ci->y - ci->yhot - oy + y;
            gulong p = ci->pixels[y * ci->width + x];
            guint a = (p >> 24) & 0xff;
            guchar *d;
            if (dx < 0 || dy < 0 || dx >= w || dy >= h || !a) continue;
            d = px + dy * stride + dx * gdk_pixbuf_get_n_channels(pb);
            /* the cursor image is premultiplied ARGB */
            d[0] = ((p >> 16) & 0xff) + d[0] * (255 - a) / 255;
            d[1] = ((p >> 8) & 0xff) + d[1] * (255 - a) / 255;
            d[2] = (p & 0xff) + d[2] * (255 - a) / 255;
        }
    XFree(ci);
}

static gboolean save(GdkPixbuf *pb, const gchar *filename, gchar **used)
{
    GError *e = NULL;

    if (!filename || !*filename) {
        /* to the clipboard */
        gtk_clipboard_set_image(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD),
                                pb);
        *used = g_strdup("");
        return TRUE;
    }
    if (g_path_is_absolute(filename))
        *used = g_strdup(filename);
    else {
        gchar *name = g_str_has_suffix(filename, ".png") ?
            g_strdup(filename) : g_strconcat(filename, ".png", NULL);
        *used = g_build_filename(g_get_tmp_dir(), name, NULL);
        g_free(name);
    }
    if (!gdk_pixbuf_save(pb, *used, "png", &e, NULL)) {
        g_message("Unable to save the screenshot %s: %s", *used, e->message);
        g_error_free(e);
        return FALSE;
    }
    return TRUE;
}

static guint mask_shift(gulong mask)
{
    guint s = 0;
    if (!mask) return 0;
    while (!(mask & 1)) { mask >>= 1; ++s; }
    return s;
}

/* The root window's pixels through the window manager's own connection.
   gdk_pixbuf_get_from_window() reads them through cairo-xlib, which keeps
   an MIT-SHM segment of the screen's size allocated after the first
   screenshot. */
static GdkPixbuf *grab_root(gint x, gint y, gint w, gint h)
{
    XImage *img;
    GdkPixbuf *pb;
    guchar *dst;
    gint row, col, stride;
    guint rs, gs, bs;
    gulong rm, gm, bm;

    obt_display_ignore_errors(TRUE);
    img = XGetImage(obt_display, obt_root(ob_screen), x, y, w, h, AllPlanes,
                    ZPixmap);
    obt_display_ignore_errors(FALSE);
    if (!img) return NULL;
    if (img->depth < 15 || !img->red_mask) {     /* not TrueColor */
        XDestroyImage(img);
        return NULL;
    }
    pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, w, h);
    if (!pb) {
        XDestroyImage(img);
        return NULL;
    }
    rm = img->red_mask; gm = img->green_mask; bm = img->blue_mask;
    rs = mask_shift(rm); gs = mask_shift(gm); bs = mask_shift(bm);
    dst = gdk_pixbuf_get_pixels(pb);
    stride = gdk_pixbuf_get_rowstride(pb);
    for (row = 0; row < h; ++row) {
        guchar *p = dst + row * stride;
        for (col = 0; col < w; ++col) {
            gulong px = XGetPixel(img, col, row);
            /* scale each channel to 8 bits (handles 16-bit visuals) */
            p[0] = (guchar)(((px & rm) >> rs) * 255 / (rm >> rs));
            p[1] = (guchar)(((px & gm) >> gs) * 255 / (gm >> gs));
            p[2] = (guchar)(((px & bm) >> bs) * 255 / (bm >> bs));
            p += 3;
        }
    }
    XDestroyImage(img);
    return pb;
}

/* GDK's scale factor: GTK windows (the flash) and the screenshot
   application work in logical pixels, X in physical ones */
static gint gdk_scale(void)
{
    return MAX(1, gdk_window_get_scale_factor(gdk_get_default_root_window()));
}

/* x, y, w, h in physical (X) pixels */
static gboolean capture(gint x, gint y, gint w, gint h, gboolean cursor,
                        gboolean flash, const gchar *filename, gchar **used)
{
    GdkPixbuf *pb;
    gboolean ok;
    gint sw = DisplayWidth(obt_display, ob_screen);
    gint sh = DisplayHeight(obt_display, ob_screen);
    gint scale = gdk_scale();

    *used = g_strdup(filename ? filename : "");
    /* clip to the screen */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    w = MIN(w, sw - x);
    h = MIN(h, sh - y);
    if (w <= 0 || h <= 0) return FALSE;

    pb = grab_root(x, y, w, h);
    if (!pb) return FALSE;
    if (cursor) add_cursor(pb, x, y);
    g_free(*used);
    ok = save(pb, filename, used);
    g_object_unref(pb);
    if (ok && flash)
        flash_area(x / scale, y / scale, w / scale, h / scale);
    return ok;
}

static void method_call(GDBusConnection *c, const gchar *sender,
                        const gchar *path, const gchar *iface,
                        const gchar *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer data)
{
    gboolean cursor, flash, frame, ok;
    const gchar *filename;
    gchar *used = NULL;
    gint x, y, w, h;

    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(method, "Screenshot")) {
        g_variant_get(params, "(bb&s)", &cursor, &flash, &filename);
        ok = capture(0, 0, DisplayWidth(obt_display, ob_screen),
                     DisplayHeight(obt_display, ob_screen), cursor, flash,
                     filename, &used);
    } else if (!g_strcmp0(method, "ScreenshotArea")) {
        g_variant_get(params, "(iiiibb&s)", &x, &y, &w, &h, &cursor, &flash,
                      &filename);
        if (w <= 0 || h <= 0) {
            g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                G_DBUS_ERROR_FAILED,
                "screenshot_area Invalid sizing parameters");
            return;
        }
        /* the area comes from the screenshot application, in GDK's
           logical pixels (as gdk_pixbuf_get_from_window() took them) */
        {
            gint sc = gdk_scale();
            ok = capture(x * sc, y * sc, w * sc, h * sc, cursor, flash,
                         filename, &used);
        }
    } else if (!g_strcmp0(method, "ScreenshotWindow")) {
        ObClient *cl = focus_client;
        g_variant_get(params, "(bbb&s)", &frame, &cursor, &flash, &filename);
        if (!cl) {
            g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                G_DBUS_ERROR_FAILED, "Cannot find active window");
            return;
        }
        if (frame) {
            x = cl->frame->area.x;
            y = cl->frame->area.y;
            w = cl->frame->area.width;
            h = cl->frame->area.height;
        } else {
            /* the visible client area (without a CSD shadow) */
            x = cl->frame->area.x + MAX(0, cl->frame->size.left);
            y = cl->frame->area.y + MAX(0, cl->frame->size.top);
            w = cl->frame->area.width - MAX(0, cl->frame->size.left) -
                MAX(0, cl->frame->size.right);
            h = cl->frame->area.height - MAX(0, cl->frame->size.top) -
                MAX(0, cl->frame->size.bottom);
        }
        /* frame geometry is in physical pixels already */
        ok = capture(x, y, w, h, cursor, flash, filename, &used);
    } else if (!g_strcmp0(method, "FlashArea")) {
        g_variant_get(params, "(iiii)", &x, &y, &w, &h);
        if (w <= 0 || h <= 0) {
            g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                G_DBUS_ERROR_FAILED,
                "flash area - Invalid sizing parameters");
            return;
        }
        flash_area(x, y, w, h);
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    } else {
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method);
        return;
    }

    if (!ok)
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_FAILED,
                                              "Failed to save image");
    else
        g_dbus_method_invocation_return_value(inv,
                                              g_variant_new("(bs)", TRUE,
                                                            used ? used : ""));
    g_free(used);
}

static const GDBusInterfaceVTable vtable = { method_call, NULL, NULL, {0} };

void screenshot_startup(GDBusConnection *bus)
{
    GError *e = NULL;

    conn = g_object_ref(bus);
    node_info = g_dbus_node_info_new_for_xml(introspection_xml, &e);
    g_assert_no_error(e);
    reg_id = g_dbus_connection_register_object(conn, PATH,
                                               node_info->interfaces[0],
                                               &vtable, NULL, NULL, &e);
    if (!reg_id) {
        g_message("Unable to register %s: %s", PATH, e->message);
        g_clear_error(&e);
    }
    own_id = g_bus_own_name_on_connection(conn, NAME,
                                          G_BUS_NAME_OWNER_FLAGS_REPLACE,
                                          NULL, NULL, NULL, NULL);
}

void screenshot_shutdown(void)
{
    if (!conn) return;
    if (own_id) g_bus_unown_name(own_id);
    if (reg_id) g_dbus_connection_unregister_object(conn, reg_id);
    own_id = reg_id = 0;
    g_dbus_node_info_unref(node_info);
    node_info = NULL;
    g_object_unref(conn);
    conn = NULL;
}

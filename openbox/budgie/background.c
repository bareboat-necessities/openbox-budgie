/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   background.c for the Openbox Budgie window manager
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

#include "background.h"
#include "settings.h"
#include "../openbox.h"
#include "../screen.h"
#include "../debug.h"
#include "obt/display.h"
#include "obt/prop.h"

#include <gdk/gdk.h>
#include <cairo.h>
#include <cairo-xlib.h>
#include <X11/Xutil.h>
#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define SCHEMA "org.gnome.desktop.background"

static GSettings *gs = NULL;
static GSettings *iface = NULL;
static Pixmap current_pixmap = None;
static guint update_id = 0;

static void parse_color(const gchar *s, gdouble *r, gdouble *g, gdouble *b)
{
    GdkRGBA c;
    if (s && gdk_rgba_parse(&c, s)) {
        *r = c.red; *g = c.green; *b = c.blue;
    } else {
        *r = 0.15; *g = 0.18; *b = 0.22;
    }
}

static void paint_color(cairo_t *cr, gint x, gint y, gint w, gint h)
{
    gchar *p = g_settings_get_string(gs, "primary-color");
    gchar *s = g_settings_get_string(gs, "secondary-color");
    gchar *shading = g_settings_get_string(gs, "color-shading-type");
    gdouble r1, g1, b1, r2, g2, b2;

    parse_color(p, &r1, &g1, &b1);
    parse_color(s, &r2, &g2, &b2);
    if (!g_strcmp0(shading, "horizontal") || !g_strcmp0(shading, "vertical")) {
        cairo_pattern_t *pat = !g_strcmp0(shading, "horizontal") ?
            cairo_pattern_create_linear(x, 0, x + w, 0) :
            cairo_pattern_create_linear(0, y, 0, y + h);
        cairo_pattern_add_color_stop_rgb(pat, 0, r1, g1, b1);
        cairo_pattern_add_color_stop_rgb(pat, 1, r2, g2, b2);
        cairo_set_source(cr, pat);
        cairo_pattern_destroy(pat);
    } else
        cairo_set_source_rgb(cr, r1, g1, b1);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
    g_free(p);
    g_free(s);
    g_free(shading);
}

static void paint_image(cairo_t *cr, GdkPixbuf *pb, const gchar *opt,
                        gint x, gint y, gint w, gint h)
{
    gint iw = gdk_pixbuf_get_width(pb), ih = gdk_pixbuf_get_height(pb);
    gdouble sx = 1, sy = 1, ox, oy;

    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);

    if (!g_strcmp0(opt, "wallpaper")) {
        cairo_pattern_t *pat;
        gdk_cairo_set_source_pixbuf(cr, pb, x, y);
        pat = cairo_get_source(cr);
        cairo_pattern_set_extend(pat, CAIRO_EXTEND_REPEAT);
        cairo_paint(cr);
        cairo_restore(cr);
        return;
    }
    if (!g_strcmp0(opt, "stretched")) {
        sx = (gdouble)w / iw;
        sy = (gdouble)h / ih;
    } else if (!g_strcmp0(opt, "scaled")) {
        sx = sy = MIN((gdouble)w / iw, (gdouble)h / ih);
    } else if (!g_strcmp0(opt, "centered")) {
        sx = sy = 1;
    } else { /* zoom (default) and spanned per monitor area */
        sx = sy = MAX((gdouble)w / iw, (gdouble)h / ih);
    }
    ox = x + (w - iw * sx) / 2.0;
    oy = y + (h - ih * sy) / 2.0;
    cairo_translate(cr, ox, oy);
    cairo_scale(cr, sx, sy);
    gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
}

static GdkPixbuf *load_picture(void)
{
    gchar *uri = NULL, *path;
    GdkPixbuf *pb = NULL;
    GError *e = NULL;

    if (iface) {
        gchar *scheme = NULL;
        GSettingsSchema *schema;
        g_object_get(iface, "settings-schema", &schema, NULL);
        if (g_settings_schema_has_key(schema, "color-scheme"))
            scheme = g_settings_get_string(iface, "color-scheme");
        g_settings_schema_unref(schema);
        if (!g_strcmp0(scheme, "prefer-dark")) {
            g_object_get(gs, "settings-schema", &schema, NULL);
            if (g_settings_schema_has_key(schema, "picture-uri-dark"))
                uri = g_settings_get_string(gs, "picture-uri-dark");
            g_settings_schema_unref(schema);
        }
        g_free(scheme);
    }
    if (!uri || !*uri) {
        g_free(uri);
        uri = g_settings_get_string(gs, "picture-uri");
    }
    if (!uri || !*uri) {
        g_free(uri);
        return NULL;
    }
    path = g_str_has_prefix(uri, "file://") ?
        g_filename_from_uri(uri, NULL, NULL) : g_strdup(uri);
    if (path && (pb = gdk_pixbuf_new_from_file(path, &e)) == NULL) {
        static gchar *reported = NULL;
        /* every background setting change redraws; say it once */
        if (g_strcmp0(reported, path)) {
            g_message("Unable to load the background %s: %s", path,
                      e->message);
            g_free(reported);
            reported = g_strdup(path);
        }
        g_clear_error(&e);
    }
    g_free(path);
    g_free(uri);
    return pb;
}

/* CAIRO_FORMAT_RGB24 is the pixel layout of the usual 24/32-bit TrueColor
   visual; other visuals are drawn through cairo-xlib */
static gboolean image_matches_visual(Display *d)
{
    Visual *v = DefaultVisual(d, ob_screen);
    gint depth = DefaultDepth(d, ob_screen);

    XPixmapFormatValues *f;
    gint i, n = 0;
    gboolean bpp32 = FALSE;

    if (!((depth == 24 || depth == 32) && v->class == TrueColor &&
          v->red_mask == 0xff0000 && v->green_mask == 0x00ff00 &&
          v->blue_mask == 0x0000ff))
        return FALSE;
    /* the image's pixels must be 32 bits wide, as cairo's are (a depth 24
       format can store 24-bit packed pixels) */
    if ((f = XListPixmapFormats(d, &n))) {
        for (i = 0; i < n; ++i)
            if (f[i].depth == depth)
                bpp32 = f[i].bits_per_pixel == 32;
        XFree(f);
    }
    return bpp32;
}

static void upload(Display *d, Pixmap pix, cairo_surface_t *surf,
                   gint w, gint h)
{
    XImage *img;
    GC gc;

    img = XCreateImage(d, DefaultVisual(d, ob_screen),
                       DefaultDepth(d, ob_screen), ZPixmap, 0,
                       (char*)cairo_image_surface_get_data(surf), w, h, 32,
                       cairo_image_surface_get_stride(surf));
    if (!img) return;
    img->byte_order = (G_BYTE_ORDER == G_LITTLE_ENDIAN) ? LSBFirst : MSBFirst;
    gc = XCreateGC(d, pix, 0, NULL);
    /* Xlib splits large images into several requests */
    XPutImage(d, pix, gc, img, 0, 0, 0, 0, w, h);
    XFreeGC(d, gc);
    img->data = NULL; /* owned by cairo */
    XDestroyImage(img);
}

static gboolean do_update(gpointer data)
{
    Display *d = obt_display;
    Window root = obt_root(ob_screen);
    gint w = DisplayWidth(d, ob_screen), h = DisplayHeight(d, ob_screen);
    Pixmap pix;
    cairo_surface_t *surf;
    cairo_t *cr;
    GdkPixbuf *pb;
    gchar *opt;
    guint i;
    gboolean image;

    (void)data;
    update_id = 0;
    if (!gs) return FALSE;

    pix = XCreatePixmap(d, root, w, h, DefaultDepth(d, ob_screen));
    /* Draw into client memory and upload it once.  Drawing on the pixmap
       through cairo-xlib made cairo upload through MIT-SHM and keep its
       shared memory pool (tens of megabytes at 1080p) for as long as the
       connection lives, for a picture drawn once. */
    image = image_matches_visual(d);
    if (image)
        surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    else
        surf = cairo_xlib_surface_create(d, pix, DefaultVisual(d, ob_screen),
                                         w, h);
    cr = cairo_create(surf);

    opt = g_settings_get_string(gs, "picture-options");
    pb = !g_strcmp0(opt, "none") ? NULL : load_picture();

    if (pb && !g_strcmp0(opt, "spanned")) {
        paint_color(cr, 0, 0, w, h);
        paint_image(cr, pb, "zoom", 0, 0, w, h);
    } else {
        for (i = 0; i < screen_num_monitors; ++i) {
            const Rect *a = screen_physical_area_monitor(i);
            paint_color(cr, a->x, a->y, a->width, a->height);
            if (pb)
                paint_image(cr, pb, opt, a->x, a->y, a->width, a->height);
        }
    }
    if (pb) g_object_unref(pb);
    g_free(opt);

    cairo_destroy(cr);
    cairo_surface_flush(surf);
    if (image && cairo_surface_status(surf) == CAIRO_STATUS_SUCCESS)
        upload(d, pix, surf, w, h);
    cairo_surface_destroy(surf);

    XSetWindowBackgroundPixmap(d, root, pix);
    XClearWindow(d, root);
    OBT_PROP_SET32(root, XROOTPMAP_ID, PIXMAP, pix);
    OBT_PROP_SET32(root, ESETROOT_PMAP_ID, PIXMAP, pix);
    if (current_pixmap) XFreePixmap(d, current_pixmap);
    current_pixmap = pix;
    XFlush(d);
    ob_debug("Desktop background updated (%dx%d)", w, h);
    return FALSE;
}

void background_queue_update(void)
{
    if (!gs || update_id) return;
    update_id = g_idle_add(do_update, NULL);
}

static void changed(GSettings *s, const gchar *key, gpointer data)
{
    (void)s; (void)data;
    if (g_str_has_prefix(key, "picture-") || g_str_has_suffix(key, "-color")
        || !strcmp(key, "color-shading-type") || !strcmp(key, "color-scheme"))
        background_queue_update();
}

void background_startup(void)
{
    if (!(gs = settings_get(SCHEMA))) return;
    iface = settings_get("org.gnome.desktop.interface");
    g_signal_connect(gs, "changed", G_CALLBACK(changed), NULL);
    if (iface)
        g_signal_connect(iface, "changed::color-scheme",
                         G_CALLBACK(changed), NULL);
    background_queue_update();
}

void background_shutdown(void)
{
    if (update_id) g_source_remove(update_id);
    update_id = 0;
    if (gs) g_signal_handlers_disconnect_by_func(gs, changed, NULL);
    if (iface) g_signal_handlers_disconnect_by_func(iface, changed, NULL);
    gs = iface = NULL;
    /* the pixmap stays as the root background until the server resets */
}

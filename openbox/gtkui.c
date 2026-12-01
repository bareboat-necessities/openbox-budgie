/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   gtkui.c for the Openbox Budgie window manager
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

#include "gtkui.h"
#include "openbox.h"
#include "client.h"
#include "config.h"
#include "compositor.h"
#include "decor.h"
#include "frame.h"
#include "event.h"
#include "debug.h"
#include "budgie/budgie.h"
#include "budgie/settings.h"
#include "gettext.h"

#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <string.h>
#include "obt/display.h"

static gboolean gtk_ok = FALSE;
static gboolean started = FALSE;
static guint update_idle = 0;
static gulong settings_handlers[8];
static gulong screen_handler = 0;
static RrPixel32 *default_icon = NULL;
static gint default_icon_w = 0, default_icon_h = 0;

gboolean gtkui_init(gint *argc, gchar ***argv)
{
    if (gtk_ok) return TRUE;

    /* The window manager is an X11 program: never let GDK pick Wayland */
    gdk_set_allowed_backends("x11");
    g_set_application_name("Openbox Budgie");

    /* The window manager never draws with OpenGL, but GDK initialises GLX
       while opening the display to choose its visuals, which maps the
       whole Mesa stack, LLVM included for llvmpipe and radeonsi (about
       50 MB RSS, 9 MB of it private).  GDK_GL=disable skips that.  GDK
       reads it only during initialisation; the previous value is restored
       so that programs the window manager starts keep their GL. */
    {
        gchar *old_gl = g_strdup(g_getenv("GDK_GL"));

        g_setenv("GDK_GL", "disable", TRUE);
        gtk_ok = gtk_init_check(argc, argv);
        if (old_gl)
            g_setenv("GDK_GL", old_gl, TRUE);
        else
            g_unsetenv("GDK_GL");
        g_free(old_gl);
    }
    if (!gtk_ok)
        g_warning("Unable to initialize GTK on the display");
    return gtk_ok;
}

gint gtkui_scale(void)
{
    GdkDisplay *d;
    GdkMonitor *m;
    gint s = 1;

    if (!gtk_ok) return 1;
    /* org.gnome.desktop.interface scaling-factor overrides in Budgie mode */
    if (budgie_mode() && (s = budgie_settings_scaling_factor()) > 0)
        return s;

    d = gdk_display_get_default();
    m = d ? gdk_display_get_primary_monitor(d) : NULL;
    if (!m && d) m = gdk_display_get_monitor(d, 0);
    s = m ? gdk_monitor_get_scale_factor(m) : 1;
    return MAX(1, s);
}

static gchar *last_font = NULL, *last_icons = NULL;

static void collect_settings(ObDecorSettings *s, gchar **free1,
                             gchar **free2, gchar **free3)
{
    GtkSettings *gs = gtk_settings_get_default();
    gchar *theme = NULL, *layout = NULL;
    gint xft_dpi = 0;
    gboolean dark = FALSE;

    memset(s, 0, sizeof(*s));
    g_free(last_font);
    g_free(last_icons);
    g_object_get(gs, "gtk-theme-name", &theme,
                 "gtk-decoration-layout", &layout,
                 "gtk-xft-dpi", &xft_dpi,
                 "gtk-application-prefer-dark-theme", &dark,
                 "gtk-font-name", &last_font,
                 "gtk-icon-theme-name", &last_icons,
                 NULL);
    s->gtk_font = last_font;
    s->icon_theme = last_icons;

    s->gtk_theme = theme;
    *free1 = theme;

    /* Button layout precedence (see doc/SETTINGS.md):
       Budgie mode: org.gnome.desktop.wm.preferences button-layout.
       standalone:  rc.xml <theme><titleLayout> when given, otherwise
                    GTK's gtk-decoration-layout (XSETTINGS/settings.ini). */
    *free2 = NULL;
    if (budgie_mode()) {
        *free2 = budgie_settings_button_layout();
        s->button_layout = *free2;
    } else if (config_title_layout_gtk) {
        s->button_layout = config_title_layout_gtk;
    } else {
        s->button_layout = layout;
    }
    if (*free2) g_free(layout);
    else *free2 = layout;

    *free3 = NULL;
    if (budgie_mode())
        s->titlebar_font = *free3 = budgie_settings_titlebar_font();
    else
        s->titlebar_font = config_titlebar_font;

    s->rtl = gtk_widget_get_default_direction() == GTK_TEXT_DIR_RTL;
    /* invisible borders and shadows need translucent frames */
    s->composited = compositor_active() && frame_has_alpha();
    s->scale = gtkui_scale();
    s->dpi = xft_dpi > 0 ? xft_dpi / 1024.0 : 96.0;
    s->prefer_dark = dark;
}

static gboolean update_settings(gpointer data)
{
    ObDecorSettings s;
    gchar *f1, *f2, *f3;
    GList *it;

    (void)data;
    update_idle = 0;
    if (!started) return FALSE;

    collect_settings(&s, &f1, &f2, &f3);
    if (decor_configure(&s)) {
        ob_debug("Decoration settings changed: %s", decor_describe());
        for (it = client_list; it; it = g_list_next(it))
            frame_adjust_decor_settings(((ObClient*)it->data)->frame);
    }
    g_free(f1);
    g_free(f2);
    g_free(f3);
    return FALSE;
}

void gtkui_queue_settings_update(void)
{
    if (!started || update_idle) return;
    update_idle = g_idle_add_full(G_PRIORITY_HIGH_IDLE, update_settings,
                                  NULL, NULL);
}

static void on_setting_changed(GObject *o, GParamSpec *p, gpointer data)
{
    (void)o; (void)data;
    ob_debug("GTK setting %s changed", p->name);
    gtkui_queue_settings_update();
}

static void on_monitors_changed(GdkScreen *s, gpointer data)
{
    (void)s; (void)data;
    gtkui_queue_settings_update();
}

static void load_default_icon(void)
{
    GdkPixbuf *pb;
    gint x, y, n, stride;
    const guchar *px;

    pb = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(),
                                  "application-x-executable", 48,
                                  GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (!pb) {
        /* a plain grey square, never fails */
        default_icon_w = default_icon_h = 16;
        default_icon = g_new(RrPixel32, 16 * 16);
        for (x = 0; x < 16 * 16; ++x)
            default_icon[x] = 0xff808080;
        return;
    }
    default_icon_w = gdk_pixbuf_get_width(pb);
    default_icon_h = gdk_pixbuf_get_height(pb);
    n = gdk_pixbuf_get_n_channels(pb);
    stride = gdk_pixbuf_get_rowstride(pb);
    px = gdk_pixbuf_read_pixels(pb);
    default_icon = g_new(RrPixel32, default_icon_w * default_icon_h);
    for (y = 0; y < default_icon_h; ++y)
        for (x = 0; x < default_icon_w; ++x) {
            const guchar *p = px + y * stride + x * n;
            guint32 a = n == 4 ? p[3] : 0xff;
            default_icon[y * default_icon_w + x] =
                (a << RrDefaultAlphaOffset) |
                ((guint32)p[0] << RrDefaultRedOffset) |
                ((guint32)p[1] << RrDefaultGreenOffset) |
                ((guint32)p[2] << RrDefaultBlueOffset);
        }
    g_object_unref(pb);
}

const RrPixel32 *gtkui_default_icon(gint *w, gint *h)
{
    if (!default_icon) load_default_icon();
    *w = default_icon_w;
    *h = default_icon_h;
    return default_icon;
}

void gtkui_startup(gboolean reconfig)
{
    ObDecorSettings s;
    gchar *f1, *f2, *f3;
    GError *e = NULL;
    GtkSettings *gs;
    const gchar *props[] = { "notify::gtk-theme-name",
                             "notify::gtk-font-name",
                             "notify::gtk-xft-dpi",
                             "notify::gtk-decoration-layout",
                             "notify::gtk-application-prefer-dark-theme",
                             "notify::gtk-icon-theme-name",
                             NULL };
    gint i;

    if (reconfig) {
        /* rc.xml may have changed the title layout or font */
        gtkui_queue_settings_update();
        return;
    }

    if (!gtk_ok)
        ob_exit_with_error(_("GTK could not be initialized, so window "
                             "decorations cannot be drawn."));

    collect_settings(&s, &f1, &f2, &f3);
    if (!decor_startup(&s, &e))
        ob_exit_with_error(e ? e->message :
                           _("Unable to load the GTK decoration theme."));
    g_free(f1);
    g_free(f2);
    g_free(f3);
    ob_debug("Decorations: %s", decor_describe());

    gs = gtk_settings_get_default();
    for (i = 0; props[i]; ++i)
        settings_handlers[i] = g_signal_connect(gs, props[i],
                                                G_CALLBACK(on_setting_changed),
                                                NULL);
    screen_handler = g_signal_connect(gdk_screen_get_default(),
                                      "monitors-changed",
                                      G_CALLBACK(on_monitors_changed), NULL);
    started = TRUE;
}

void gtkui_shutdown(gboolean reconfig)
{
    GtkSettings *gs;
    gint i;

    if (reconfig) return;

    started = FALSE;
    if (update_idle) g_source_remove(update_idle);
    update_idle = 0;
    gs = gtk_settings_get_default();
    for (i = 0; i < (gint)G_N_ELEMENTS(settings_handlers); ++i)
        if (settings_handlers[i]) {
            g_signal_handler_disconnect(gs, settings_handlers[i]);
            settings_handlers[i] = 0;
        }
    if (screen_handler)
        g_signal_handler_disconnect(gdk_screen_get_default(), screen_handler);
    screen_handler = 0;
    decor_shutdown();
    g_free(default_icon);
    default_icon = NULL;
}

GdkPixbuf *gtkui_rrimage_to_pixbuf(RrImage *img, gint size)
{
    RrImagePic *best = NULL;
    GdkPixbuf *pb, *scaled;
    gint i, x, y, stride;
    guchar *px;

    if (!img || !img->set || img->set->n_original <= 0) return NULL;

    /* the smallest original at least @size, else the largest */
    for (i = 0; i < img->set->n_original; ++i) {
        RrImagePic *p = img->set->original[i];
        if (!best) best = p;
        else if (best->width < size && p->width > best->width) best = p;
        else if (p->width >= size && p->width < best->width) best = p;
    }
    if (!best || best->width <= 0 || best->height <= 0) return NULL;

    pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, best->width,
                        best->height);
    stride = gdk_pixbuf_get_rowstride(pb);
    px = gdk_pixbuf_get_pixels(pb);
    for (y = 0; y < best->height; ++y)
        for (x = 0; x < best->width; ++x) {
            RrPixel32 p = best->data[y * best->width + x];
            guchar *d = px + y * stride + x * 4;
            d[0] = (p >> RrDefaultRedOffset) & 0xff;
            d[1] = (p >> RrDefaultGreenOffset) & 0xff;
            d[2] = (p >> RrDefaultBlueOffset) & 0xff;
            d[3] = (p >> RrDefaultAlphaOffset) & 0xff;
        }
    if (best->width == size && best->height == size)
        return pb;

    if (best->width >= best->height)
        scaled = gdk_pixbuf_scale_simple(pb, size,
                                         MAX(1, size * best->height /
                                             best->width),
                                         GDK_INTERP_BILINEAR);
    else
        scaled = gdk_pixbuf_scale_simple(pb, MAX(1, size * best->width /
                                                 best->height), size,
                                         GDK_INTERP_BILINEAR);
    g_object_unref(pb);
    return scaled;
}

GdkPixbuf *gtkui_client_icon(ObClient *c, gint size)
{
    return gtkui_rrimage_to_pixbuf(client_icon(c), size);
}

guint32 gtkui_event_time(void)
{
    Time t = event_time();
    return t ? (guint32)t : GDK_CURRENT_TIME;
}

gulong gtkui_theme_pixel(const gchar *color_name)
{
    GtkStyleContext *ctx;
    GtkWidgetPath *path;
    GdkRGBA c = { 0.5, 0.5, 0.5, 1.0 };
    Visual *v = DefaultVisual(obt_display, ob_screen);
    gulong r, g, b;

    if (gtk_ok) {
        ctx = gtk_style_context_new();
        path = gtk_widget_path_new();
        gtk_widget_path_append_type(path, GTK_TYPE_WINDOW);
        gtk_style_context_set_path(ctx, path);
        gtk_widget_path_free(path);
        if (!gtk_style_context_lookup_color(ctx, color_name, &c) &&
            g_str_has_prefix(color_name, "theme_"))
            gtk_style_context_lookup_color(ctx, color_name + 6, &c);
        g_object_unref(ctx);
    }

    if (v->class != TrueColor && v->class != DirectColor)
        return WhitePixel(obt_display, ob_screen);

    /* scale each channel into the visual's mask */
#define CHAN(val, mask) \
    ((gulong)((val) * (gdouble)((mask) >> __builtin_ctzl(mask)) + 0.5) << \
     __builtin_ctzl(mask))
    r = CHAN(c.red, v->red_mask);
    g = CHAN(c.green, v->green_mask);
    b = CHAN(c.blue, v->blue_mask);
#undef CHAN
    return r | g | b;
}

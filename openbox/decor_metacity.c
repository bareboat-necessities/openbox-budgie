/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   decor_metacity.c for the Openbox Budgie window manager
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

/* The GTK 3 decoration backend.

   libmetacity (Debian package libmetacity3) implements server-side
   decorations directly with GtkStyleContext: the frame is styled through the
   "window.background.ssd > decoration", "headerbar.titlebar", "label.title"
   and "button.titlebutton.{close,maximize,minimize}" CSS nodes of the active
   GTK theme, measurements come from the theme's CSS (borders, padding,
   margins, min-width/min-height, box-shadow extents) and the frame is
   painted with gtk_render_background/frame/layout.  This is the same code
   path GNOME Flashback's Metacity uses, so frames match GTK CSD headerbars
   rather than an approximation of their colours.

   We use META_THEME_TYPE_GTK only; metacity XML themes are not loaded. */

#include "decor.h"

#include <string.h>
#include <gtk/gtk.h>
#include <libmetacity/meta-theme.h>
#include <libmetacity/meta-button.h>
#include <libmetacity/meta-frame-borders.h>
#include <libmetacity/meta-frame-enums.h>

static MetaTheme *theme = NULL;
static GdkPixbuf *fallback_icon = NULL;  /* per current scale */
static ObDecorSettings current;
static gchar *description = NULL;
static guint generation = 0;

/* cache of borders per state, invalidated whenever settings change */
typedef struct {
    ObDecorType type;
    guint flags;
    gchar *variant;
} BorderKey;

static GHashTable *border_cache = NULL;

/* flags that can influence the borders */
#define BORDER_FLAG_MASK (OB_DECOR_FLAG_MAXIMIZED | OB_DECOR_FLAG_SHADED | \
                          OB_DECOR_FLAG_FULLSCREEN | \
                          OB_DECOR_FLAG_TILED_LEFT | \
                          OB_DECOR_FLAG_TILED_RIGHT | \
                          OB_DECOR_FLAG_ALLOWS_HRESIZE | \
                          OB_DECOR_FLAG_ALLOWS_VRESIZE | \
                          OB_DECOR_FLAG_FOCUSED)

static guint border_key_hash(gconstpointer p)
{
    const BorderKey *k = p;
    return (k->type * 7919u) ^ k->flags ^
        (k->variant ? g_str_hash(k->variant) : 0);
}

static gboolean border_key_equal(gconstpointer a, gconstpointer b)
{
    const BorderKey *x = a, *y = b;
    return x->type == y->type && x->flags == y->flags &&
        g_strcmp0(x->variant, y->variant) == 0;
}

static void border_key_free(gpointer p)
{
    BorderKey *k = p;
    g_free(k->variant);
    g_free(k);
}

static void free_settings(ObDecorSettings *s)
{
    g_free((gchar*)s->gtk_theme);
    g_free((gchar*)s->button_layout);
    g_free((gchar*)s->titlebar_font);
    g_free((gchar*)s->gtk_font);
    g_free((gchar*)s->icon_theme);
    memset(s, 0, sizeof(*s));
}

static void copy_settings(ObDecorSettings *dst, const ObDecorSettings *src)
{
    dst->gtk_theme = g_strdup(src->gtk_theme);
    dst->button_layout = g_strdup(src->button_layout ? src->button_layout
                                  : "menu:minimize,maximize,close");
    dst->titlebar_font = g_strdup(src->titlebar_font);
    dst->rtl = src->rtl;
    dst->composited = src->composited;
    dst->scale = MAX(1, src->scale);
    dst->dpi = src->dpi > 0 ? src->dpi : 96.0;
    dst->prefer_dark = src->prefer_dark;
    dst->gtk_font = g_strdup(src->gtk_font);
    dst->icon_theme = g_strdup(src->icon_theme);
}

static gchar *default_gtk_theme(void)
{
    gchar *name = NULL;
    GtkSettings *s = gtk_settings_get_default();
    if (s) g_object_get(s, "gtk-theme-name", &name, NULL);
    if (!name || !*name) {
        g_free(name);
        name = g_strdup("Adwaita");
    }
    return name;
}

static void apply_to_theme(void)
{
    meta_theme_set_composited(theme, current.composited);
    meta_theme_set_scale(theme, current.scale);
    meta_theme_set_dpi(theme, current.dpi);
    meta_theme_set_button_layout(theme, current.button_layout, current.rtl);
    if (current.titlebar_font && *current.titlebar_font) {
        PangoFontDescription *fd =
            pango_font_description_from_string(current.titlebar_font);
        meta_theme_set_titlebar_font(theme, fd);
        pango_font_description_free(fd);
    } else
        meta_theme_set_titlebar_font(theme, NULL);
    meta_theme_invalidate(theme);
}

static gboolean load_theme(GError **error)
{
    MetaTheme *t;
    gchar *name;

    name = current.gtk_theme && *current.gtk_theme ?
        g_strdup(current.gtk_theme) : default_gtk_theme();

    t = meta_theme_new(META_THEME_TYPE_GTK);
    if (!meta_theme_load(t, name, error)) {
        g_object_unref(t);
        g_free(name);
        return FALSE;
    }
    if (theme) g_object_unref(theme);
    theme = t;

    g_free(description);
    description = g_strdup_printf("gtk3/libmetacity theme=%s scale=%d "
                                  "composited=%s layout=%s",
                                  name, current.scale,
                                  current.composited ? "yes" : "no",
                                  current.button_layout);
    g_free(name);
    apply_to_theme();
    return TRUE;
}

static void invalidate_cache(void)
{
    g_clear_object(&fallback_icon);
    if (border_cache) g_hash_table_remove_all(border_cache);
    ++generation;
}

gboolean decor_startup(const ObDecorSettings *settings, GError **error)
{
    g_return_val_if_fail(theme == NULL, FALSE);

    copy_settings(&current, settings);
    border_cache = g_hash_table_new_full(border_key_hash, border_key_equal,
                                         border_key_free, g_free);
    if (!load_theme(error)) {
        g_hash_table_destroy(border_cache);
        border_cache = NULL;
        free_settings(&current);
        return FALSE;
    }
    invalidate_cache();
    return TRUE;
}

/* libmetacity requires a mini icon whenever a menu button is drawn */
static GdkPixbuf *get_fallback_icon(void)
{
    if (!fallback_icon) {
        GtkIconTheme *it = gtk_icon_theme_get_default();
        const gchar *names[] = { "application-x-executable",
                                 "window-new", "image-missing", NULL };
        gint i;
        for (i = 0; names[i] && !fallback_icon; ++i)
            fallback_icon = gtk_icon_theme_load_icon_for_scale(
                it, names[i], 16, current.scale,
                GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        if (!fallback_icon) {
            fallback_icon = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8,
                                           16 * current.scale,
                                           16 * current.scale);
            gdk_pixbuf_fill(fallback_icon, 0x00000000);
        }
    }
    return fallback_icon;
}

void decor_shutdown(void)
{
    g_clear_object(&fallback_icon);
    if (theme) g_object_unref(theme);
    theme = NULL;
    if (border_cache) g_hash_table_destroy(border_cache);
    border_cache = NULL;
    free_settings(&current);
    g_free(description);
    description = NULL;
}

gboolean decor_configure(const ObDecorSettings *s)
{
    ObDecorSettings n;
    gboolean reload, changed;

    g_return_val_if_fail(theme != NULL, FALSE);

    copy_settings(&n, s);
    reload = g_strcmp0(n.gtk_theme, current.gtk_theme) != 0;
    changed = reload ||
        g_strcmp0(n.button_layout, current.button_layout) != 0 ||
        g_strcmp0(n.titlebar_font, current.titlebar_font) != 0 ||
        n.rtl != current.rtl || n.composited != current.composited ||
        n.scale != current.scale || n.dpi != current.dpi ||
        n.prefer_dark != current.prefer_dark ||
        g_strcmp0(n.gtk_font, current.gtk_font) != 0 ||
        g_strcmp0(n.icon_theme, current.icon_theme) != 0;

    if (!changed) {
        free_settings(&n);
        return FALSE;
    }

    free_settings(&current);
    current = n;

    if (reload) {
        GError *e = NULL;
        if (!load_theme(&e)) {
            g_warning("Unable to load GTK theme \"%s\" for decorations: %s",
                      current.gtk_theme, e ? e->message : "unknown error");
            g_clear_error(&e);
            /* keep the previous MetaTheme object, just reapply settings */
            apply_to_theme();
        }
    } else
        apply_to_theme();

    invalidate_cache();
    return TRUE;
}

const ObDecorSettings *decor_settings(void)
{
    return &current;
}

const gchar *decor_describe(void)
{
    return description ? description : "gtk3/libmetacity (not loaded)";
}

guint decor_cache_generation(void)
{
    return generation;
}

static MetaFrameType frame_type(ObDecorType t)
{
    switch (t) {
    case OB_DECOR_TYPE_DIALOG:       return META_FRAME_TYPE_DIALOG;
    case OB_DECOR_TYPE_MODAL_DIALOG: return META_FRAME_TYPE_MODAL_DIALOG;
    case OB_DECOR_TYPE_UTILITY:      return META_FRAME_TYPE_UTILITY;
    case OB_DECOR_TYPE_MENU:         return META_FRAME_TYPE_MENU;
    case OB_DECOR_TYPE_BORDER:       return META_FRAME_TYPE_BORDER;
    case OB_DECOR_TYPE_ATTACHED:     return META_FRAME_TYPE_ATTACHED;
    case OB_DECOR_TYPE_NORMAL:
    default:                         return META_FRAME_TYPE_NORMAL;
    }
}

static MetaFrameFlags frame_flags(guint f)
{
    MetaFrameFlags m = 0;
    if (f & OB_DECOR_FLAG_FOCUSED)         m |= META_FRAME_HAS_FOCUS;
    if (f & OB_DECOR_FLAG_MAXIMIZED)       m |= META_FRAME_MAXIMIZED;
    if (f & OB_DECOR_FLAG_SHADED)          m |= META_FRAME_SHADED;
    if (f & OB_DECOR_FLAG_FULLSCREEN)      m |= META_FRAME_FULLSCREEN;
    if (f & OB_DECOR_FLAG_TILED_LEFT)      m |= META_FRAME_TILED_LEFT;
    if (f & OB_DECOR_FLAG_TILED_RIGHT)     m |= META_FRAME_TILED_RIGHT;
    if (f & OB_DECOR_FLAG_FLASHING)        m |= META_FRAME_IS_FLASHING;
    if (f & OB_DECOR_FLAG_STUCK)           m |= META_FRAME_STUCK;
    if (f & OB_DECOR_FLAG_ABOVE)           m |= META_FRAME_ABOVE;
    if (f & OB_DECOR_FLAG_ALLOWS_MENU)     m |= META_FRAME_ALLOWS_MENU;
    if (f & OB_DECOR_FLAG_ALLOWS_MINIMIZE) m |= META_FRAME_ALLOWS_MINIMIZE;
    if (f & OB_DECOR_FLAG_ALLOWS_MAXIMIZE) m |= META_FRAME_ALLOWS_MAXIMIZE;
    if (f & OB_DECOR_FLAG_ALLOWS_CLOSE)    m |= META_FRAME_ALLOWS_DELETE;
    if (f & OB_DECOR_FLAG_ALLOWS_HRESIZE)  m |= META_FRAME_ALLOWS_HORIZONTAL_RESIZE;
    if (f & OB_DECOR_FLAG_ALLOWS_VRESIZE)  m |= META_FRAME_ALLOWS_VERTICAL_RESIZE;
    if (f & OB_DECOR_FLAG_ALLOWS_MOVE)     m |= META_FRAME_ALLOWS_MOVE;
    if (f & OB_DECOR_FLAG_ALLOWS_SHADE)    m |= META_FRAME_ALLOWS_SHADE;
    return m;
}

static const gchar *state_variant(const ObDecorState *st)
{
    if (st->variant && *st->variant) return st->variant;
    return current.prefer_dark ? "dark" : NULL;
}

/* the pad only applies to sides that show borders */
static void pad_amounts(const ObDecorState *st, gint *ph, gint *pb)
{
    gboolean full = (st->flags & (OB_DECOR_FLAG_MAXIMIZED |
                                  OB_DECOR_FLAG_FULLSCREEN)) != 0;
    *ph = full ? 0 : MAX(0, st->pad);
    *pb = (full || (st->flags & OB_DECOR_FLAG_SHADED)) ? 0 : MAX(0, st->pad);
}

/* Maximized and fullscreen frames have no invisible borders: shadows and
   resize margins would spill onto other monitors and the panel. */
static gboolean strip_invisible(const ObDecorState *st)
{
    return (st->flags & (OB_DECOR_FLAG_MAXIMIZED |
                         OB_DECOR_FLAG_FULLSCREEN)) != 0;
}

static void get_borders(const ObDecorState *st, MetaFrameBorders *b)
{
    BorderKey key, *k;
    MetaFrameBorders *cached;

    key.type = st->type;
    key.flags = st->flags & BORDER_FLAG_MASK;
    key.variant = (gchar*)state_variant(st);

    if ((cached = g_hash_table_lookup(border_cache, &key))) {
        *b = *cached;
        return;
    }
    meta_theme_get_frame_borders(theme, key.variant, frame_type(st->type),
                                 frame_flags(st->flags), b);
    k = g_new(BorderKey, 1);
    k->type = key.type;
    k->flags = key.flags;
    k->variant = g_strdup(key.variant);
    g_hash_table_insert(border_cache, k, g_memdup2(b, sizeof(*b)));
}

void decor_measure(const ObDecorState *st, gint client_w, gint client_h,
                   ObDecorGeometry *g)
{
    MetaFrameBorders b;
    MetaFrameGeometry fg;
    MetaButton **buttons;
    gint ph, pb, i, scale;

    g_return_if_fail(theme != NULL);

    memset(g, 0, sizeof(*g));
    pad_amounts(st, &ph, &pb);
    scale = current.scale;

    get_borders(st, &b);

    meta_theme_calc_geometry(theme, state_variant(st), frame_type(st->type),
                             frame_flags(st->flags),
                             MAX(1, client_w) + ph * 2,
                             (st->flags & OB_DECOR_FLAG_SHADED) ?
                             0 : MAX(1, client_h) + pb,
                             &fg);

    /* calc_geometry fills fg.borders; prefer it but fall back to the cache */
    if (fg.borders.total.top == 0 && fg.borders.total.left == 0 &&
        fg.borders.total.right == 0 && fg.borders.total.bottom == 0)
        fg.borders = b;

    g->visible.left = fg.borders.visible.left + ph;
    g->visible.right = fg.borders.visible.right + ph;
    g->visible.top = fg.borders.visible.top;
    g->visible.bottom = fg.borders.visible.bottom + pb;
    g->invisible.left = fg.borders.invisible.left;
    g->invisible.right = fg.borders.invisible.right;
    g->invisible.top = fg.borders.invisible.top;
    g->invisible.bottom = fg.borders.invisible.bottom;
    g->resize.left = MIN(fg.borders.resize.left, g->invisible.left);
    g->resize.right = MIN(fg.borders.resize.right, g->invisible.right);
    g->resize.top = MIN(fg.borders.resize.top, g->invisible.top);
    g->resize.bottom = MIN(fg.borders.resize.bottom, g->invisible.bottom);
    g->width = fg.width;
    g->height = fg.height;
    g->title.x = fg.title_rect.x;
    g->title.y = fg.title_rect.y;
    g->title.width = fg.title_rect.width;
    g->title.height = fg.title_rect.height;
    g->radius[0] = fg.top_left_corner_rounded_radius;
    g->radius[1] = fg.top_right_corner_rounded_radius;
    g->radius[2] = fg.bottom_left_corner_rounded_radius;
    g->radius[3] = fg.bottom_right_corner_rounded_radius;

    /* resize grab sizes for the visible borders, in device pixels */
    g->top_grab = MIN(MAX(4 * scale, fg.borders.visible.top / 6),
                      fg.borders.visible.top);
    g->corner_grab = 20 * scale;

    if (strip_invisible(st)) {
        gint dx = g->invisible.left, dy = g->invisible.top;
        g->width -= g->invisible.left + g->invisible.right;
        g->height -= g->invisible.top + g->invisible.bottom;
        g->title.x -= dx;
        g->title.y -= dy;
        memset(&g->invisible, 0, sizeof(g->invisible));
        memset(&g->resize, 0, sizeof(g->resize));
        g->strip_dx = dx;
        g->strip_dy = dy;
    }

    /* buttons are reported for the most recent calc_geometry call */
    buttons = meta_theme_get_buttons(theme);
    g->n_buttons = 0;
    for (i = 0; buttons && buttons[i] &&
             g->n_buttons < OB_DECOR_NUM_BUTTONS; ++i)
    {
        GdkRectangle r;
        ObDecorButtonType t;

        switch (meta_button_get_type(buttons[i])) {
        case META_BUTTON_TYPE_MENU:     t = OB_DECOR_BUTTON_MENU; break;
        case META_BUTTON_TYPE_MINIMIZE: t = OB_DECOR_BUTTON_MINIMIZE; break;
        case META_BUTTON_TYPE_MAXIMIZE: t = OB_DECOR_BUTTON_MAXIMIZE; break;
        case META_BUTTON_TYPE_CLOSE:    t = OB_DECOR_BUTTON_CLOSE; break;
        default: continue;
        }
        meta_button_get_event_rect(buttons[i], &r);
        if (r.width <= 0 || r.height <= 0) continue;
        g->buttons[g->n_buttons].type = t;
        g->buttons[g->n_buttons].rect.x = r.x - g->strip_dx;
        g->buttons[g->n_buttons].rect.y = r.y - g->strip_dy;
        g->buttons[g->n_buttons].rect.width = r.width;
        g->buttons[g->n_buttons].rect.height = r.height;
        ++g->n_buttons;
    }

    if ((st->flags & OB_DECOR_FLAG_FULLSCREEN) || g->visible.top <= 0 ||
        st->type == OB_DECOR_TYPE_BORDER)
    {
        /* there is no titlebar to hold a title or buttons */
        g->n_buttons = 0;
        memset(&g->title, 0, sizeof(g->title));
    }
}

typedef struct {
    ObDecorButtonStateFunc func;
    gpointer data;
} StateClosure;

static MetaButtonState button_state_cb(MetaButtonType type, GdkRectangle rect,
                                       gpointer user_data)
{
    StateClosure *c = user_data;
    ObDecorButtonType t;

    (void)rect;
    switch (type) {
    case META_BUTTON_TYPE_MENU:     t = OB_DECOR_BUTTON_MENU; break;
    case META_BUTTON_TYPE_MINIMIZE: t = OB_DECOR_BUTTON_MINIMIZE; break;
    case META_BUTTON_TYPE_MAXIMIZE: t = OB_DECOR_BUTTON_MAXIMIZE; break;
    case META_BUTTON_TYPE_CLOSE:    t = OB_DECOR_BUTTON_CLOSE; break;
    default: return META_BUTTON_STATE_NORMAL;
    }
    if (!c->func) return META_BUTTON_STATE_NORMAL;
    switch (c->func(t, c->data)) {
    case OB_DECOR_BUTTON_STATE_PRELIGHT: return META_BUTTON_STATE_PRELIGHT;
    case OB_DECOR_BUTTON_STATE_PRESSED:  return META_BUTTON_STATE_PRESSED;
    default:                             return META_BUTTON_STATE_NORMAL;
    }
}

void decor_draw(cairo_t *cr, const ObDecorState *st,
                gint client_w, gint client_h, const gchar *title,
                ObDecorButtonStateFunc bstate, gpointer data,
                GdkPixbuf *mini_icon)
{
    StateClosure c = { bstate, data };
    gint ph, pb;

    g_return_if_fail(theme != NULL);

    pad_amounts(st, &ph, &pb);
    cairo_save(cr);
    if (strip_invisible(st)) {
        MetaFrameBorders b;
        get_borders(st, &b);
        cairo_translate(cr, -b.invisible.left, -b.invisible.top);
    }
    meta_theme_draw_frame(theme, state_variant(st), cr,
                          frame_type(st->type), frame_flags(st->flags),
                          MAX(1, client_w) + ph * 2,
                          (st->flags & OB_DECOR_FLAG_SHADED) ?
                          0 : MAX(1, client_h) + pb,
                          title ? title : "", button_state_cb, &c,
                          mini_icon ? mini_icon : get_fallback_icon(), NULL);
    cairo_restore(cr);
}

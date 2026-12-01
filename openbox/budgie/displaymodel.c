/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   displaymodel.c for the Openbox Budgie window manager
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

#include "displaymodel.h"

#include <string.h>
#include <math.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

/* mutter refuses UI scales that leave less than this logical size */
#define MIN_LOGICAL_WIDTH 800
#define MIN_LOGICAL_HEIGHT 480

DmState *dm_state_new(void)
{
    DmState *s = g_new0(DmState, 1);
    s->monitors = g_ptr_array_new_with_free_func((GDestroyNotify)dm_monitor_free);
    s->ui_scale = 1;
    return s;
}

void dm_state_free(DmState *s)
{
    if (!s) return;
    g_ptr_array_free(s->monitors, TRUE);
    g_free(s);
}

DmMonitor *dm_monitor_new(const gchar *connector)
{
    DmMonitor *m = g_new0(DmMonitor, 1);
    m->connector = g_strdup(connector);
    m->vendor = g_strdup("unknown");
    m->product = g_strdup("unknown");
    m->serial = g_strdup("unknown");
    m->modes = g_ptr_array_new_with_free_func((GDestroyNotify)dm_mode_free);
    m->transforms = 1 << DM_TRANSFORM_NORMAL;
    return m;
}

void dm_monitor_free(DmMonitor *m)
{
    if (!m) return;
    g_free(m->connector);
    g_free(m->vendor);
    g_free(m->product);
    g_free(m->serial);
    g_free(m->display_name);
    g_ptr_array_free(m->modes, TRUE);
    g_free(m);
}

DmMode *dm_mode_new(gint width, gint height, gdouble refresh,
                    gboolean interlaced, gulong xid)
{
    DmMode *m = g_new0(DmMode, 1);
    m->width = width;
    m->height = height;
    m->refresh = refresh;
    m->interlaced = interlaced;
    m->xid = xid;
    m->id = g_strdup_printf("%dx%d%s@%.3f", width, height,
                            interlaced ? "i" : "", refresh);
    return m;
}

DmMode *dm_mode_copy(const DmMode *m)
{
    DmMode *c = g_memdup2(m, sizeof(*m));
    c->id = g_strdup(m->id);
    return c;
}

void dm_mode_free(DmMode *m)
{
    if (!m) return;
    g_free(m->id);
    g_free(m);
}

DmMonitor *dm_state_find(DmState *s, const gchar *connector)
{
    guint i;
    for (i = 0; i < s->monitors->len; ++i) {
        DmMonitor *m = g_ptr_array_index(s->monitors, i);
        if (!g_strcmp0(m->connector, connector)) return m;
    }
    return NULL;
}

DmMode *dm_monitor_find_mode(DmMonitor *m, const gchar *id)
{
    guint i;
    for (i = 0; i < m->modes->len; ++i) {
        DmMode *mode = g_ptr_array_index(m->modes, i);
        if (!g_strcmp0(mode->id, id)) return mode;
    }
    return NULL;
}

GArray *dm_supported_scales(const DmMode *mode)
{
    GArray *a = g_array_new(FALSE, FALSE, sizeof(gdouble));
    gdouble s;

    for (s = 1.0; s <= 2.0; s += 1.0) {
        if (s > 1.0 && (mode->width / s < MIN_LOGICAL_WIDTH ||
                        mode->height / s < MIN_LOGICAL_HEIGHT))
            continue;
        g_array_append_val(a, s);
    }
    return a;
}

static gboolean transform_swaps(DmTransform t)
{
    return t == DM_TRANSFORM_90 || t == DM_TRANSFORM_270 ||
        t == DM_TRANSFORM_FLIPPED_90 || t == DM_TRANSFORM_FLIPPED_270;
}

void dm_output_config_size(const DmOutputConfig *o, gint *w, gint *h)
{
    if (transform_swaps(o->transform)) {
        *w = o->mode->height;
        *h = o->mode->width;
    } else {
        *w = o->mode->width;
        *h = o->mode->height;
    }
}

static GVariant *monitor_spec(DmMonitor *m)
{
    return g_variant_new("(ssss)", m->connector, m->vendor, m->product,
                         m->serial);
}

GVariant *dm_state_to_variant(DmState *s, guint serial)
{
    GVariantBuilder monitors, logical, props;
    guint i, j;

    g_variant_builder_init(&monitors,
                           G_VARIANT_TYPE("a((ssss)a(siiddada{sv})a{sv})"));
    for (i = 0; i < s->monitors->len; ++i) {
        DmMonitor *m = g_ptr_array_index(s->monitors, i);
        GVariantBuilder modes, mprops;

        g_variant_builder_init(&modes, G_VARIANT_TYPE("a(siiddada{sv})"));
        for (j = 0; j < m->modes->len; ++j) {
            DmMode *mode = g_ptr_array_index(m->modes, j);
            GVariantBuilder scales, modeprops;
            GArray *sc = dm_supported_scales(mode);
            guint k;

            g_variant_builder_init(&scales, G_VARIANT_TYPE("ad"));
            for (k = 0; k < sc->len; ++k)
                g_variant_builder_add(&scales, "d",
                                      g_array_index(sc, gdouble, k));
            g_array_free(sc, TRUE);

            g_variant_builder_init(&modeprops, G_VARIANT_TYPE("a{sv}"));
            if (mode == m->current)
                g_variant_builder_add(&modeprops, "{sv}", "is-current",
                                      g_variant_new_boolean(TRUE));
            if (mode->preferred)
                g_variant_builder_add(&modeprops, "{sv}", "is-preferred",
                                      g_variant_new_boolean(TRUE));
            if (mode->interlaced)
                g_variant_builder_add(&modeprops, "{sv}", "is-interlaced",
                                      g_variant_new_boolean(TRUE));

            g_variant_builder_add(&modes, "(siidd@ad@a{sv})", mode->id,
                                  mode->width, mode->height, mode->refresh,
                                  1.0, g_variant_builder_end(&scales),
                                  g_variant_builder_end(&modeprops));
        }

        g_variant_builder_init(&mprops, G_VARIANT_TYPE("a{sv}"));
        if (m->width_mm > 0 && m->height_mm > 0) {
            g_variant_builder_add(&mprops, "{sv}", "width-mm",
                                  g_variant_new_int32(m->width_mm));
            g_variant_builder_add(&mprops, "{sv}", "height-mm",
                                  g_variant_new_int32(m->height_mm));
        }
        g_variant_builder_add(&mprops, "{sv}", "is-builtin",
                              g_variant_new_boolean(m->builtin));
        g_variant_builder_add(&mprops, "{sv}", "display-name",
                              g_variant_new_string(m->display_name ?
                                                   m->display_name :
                                                   m->connector));

        g_variant_builder_add(&monitors, "(@(ssss)@a(siiddada{sv})@a{sv})",
                              monitor_spec(m), g_variant_builder_end(&modes),
                              g_variant_builder_end(&mprops));
    }

    /* every enabled output is a logical monitor, except mirrored outputs
       which share one */
    g_variant_builder_init(&logical, G_VARIANT_TYPE("a(iiduba(ssss)a{sv})"));
    {
        gboolean *done = g_new0(gboolean, s->monitors->len + 1);

        for (i = 0; i < s->monitors->len; ++i) {
            DmMonitor *m = g_ptr_array_index(s->monitors, i);
            GVariantBuilder specs;
            gboolean primary = m->primary;

            if (!m->current || done[i]) continue;
            g_variant_builder_init(&specs, G_VARIANT_TYPE("a(ssss)"));
            g_variant_builder_add_value(&specs, monitor_spec(m));
            for (j = i + 1; j < s->monitors->len; ++j) {
                DmMonitor *o = g_ptr_array_index(s->monitors, j);
                if (o->current && !done[j] && o->x == m->x && o->y == m->y &&
                    o->current->width == m->current->width &&
                    o->current->height == m->current->height &&
                    o->transform == m->transform)
                {
                    g_variant_builder_add_value(&specs, monitor_spec(o));
                    primary |= o->primary;
                    done[j] = TRUE;
                }
            }
            g_variant_builder_add(&logical, "(iidub@a(ssss)@a{sv})",
                                  m->x, m->y, (gdouble)s->ui_scale,
                                  (guint32)m->transform, primary,
                                  g_variant_builder_end(&specs),
                                  g_variant_new_array(G_VARIANT_TYPE("{sv}"),
                                                      NULL, 0));
        }
        g_free(done);
    }

    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&props, "{sv}", "layout-mode",
                          g_variant_new_uint32(DM_LAYOUT_MODE_PHYSICAL));
    g_variant_builder_add(&props, "{sv}", "supports-changing-layout-mode",
                          g_variant_new_boolean(FALSE));
    g_variant_builder_add(&props, "{sv}", "global-scale-required",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&props, "{sv}", "supports-mirroring",
                          g_variant_new_boolean(TRUE));
    g_variant_builder_add(&props, "{sv}", "legacy-ui-scaling-factor",
                          g_variant_new_int32(s->ui_scale));
    g_variant_builder_add(&props, "{sv}", "renderer",
                          g_variant_new_string("xrandr"));
    if (s->max_width > 0 && s->max_height > 0)
        g_variant_builder_add(&props, "{sv}", "max-screen-size",
                              g_variant_new("(ii)", s->max_width,
                                            s->max_height));

    return g_variant_new("(u@a((ssss)a(siiddada{sv})a{sv})"
                         "@a(iiduba(ssss)a{sv})@a{sv})",
                         serial, g_variant_builder_end(&monitors),
                         g_variant_builder_end(&logical),
                         g_variant_builder_end(&props));
}

void dm_config_free(DmConfig *c)
{
    guint i;

    if (!c) return;
    for (i = 0; i < c->outputs->len; ++i) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, i);
        g_free(o->connector);
        dm_mode_free(o->mode);
        g_free(o);
    }
    g_ptr_array_free(c->outputs, TRUE);
    g_free(c);
}

static DmConfig *config_new(void)
{
    DmConfig *c = g_new0(DmConfig, 1);
    c->outputs = g_ptr_array_new();
    c->scale = 1;
    return c;
}

void dm_config_screen_size(const DmConfig *c, gint *w, gint *h)
{
    guint i;

    *w = *h = 0;
    for (i = 0; i < c->outputs->len; ++i) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, i);
        gint ow, oh;
        dm_output_config_size(o, &ow, &oh);
        *w = MAX(*w, o->x + ow);
        *h = MAX(*h, o->y + oh);
    }
}

static gboolean rects_overlap(gint ax, gint ay, gint aw, gint ah,
                              gint bx, gint by, gint bw, gint bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static gboolean rects_touch(gint ax, gint ay, gint aw, gint ah,
                            gint bx, gint by, gint bw, gint bh)
{
    /* sharing (part of) an edge */
    gboolean vert = (ax + aw == bx || bx + bw == ax) &&
        ay < by + bh && by < ay + ah;
    gboolean horz = (ay + ah == by || by + bh == ay) &&
        ax < bx + bw && bx < ax + aw;
    return vert || horz;
}

typedef struct {
    gint x, y, w, h;
} LRect;

static gboolean validate(DmState *s, DmConfig *c, GPtrArray *logical,
                         GError **error)
{
    guint i, j;
    gint sw, sh, nprimary = 0;
    gint minx = G_MAXINT, miny = G_MAXINT;

    if (c->outputs->len == 0) {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                    "At least one monitor must be enabled");
        return FALSE;
    }

    for (i = 0; i < c->outputs->len; ++i) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, i);
        if (o->primary) ++nprimary;
        minx = MIN(minx, o->x);
        miny = MIN(miny, o->y);
    }
    if (nprimary == 0) {
        /* like mutter, fall back to the first output */
        ((DmOutputConfig*)g_ptr_array_index(c->outputs, 0))->primary = TRUE;
    }
    if (minx != 0 || miny != 0) {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                    "The layout must start at 0,0 (got %d,%d)", minx, miny);
        return FALSE;
    }

    dm_config_screen_size(c, &sw, &sh);
    if ((s->max_width > 0 && sw > s->max_width) ||
        (s->max_height > 0 && sh > s->max_height))
    {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                    "The configuration needs a %dx%d screen, the maximum "
                    "is %dx%d", sw, sh, s->max_width, s->max_height);
        return FALSE;
    }

    if (logical) {
        /* logical monitors may not overlap and must all be connected */
        for (i = 0; i < logical->len; ++i) {
            LRect *a = g_ptr_array_index(logical, i);
            for (j = i + 1; j < logical->len; ++j) {
                LRect *b = g_ptr_array_index(logical, j);
                if (rects_overlap(a->x, a->y, a->w, a->h,
                                  b->x, b->y, b->w, b->h))
                {
                    g_set_error(error, G_DBUS_ERROR,
                                G_DBUS_ERROR_INVALID_ARGS,
                                "Logical monitors overlap");
                    return FALSE;
                }
            }
        }
        if (logical->len > 1) {
            gboolean *reached = g_new0(gboolean, logical->len);
            gboolean grew = TRUE;
            reached[0] = TRUE;
            while (grew) {
                grew = FALSE;
                for (i = 0; i < logical->len; ++i) {
                    LRect *a = g_ptr_array_index(logical, i);
                    if (!reached[i]) continue;
                    for (j = 0; j < logical->len; ++j) {
                        LRect *b = g_ptr_array_index(logical, j);
                        if (!reached[j] &&
                            rects_touch(a->x, a->y, a->w, a->h,
                                        b->x, b->y, b->w, b->h))
                            reached[j] = grew = TRUE;
                    }
                }
            }
            for (i = 0; i < logical->len; ++i)
                if (!reached[i]) {
                    g_free(reached);
                    g_set_error(error, G_DBUS_ERROR,
                                G_DBUS_ERROR_INVALID_ARGS,
                                "Logical monitors are not adjacent");
                    return FALSE;
                }
            g_free(reached);
        }
    }
    return TRUE;
}

DmConfig *dm_config_from_variant(DmState *s, GVariant *lms, GError **error)
{
    DmConfig *c;
    GPtrArray *logical;
    GVariantIter iter;
    gint x, y;
    gdouble scale;
    guint32 transform;
    gboolean primary;
    GVariant *monitors;
    gboolean have_scale = FALSE;

    if (!g_variant_is_of_type(lms, G_VARIANT_TYPE("a(iiduba(ssa{sv}))"))) {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                    "Invalid logical monitors argument");
        return NULL;
    }

    c = config_new();
    logical = g_ptr_array_new_with_free_func(g_free);

    g_variant_iter_init(&iter, lms);
    while (g_variant_iter_next(&iter, "(iidub@a(ssa{sv}))", &x, &y,
                               &scale, &transform, &primary, &monitors))
    {
        GVariantIter miter;
        const gchar *connector, *mode_id;
        GVariant *mprops;
        gint lw = -1, lh = -1;
        gint iscale = (gint)lround(scale);
        LRect *lr;

        if (fabs(scale - iscale) > 0.001 || iscale < 1 || iscale > 2) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                        "Scale %.2f is not supported (only 1 and 2)", scale);
            goto fail_iter;
        }
        if (have_scale && iscale != c->scale) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                        "All logical monitors must have the same scale");
            goto fail_iter;
        }
        c->scale = iscale;
        have_scale = TRUE;

        if (transform > DM_TRANSFORM_FLIPPED_270) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                        "Invalid transform %u", transform);
            goto fail_iter;
        }
        if (g_variant_n_children(monitors) == 0) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                        "Logical monitor without monitors");
            goto fail_iter;
        }

        g_variant_iter_init(&miter, monitors);
        while (g_variant_iter_next(&miter, "(&s&s@a{sv})", &connector,
                                   &mode_id, &mprops))
        {
            DmMonitor *m = dm_state_find(s, connector);
            DmMode *mode;
            DmOutputConfig *o;
            gboolean underscan = FALSE;
            guint k;

            if (g_variant_lookup(mprops, "underscanning", "b", &underscan) &&
                underscan)
            {
                g_variant_unref(mprops);
                g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                            "Underscanning is not supported");
                goto fail_iter;
            }
            g_variant_unref(mprops);

            if (!m) {
                g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                            "Invalid connector '%s'", connector);
                goto fail_iter;
            }
            for (k = 0; k < c->outputs->len; ++k)
                if (!g_strcmp0(((DmOutputConfig*)
                                g_ptr_array_index(c->outputs, k))->connector,
                               connector))
                {
                    g_set_error(error, G_DBUS_ERROR,
                                G_DBUS_ERROR_INVALID_ARGS,
                                "Monitor '%s' is used twice", connector);
                    goto fail_iter;
                }
            if (!(mode = dm_monitor_find_mode(m, mode_id))) {
                g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                            "Invalid mode '%s' for monitor '%s'", mode_id,
                            connector);
                goto fail_iter;
            }
            if (!(m->transforms & (1u << transform))) {
                g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                            "Monitor '%s' does not support transform %u",
                            connector, transform);
                goto fail_iter;
            }
            {
                GArray *sc = dm_supported_scales(mode);
                gboolean ok = FALSE;
                for (k = 0; k < sc->len; ++k)
                    if (fabs(g_array_index(sc, gdouble, k) - iscale) < 0.001)
                        ok = TRUE;
                g_array_free(sc, TRUE);
                if (!ok) {
                    g_set_error(error, G_DBUS_ERROR,
                                G_DBUS_ERROR_INVALID_ARGS,
                                "Scale %d is not supported by mode '%s'",
                                iscale, mode_id);
                    goto fail_iter;
                }
            }

            o = g_new0(DmOutputConfig, 1);
            o->connector = g_strdup(connector);
            o->mode = dm_mode_copy(mode);
            o->x = x;
            o->y = y;
            o->transform = transform;
            o->primary = primary;
            g_ptr_array_add(c->outputs, o);

            /* mirrored monitors must show the same area */
            {
                gint ow, oh;
                dm_output_config_size(o, &ow, &oh);
                if (lw < 0) {
                    lw = ow;
                    lh = oh;
                } else if (lw != ow || lh != oh) {
                    g_set_error(error, G_DBUS_ERROR,
                                G_DBUS_ERROR_INVALID_ARGS,
                                "Mirrored monitors need modes of the same "
                                "size");
                    goto fail_iter;
                }
            }
        }
        g_variant_unref(monitors);
        monitors = NULL;

        lr = g_new(LRect, 1);
        lr->x = x;
        lr->y = y;
        lr->w = lw;
        lr->h = lh;
        g_ptr_array_add(logical, lr);
        continue;

    fail_iter:
        if (monitors) g_variant_unref(monitors);
        g_ptr_array_free(logical, TRUE);
        dm_config_free(c);
        return NULL;
    }

    if (!validate(s, c, logical, error)) {
        g_ptr_array_free(logical, TRUE);
        dm_config_free(c);
        return NULL;
    }
    g_ptr_array_free(logical, TRUE);
    return c;
}

DmConfig *dm_config_from_state(DmState *s)
{
    DmConfig *c = config_new();
    guint i;

    c->scale = s->ui_scale;
    for (i = 0; i < s->monitors->len; ++i) {
        DmMonitor *m = g_ptr_array_index(s->monitors, i);
        DmOutputConfig *o;

        if (!m->current) continue;
        o = g_new0(DmOutputConfig, 1);
        o->connector = g_strdup(m->connector);
        o->mode = dm_mode_copy(m->current);
        o->x = m->x;
        o->y = m->y;
        o->transform = m->transform;
        o->primary = m->primary;
        g_ptr_array_add(c->outputs, o);
    }
    return c;
}

static DmOutputConfig *find_output(const DmConfig *c, const gchar *connector)
{
    guint i;
    for (i = 0; i < c->outputs->len; ++i) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, i);
        if (!g_strcmp0(o->connector, connector)) return o;
    }
    return NULL;
}

gboolean dm_config_equal(const DmConfig *a, const DmConfig *b)
{
    guint i;

    if (a->scale != b->scale || a->outputs->len != b->outputs->len)
        return FALSE;
    for (i = 0; i < a->outputs->len; ++i) {
        DmOutputConfig *x = g_ptr_array_index(a->outputs, i);
        DmOutputConfig *y = find_output(b, x->connector);
        if (!y || g_strcmp0(x->mode->id, y->mode->id) || x->x != y->x ||
            x->y != y->y ||
            x->transform != y->transform || !x->primary != !y->primary)
            return FALSE;
    }
    return TRUE;
}

static gint cmp_str(gconstpointer a, gconstpointer b)
{
    return g_strcmp0(*(const gchar**)a, *(const gchar**)b);
}

gchar *dm_state_monitors_key(DmState *s)
{
    GPtrArray *parts = g_ptr_array_new_with_free_func(g_free);
    gchar *key;
    guint i;

    for (i = 0; i < s->monitors->len; ++i) {
        DmMonitor *m = g_ptr_array_index(s->monitors, i);
        g_ptr_array_add(parts, g_strdup_printf("%s:%s:%s:%s", m->connector,
                                               m->vendor, m->product,
                                               m->serial));
    }
    g_ptr_array_sort(parts, cmp_str);
    g_ptr_array_add(parts, NULL);
    key = g_strjoinv("|", (gchar**)parts->pdata);
    g_ptr_array_free(parts, TRUE);
    return key;
}

void dm_config_save(GKeyFile *kf, DmState *s, const DmConfig *c)
{
    gchar *group = dm_state_monitors_key(s);
    guint i;

    g_key_file_remove_group(kf, group, NULL);
    g_key_file_set_integer(kf, group, "scale", c->scale);
    for (i = 0; i < c->outputs->len; ++i) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, i);
        gchar *val = g_strdup_printf("%s;%d;%d;%d;%d", o->mode->id, o->x,
                                     o->y, (gint)o->transform,
                                     o->primary ? 1 : 0);
        g_key_file_set_string(kf, group, o->connector, val);
        g_free(val);
    }
    g_free(group);
}

DmConfig *dm_config_load(GKeyFile *kf, DmState *s)
{
    gchar *group = dm_state_monitors_key(s);
    DmConfig *c;
    gchar **keys;
    guint i;
    GError *e = NULL;

    if (!g_key_file_has_group(kf, group)) {
        g_free(group);
        return NULL;
    }
    c = config_new();
    c->scale = g_key_file_get_integer(kf, group, "scale", NULL);
    if (c->scale < 1 || c->scale > 2) c->scale = 1;

    keys = g_key_file_get_keys(kf, group, NULL, NULL);
    for (i = 0; keys && keys[i]; ++i) {
        gchar *val, **f;
        DmMonitor *m;
        DmMode *mode;
        DmOutputConfig *o;

        if (!strcmp(keys[i], "scale")) continue;
        if (!(m = dm_state_find(s, keys[i]))) goto bad;
        val = g_key_file_get_string(kf, group, keys[i], NULL);
        f = g_strsplit(val ? val : "", ";", -1);
        g_free(val);
        if (g_strv_length(f) != 5 ||
            !(mode = dm_monitor_find_mode(m, f[0])) ||
            atoi(f[3]) < 0 || atoi(f[3]) > DM_TRANSFORM_FLIPPED_270 ||
            !(m->transforms & (1u << atoi(f[3]))))
        {
            g_strfreev(f);
            goto bad;
        }
        o = g_new0(DmOutputConfig, 1);
        o->connector = g_strdup(keys[i]);
        o->mode = dm_mode_copy(mode);
        o->x = atoi(f[1]);
        o->y = atoi(f[2]);
        o->transform = atoi(f[3]);
        o->primary = atoi(f[4]) != 0;
        g_ptr_array_add(c->outputs, o);
        g_strfreev(f);
    }
    g_strfreev(keys);
    g_free(group);
    if (!validate(s, c, NULL, &e)) {
        g_message("Ignoring stored display configuration: %s", e->message);
        g_clear_error(&e);
        dm_config_free(c);
        return NULL;
    }
    return c;

bad:
    g_strfreev(keys);
    g_free(group);
    dm_config_free(c);
    return NULL;
}

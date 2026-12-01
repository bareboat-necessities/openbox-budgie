/* Unit tests for the org.gnome.Mutter.DisplayConfig model: state
   serialization (as budgie-control-center parses it) and validation of
   ApplyMonitorsConfig requests. */
/* Release builds define G_DISABLE_ASSERT (m4/openbox.m4), which would make
   the GLib test macros no-ops; the tests always need them. */
#undef G_DISABLE_ASSERT
#undef NDEBUG

#include "openbox/budgie/displaymodel.h"
#include <glib.h>
#include <string.h>

static DmState *make_state(void)
{
    DmState *s = dm_state_new();
    DmMonitor *a, *b;
    DmMode *m;

    s->max_width = 8192;
    s->max_height = 8192;

    a = dm_monitor_new("eDP-1");
    a->builtin = TRUE;
    a->transforms = 0xff;
    m = dm_mode_new(1920, 1080, 60.0, FALSE, 1);
    m->preferred = TRUE;
    g_ptr_array_add(a->modes, m);
    g_ptr_array_add(a->modes, dm_mode_new(1280, 720, 60.0, FALSE, 2));
    a->current = m;
    a->primary = TRUE;
    g_ptr_array_add(s->monitors, a);

    b = dm_monitor_new("HDMI-1");
    b->transforms = 1 << DM_TRANSFORM_NORMAL;
    m = dm_mode_new(1280, 720, 60.0, FALSE, 3);
    g_ptr_array_add(b->modes, m);
    g_ptr_array_add(b->modes, dm_mode_new(1024, 768, 60.0, FALSE, 4));
    b->current = m;
    b->x = 1920;
    g_ptr_array_add(s->monitors, b);
    return s;
}

static GVariant *lm(gint x, gint y, gdouble scale, guint transform,
                    gboolean primary, const gchar *conn, const gchar *mode)
{
    GVariantBuilder mons;
    g_variant_builder_init(&mons, G_VARIANT_TYPE("a(ssa{sv})"));
    g_variant_builder_add(&mons, "(ss@a{sv})", conn, mode,
                          g_variant_new_array(G_VARIANT_TYPE("{sv}"), NULL, 0));
    return g_variant_new("(iidub@a(ssa{sv}))", x, y, scale, transform,
                         primary, g_variant_builder_end(&mons));
}

static GVariant *with_props(GVariant *lmv)
{
    /* add the empty a{sv} the real signature carries */
    gint x, y; gdouble s; guint t; gboolean p; GVariant *mons;
    g_variant_ref_sink(lmv);
    g_variant_get(lmv, "(iidub@a(ssa{sv}))", &x, &y, &s, &t, &p, &mons);
    g_variant_unref(lmv);
    {
        GVariant *r = g_variant_new("(iidub@a(ssa{sv})@a{sv})", x, y, s, t,
                                    p, mons,
                                    g_variant_new_array(G_VARIANT_TYPE("{sv}"),
                                                        NULL, 0));
        g_variant_unref(mons);
        return r;
    }
}

static GVariant *lms(GVariant *first, ...)
{
    GVariantBuilder b;
    va_list ap;
    GVariant *v;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiduba(ssa{sv}))"));
    va_start(ap, first);
    for (v = first; v; v = va_arg(ap, GVariant*)) {
        /* drop the trailing props for the method argument type */
        gint x, y; gdouble s; guint t; gboolean p; GVariant *mons, *props;
        g_variant_ref_sink(v);
        g_variant_get(v, "(iidub@a(ssa{sv})@a{sv})", &x, &y, &s, &t, &p,
                      &mons, &props);
        g_variant_builder_add(&b, "(iidub@a(ssa{sv}))", x, y, s, t, p, mons);
        g_variant_unref(mons);
        g_variant_unref(props);
        g_variant_unref(v);
    }
    va_end(ap);
    return g_variant_ref_sink(g_variant_builder_end(&b));
}

static void test_state_variant(void)
{
    DmState *s = make_state();
    GVariant *v = g_variant_ref_sink(dm_state_to_variant(s, 7));
    guint serial;
    GVariant *monitors, *logical, *props;
    guint32 layout;
    const gchar *renderer;
    gboolean global;

    g_assert_cmpstr(g_variant_get_type_string(v), ==,
                    "(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})");
    g_variant_get(v, "(u@a((ssss)a(siiddada{sv})a{sv})@a(iiduba(ssss)a{sv})@a{sv})",
                  &serial, &monitors, &logical, &props);
    g_assert_cmpuint(serial, ==, 7);
    g_assert_cmpuint(g_variant_n_children(monitors), ==, 2);
    g_assert_cmpuint(g_variant_n_children(logical), ==, 2);
    g_assert_true(g_variant_lookup(props, "layout-mode", "u", &layout));
    g_assert_cmpuint(layout, ==, DM_LAYOUT_MODE_PHYSICAL);
    g_assert_true(g_variant_lookup(props, "renderer", "&s", &renderer));
    g_assert_cmpstr(renderer, ==, "xrandr");
    g_assert_true(g_variant_lookup(props, "global-scale-required", "b", &global));
    g_assert_true(global);

    /* the 1920x1080 mode offers scale 2, the 1024x768 one only 1 */
    {
        GVariant *mon0 = g_variant_get_child_value(monitors, 0);
        GVariant *modes = g_variant_get_child_value(mon0, 1);
        GVariant *mode0 = g_variant_get_child_value(modes, 0);
        GVariant *scales = g_variant_get_child_value(mode0, 5);
        GVariant *mprops = g_variant_get_child_value(mode0, 6);
        gboolean cur = FALSE;
        g_assert_cmpuint(g_variant_n_children(scales), ==, 2);
        g_assert_true(g_variant_lookup(mprops, "is-current", "b", &cur));
        g_assert_true(cur);
        g_variant_unref(mprops); g_variant_unref(scales);
        g_variant_unref(mode0); g_variant_unref(modes); g_variant_unref(mon0);
    }

    g_variant_unref(monitors); g_variant_unref(logical); g_variant_unref(props);
    g_variant_unref(v);
    dm_state_free(s);
}

static void test_apply_valid(void)
{
    DmState *s = make_state();
    GError *e = NULL;
    GVariant *arg = lms(with_props(lm(0, 0, 1.0, 0, TRUE, "eDP-1", "1280x720@60.000")),
                        with_props(lm(1280, 0, 1.0, 0, FALSE, "HDMI-1", "1024x768@60.000")),
                        NULL);
    DmConfig *c = dm_config_from_variant(s, arg, &e);
    gint w, h;

    g_assert_no_error(e);
    g_assert_nonnull(c);
    g_assert_cmpuint(c->outputs->len, ==, 2);
    dm_config_screen_size(c, &w, &h);
    g_assert_cmpint(w, ==, 2304);
    g_assert_cmpint(h, ==, 768);
    dm_config_free(c);
    g_variant_unref(arg);

    /* disabling the second monitor and rotating the first */
    arg = lms(with_props(lm(0, 0, 1.0, 1, TRUE, "eDP-1", "1920x1080@60.000")), NULL);
    c = dm_config_from_variant(s, arg, &e);
    g_assert_no_error(e);
    dm_config_screen_size(c, &w, &h);
    g_assert_cmpint(w, ==, 1080);
    g_assert_cmpint(h, ==, 1920);
    dm_config_free(c);
    g_variant_unref(arg);
    dm_state_free(s);
}

static void expect_invalid(DmState *s, GVariant *arg, const gchar *fragment)
{
    GError *e = NULL;
    DmConfig *c = dm_config_from_variant(s, arg, &e);
    g_assert_null(c);
    g_assert_error(e, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS);
    if (!strstr(e->message, fragment))
        g_error("expected '%s' in '%s'", fragment, e->message);
    g_error_free(e);
    g_variant_unref(arg);
}

static void test_apply_invalid(void)
{
    DmState *s = make_state();

    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 0, TRUE, "DP-9", "1280x720@60.000")), NULL),
                   "Invalid connector");
    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 0, TRUE, "eDP-1", "640x480@60.000")), NULL),
                   "Invalid mode");
    expect_invalid(s, lms(with_props(lm(0, 0, 1.5, 0, TRUE, "eDP-1", "1920x1080@60.000")), NULL),
                   "not supported");
    expect_invalid(s, lms(with_props(lm(0, 0, 2.0, 0, TRUE, "HDMI-1", "1024x768@60.000")), NULL),
                   "not supported by mode");
    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 1, TRUE, "HDMI-1", "1280x720@60.000")), NULL),
                   "does not support transform");
    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 0, TRUE, "eDP-1", "1920x1080@60.000")),
                          with_props(lm(100, 0, 1.0, 0, FALSE, "HDMI-1", "1280x720@60.000")), NULL),
                   "overlap");
    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 0, TRUE, "eDP-1", "1920x1080@60.000")),
                          with_props(lm(3000, 0, 1.0, 0, FALSE, "HDMI-1", "1280x720@60.000")), NULL),
                   "adjacent");
    expect_invalid(s, lms(with_props(lm(10, 0, 1.0, 0, TRUE, "eDP-1", "1920x1080@60.000")), NULL),
                   "0,0");
    s->max_width = 2000;
    expect_invalid(s, lms(with_props(lm(0, 0, 1.0, 0, TRUE, "eDP-1", "1920x1080@60.000")),
                          with_props(lm(1920, 0, 1.0, 0, FALSE, "HDMI-1", "1280x720@60.000")), NULL),
                   "maximum");
    dm_state_free(s);
}

static void test_mirror(void)
{
    DmState *s = make_state();
    GError *e = NULL;
    GVariantBuilder mons;
    GVariantBuilder b;
    GVariant *arg;
    DmConfig *c;

    g_variant_builder_init(&mons, G_VARIANT_TYPE("a(ssa{sv})"));
    g_variant_builder_add(&mons, "(ss@a{sv})", "eDP-1", "1280x720@60.000",
                          g_variant_new_array(G_VARIANT_TYPE("{sv}"), NULL, 0));
    g_variant_builder_add(&mons, "(ss@a{sv})", "HDMI-1", "1280x720@60.000",
                          g_variant_new_array(G_VARIANT_TYPE("{sv}"), NULL, 0));
    g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiduba(ssa{sv}))"));
    g_variant_builder_add(&b, "(iidub@a(ssa{sv}))", 0, 0, 1.0, 0, TRUE,
                          g_variant_builder_end(&mons));
    arg = g_variant_ref_sink(g_variant_builder_end(&b));
    c = dm_config_from_variant(s, arg, &e);
    g_assert_no_error(e);
    g_assert_cmpuint(c->outputs->len, ==, 2);
    dm_config_free(c);
    g_variant_unref(arg);
    dm_state_free(s);
}

static void test_persistence(void)
{
    DmState *s = make_state();
    GKeyFile *kf = g_key_file_new();
    DmConfig *cur = dm_config_from_state(s), *loaded;

    dm_config_save(kf, s, cur);
    loaded = dm_config_load(kf, s);
    g_assert_nonnull(loaded);
    g_assert_true(dm_config_equal(cur, loaded));
    dm_config_free(loaded);

    /* a different monitor set has no stored configuration */
    g_ptr_array_remove_index(s->monitors, 1);
    g_assert_null(dm_config_load(kf, s));

    dm_config_free(cur);
    g_key_file_free(kf);
    dm_state_free(s);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/displayconfig/state-variant", test_state_variant);
    g_test_add_func("/displayconfig/apply-valid", test_apply_valid);
    g_test_add_func("/displayconfig/apply-invalid", test_apply_invalid);
    g_test_add_func("/displayconfig/mirror", test_mirror);
    g_test_add_func("/displayconfig/persistence", test_persistence);
    return g_test_run();
}

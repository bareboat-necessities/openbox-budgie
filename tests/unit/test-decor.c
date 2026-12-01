/* Tests of the GTK/libmetacity decoration backend and of geometry-driven
   hit testing.  Needs an X display for GTK (run under xvfb-run); skips
   with status 77 without one. */
/* Release builds define G_DISABLE_ASSERT (m4/openbox.m4), which would make
   the GLib test macros no-ops; the tests always need them. */
#undef G_DISABLE_ASSERT
#undef NDEBUG

#include "openbox/decor.h"
#include <gtk/gtk.h>
#include <string.h>

#define ALLOW (OB_DECOR_FLAG_ALLOWS_MENU | OB_DECOR_FLAG_ALLOWS_MINIMIZE | \
               OB_DECOR_FLAG_ALLOWS_MAXIMIZE | OB_DECOR_FLAG_ALLOWS_CLOSE | \
               OB_DECOR_FLAG_ALLOWS_HRESIZE | OB_DECOR_FLAG_ALLOWS_VRESIZE | \
               OB_DECOR_FLAG_ALLOWS_MOVE)

static ObDecorSettings base_settings(void)
{
    ObDecorSettings s;
    memset(&s, 0, sizeof(s));
    s.gtk_theme = "Adwaita";
    s.button_layout = "menu:minimize,maximize,close";
    s.scale = 1;
    s.dpi = 96;
    return s;
}

static void check_invariants(const ObDecorGeometry *g, gint cw, gint ch,
                             gboolean shaded)
{
    ObDecorRect c, v;
    gint i;

    decor_client_rect(g, &c);
    decor_visible_rect(g, &v);
    g_assert_cmpint(g->width, ==, g->invisible.left + g->visible.left + cw +
                    g->visible.right + g->invisible.right);
    if (!shaded) {
        g_assert_cmpint(c.width, ==, cw);
        g_assert_cmpint(c.height, ==, ch);
    }
    g_assert_cmpint(g->resize.left, <=, g->invisible.left);
    g_assert_cmpint(g->resize.top, <=, g->invisible.top);
    /* buttons lie inside the visible titlebar */
    for (i = 0; i < g->n_buttons; ++i) {
        const ObDecorRect *r = &g->buttons[i].rect;
        g_assert_cmpint(r->x, >=, v.x);
        g_assert_cmpint(r->x + r->width, <=, v.x + v.width);
        g_assert_cmpint(r->y, >=, v.y);
        g_assert_cmpint(r->y + r->height, <=, v.y + g->visible.top);
    }
}

static ObDecorHit button_hit(ObDecorButtonType t)
{
    switch (t) {
    case OB_DECOR_BUTTON_MENU: return OB_DECOR_HIT_MENU;
    case OB_DECOR_BUTTON_MINIMIZE: return OB_DECOR_HIT_MINIMIZE;
    case OB_DECOR_BUTTON_MAXIMIZE: return OB_DECOR_HIT_MAXIMIZE;
    default: return OB_DECOR_HIT_CLOSE;
    }
}

static void test_noncomposited(void)
{
    ObDecorState st = { OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | ALLOW,
                        NULL, 0 };
    ObDecorGeometry g;
    ObDecorRect c, v;
    gint i;

    decor_measure(&st, 640, 480, &g);
    check_invariants(&g, 640, 480, FALSE);
    /* no compositor: no invisible borders */
    g_assert_cmpint(g.invisible.left + g.invisible.top + g.invisible.right +
                    g.invisible.bottom, ==, 0);
    g_assert_cmpint(g.visible.top, >, 16);
    g_assert_cmpint(g.n_buttons, ==, 4);

    /* the same geometry drives input: every button centre hits it */
    for (i = 0; i < g.n_buttons; ++i) {
        ObDecorRect *r = &g.buttons[i].rect;
        g_assert_cmpint(decor_hit_test(&g, &st, r->x + r->width / 2,
                                       r->y + r->height / 2), ==,
                        button_hit(g.buttons[i].type));
    }
    decor_client_rect(&g, &c);
    decor_visible_rect(&g, &v);
    g_assert_cmpint(decor_hit_test(&g, &st, c.x + 10, c.y + 10), ==,
                    OB_DECOR_HIT_CLIENT);
    g_assert_cmpint(decor_hit_test(&g, &st, g.title.x + g.title.width / 2,
                                   g.title.y + g.title.height / 2), ==,
                    OB_DECOR_HIT_TITLEBAR);
    /* corners and edges of the visible border resize */
    g_assert_cmpint(decor_hit_test(&g, &st, v.x, v.y + v.height - 1), ==,
                    OB_DECOR_HIT_BLCORNER);
    g_assert_cmpint(decor_hit_test(&g, &st, v.x + v.width - 1,
                                   v.y + v.height - 1), ==,
                    OB_DECOR_HIT_BRCORNER);
    g_assert_cmpint(decor_hit_test(&g, &st, v.x, v.y + v.height / 2), ==,
                    OB_DECOR_HIT_LEFT);
    g_assert_cmpint(decor_hit_test(&g, &st, v.x + v.width / 2,
                                   v.y + v.height - 1), ==,
                    OB_DECOR_HIT_BOTTOM);
    g_assert_cmpint(decor_hit_test(&g, &st, v.x + v.width / 2, v.y), ==,
                    OB_DECOR_HIT_TOP);

    /* a non-resizable window does not resize from its border */
    st.flags &= ~(OB_DECOR_FLAG_ALLOWS_HRESIZE | OB_DECOR_FLAG_ALLOWS_VRESIZE);
    g_assert_cmpint(decor_hit_test(&g, &st, v.x, v.y + v.height / 2), ==,
                    OB_DECOR_HIT_FRAME);
}

static void test_composited(void)
{
    ObDecorSettings s = base_settings();
    ObDecorState st = { OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | ALLOW,
                        NULL, 0 };
    ObDecorGeometry g, gm;
    ObDecorRect v;
    guint gen = decor_cache_generation();

    s.composited = TRUE;
    g_assert_true(decor_configure(&s));
    g_assert_cmpuint(decor_cache_generation(), >, gen);
    /* configuring the same settings again changes nothing */
    gen = decor_cache_generation();
    g_assert_false(decor_configure(&s));
    g_assert_cmpuint(decor_cache_generation(), ==, gen);

    decor_measure(&st, 640, 480, &g);
    check_invariants(&g, 640, 480, FALSE);
    g_assert_cmpint(g.invisible.left, >, 0);
    g_assert_cmpint(g.resize.left, >, 0);
    decor_visible_rect(&g, &v);
    /* the invisible resize border resizes; beyond it is click-through */
    g_assert_cmpint(decor_hit_test(&g, &st, v.x - 1, v.y + v.height / 2), ==,
                    OB_DECOR_HIT_LEFT);
    if (g.invisible.left > g.resize.left + 1)
        g_assert_cmpint(decor_hit_test(&g, &st, 0, v.y + v.height / 2), ==,
                        OB_DECOR_HIT_NONE);

    /* maximized frames have no invisible borders and no resize areas */
    st.flags |= OB_DECOR_FLAG_MAXIMIZED;
    decor_measure(&st, 640, 480, &gm);
    check_invariants(&gm, 640, 480, FALSE);
    g_assert_cmpint(gm.invisible.left + gm.invisible.top +
                    gm.invisible.right + gm.invisible.bottom, ==, 0);
    decor_visible_rect(&gm, &v);
    g_assert_cmpint(decor_hit_test(&gm, &st, v.x + v.width / 2, v.y), !=,
                    OB_DECOR_HIT_TOP);

    s.composited = FALSE;
    decor_configure(&s);
}

static void test_layout_and_rtl(void)
{
    ObDecorSettings s = base_settings();
    ObDecorState st = { OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | ALLOW,
                        NULL, 0 };
    ObDecorGeometry g;
    gint i, close_x = -1, min_x = -1;

    s.button_layout = "close:";
    decor_configure(&s);
    decor_measure(&st, 640, 480, &g);
    g_assert_cmpint(g.n_buttons, ==, 1);
    g_assert_cmpint(g.buttons[0].type, ==, OB_DECOR_BUTTON_CLOSE);
    g_assert_cmpint(g.buttons[0].rect.x, <, g.width / 2);

    s.button_layout = "menu:minimize,maximize,close";
    s.rtl = TRUE;
    decor_configure(&s);
    decor_measure(&st, 640, 480, &g);
    for (i = 0; i < g.n_buttons; ++i) {
        if (g.buttons[i].type == OB_DECOR_BUTTON_CLOSE) close_x = g.buttons[i].rect.x;
        if (g.buttons[i].type == OB_DECOR_BUTTON_MINIMIZE) min_x = g.buttons[i].rect.x;
    }
    /* mirrored: close is left of minimize, on the left side */
    g_assert_cmpint(close_x, <, min_x);
    g_assert_cmpint(close_x, <, g.width / 2);

    /* a window that cannot be maximized has no maximize button */
    s.rtl = FALSE;
    decor_configure(&s);
    st.flags &= ~OB_DECOR_FLAG_ALLOWS_MAXIMIZE;
    decor_measure(&st, 640, 480, &g);
    for (i = 0; i < g.n_buttons; ++i)
        g_assert_cmpint(g.buttons[i].type, !=, OB_DECOR_BUTTON_MAXIMIZE);
}

static void test_scale_and_font(void)
{
    ObDecorSettings s = base_settings();
    ObDecorState st = { OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | ALLOW,
                        NULL, 0 };
    ObDecorGeometry g1, g2, g3;

    decor_configure(&s);
    decor_measure(&st, 640, 480, &g1);
    s.scale = 2;
    decor_configure(&s);
    decor_measure(&st, 640, 480, &g2);
    check_invariants(&g2, 640, 480, FALSE);
    g_assert_cmpint(g2.visible.top, >=, g1.visible.top * 2 - 2);
    g_assert_cmpint(g2.visible.top, <=, g1.visible.top * 2 + 2);

    s.scale = 1;
    s.titlebar_font = "Sans Bold 24";
    decor_configure(&s);
    decor_measure(&st, 640, 480, &g3);
    /* a bigger title font makes a taller titlebar */
    g_assert_cmpint(g3.visible.top, >, g1.visible.top);
    s.titlebar_font = NULL;
    decor_configure(&s);
}

static void test_types_and_states(void)
{
    static const ObDecorType types[] = {
        OB_DECOR_TYPE_NORMAL, OB_DECOR_TYPE_DIALOG, OB_DECOR_TYPE_MODAL_DIALOG,
        OB_DECOR_TYPE_UTILITY, OB_DECOR_TYPE_BORDER, OB_DECOR_TYPE_ATTACHED };
    guint i;
    ObDecorGeometry g;

    for (i = 0; i < G_N_ELEMENTS(types); ++i) {
        ObDecorState st = { types[i], ALLOW, NULL, 0 };
        decor_measure(&st, 320, 200, &g);
        check_invariants(&g, 320, 200, FALSE);
        if (types[i] == OB_DECOR_TYPE_BORDER)
            g_assert_cmpint(g.n_buttons, ==, 0);
    }
    {
        ObDecorState st = { OB_DECOR_TYPE_NORMAL, ALLOW | OB_DECOR_FLAG_SHADED,
                            NULL, 0 };
        decor_measure(&st, 320, 200, &g);
        check_invariants(&g, 320, 200, TRUE);
        g_assert_cmpint(g.height, <, 200);
    }
    {
        ObDecorState st = { OB_DECOR_TYPE_NORMAL,
                            ALLOW | OB_DECOR_FLAG_FULLSCREEN, NULL, 0 };
        decor_measure(&st, 320, 200, &g);
        g_assert_cmpint(g.visible.top, ==, 0);
        g_assert_cmpint(g.n_buttons, ==, 0);
    }
    {
        /* the dark variant renders without errors and keeps the geometry */
        ObDecorState st = { OB_DECOR_TYPE_NORMAL, ALLOW, "dark", 0 };
        ObDecorGeometry gd;
        cairo_surface_t *surf;
        cairo_t *cr;

        decor_measure(&st, 320, 200, &gd);
        check_invariants(&gd, 320, 200, FALSE);
        surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, gd.width,
                                          gd.height);
        cr = cairo_create(surf);
        decor_draw(cr, &st, 320, 200, "Dark", NULL, NULL, NULL);
        cairo_destroy(cr);
        g_assert_cmpint(cairo_surface_status(surf), ==, CAIRO_STATUS_SUCCESS);
        cairo_surface_destroy(surf);
    }
}

static void test_padding(void)
{
    ObDecorState st = { OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | ALLOW,
                        NULL, 0 };
    ObDecorGeometry g0, g1;

    decor_measure(&st, 640, 480, &g0);
    st.pad = 3;
    decor_measure(&st, 640, 480, &g1);
    check_invariants(&g1, 640, 480, FALSE);
    g_assert_cmpint(g1.visible.left, ==, g0.visible.left + 3);
    g_assert_cmpint(g1.visible.bottom, ==, g0.visible.bottom + 3);
    g_assert_cmpint(g1.visible.top, ==, g0.visible.top);
}

int main(int argc, char **argv)
{
    ObDecorSettings s;
    GError *e = NULL;

    gdk_set_allowed_backends("x11");
    if (!gtk_init_check(&argc, &argv)) {
        g_printerr("no display; skipping\n");
        return 77;
    }
    g_test_init(&argc, &argv, NULL);
    s = base_settings();
    if (!decor_startup(&s, &e))
        g_error("decor_startup: %s", e->message);

    g_test_add_func("/decor/noncomposited", test_noncomposited);
    g_test_add_func("/decor/composited", test_composited);
    g_test_add_func("/decor/layout-rtl", test_layout_and_rtl);
    g_test_add_func("/decor/scale-font", test_scale_and_font);
    g_test_add_func("/decor/types-states", test_types_and_states);
    g_test_add_func("/decor/padding", test_padding);
    return g_test_run();
}

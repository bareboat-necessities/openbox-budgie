/* Unit tests for key ownership between Budgie settings, rc.xml and
   runtime accelerators (org.gnome.Shell GrabAccelerator semantics). */
/* Release builds define G_DISABLE_ASSERT (m4/openbox.m4), which would make
   the GLib test macros no-ops; the tests always need them. */
#undef G_DISABLE_ASSERT
#undef NDEBUG

#include "openbox/budgie/keymerge.h"
#include "openbox/accel.h"
#include <glib.h>

static void test_priority(void)
{
    KeyMerge *m = keymerge_new();
    gchar *displaced = NULL;

    /* rc.xml binds A-F4 */
    g_assert_true(keymerge_claim(m, "A-F4", KEY_OWNER_RCXML, "rc.xml", NULL));
    /* the Budgie setting for close uses the same key and wins */
    g_assert_true(keymerge_claim(m, "A-F4", KEY_OWNER_SETTINGS,
                                 "wm.keybindings close", &displaced));
    g_assert_cmpstr(displaced, ==, "rc.xml");
    g_free(displaced);
    g_assert_cmpstr(keymerge_source(m, "A-F4"), ==, "wm.keybindings close");

    /* rc.xml cannot take it back */
    g_assert_false(keymerge_claim(m, "A-F4", KEY_OWNER_RCXML, "rc.xml", NULL));
    keymerge_free(m);
}

static void test_accelerators(void)
{
    KeyMerge *m = keymerge_new();

    g_assert_true(keymerge_claim(m, "W-Left", KEY_OWNER_SETTINGS,
                                 "toggle-tiled-left", NULL));
    /* gsd asking for a bound key gets nothing (action 0) */
    g_assert_false(keymerge_claim(m, "W-Left", KEY_OWNER_ACCELERATOR,
                                  ":1.42/1", NULL));
    /* a free key is granted */
    g_assert_true(keymerge_claim(m, "XF86AudioMute", KEY_OWNER_ACCELERATOR,
                                 ":1.42/2", NULL));
    /* a second client cannot steal it */
    g_assert_false(keymerge_claim(m, "XF86AudioMute", KEY_OWNER_ACCELERATOR,
                                  ":1.43/1", NULL));
    /* only the holder can release */
    g_assert_false(keymerge_release(m, "XF86AudioMute", ":1.43/1"));
    g_assert_true(keymerge_release(m, "XF86AudioMute", ":1.42/2"));
    g_assert_null(keymerge_source(m, "XF86AudioMute"));
    keymerge_free(m);
}

static void test_release_owner(void)
{
    KeyMerge *m = keymerge_new();
    g_assert_true(keymerge_claim(m, "a", KEY_OWNER_SETTINGS, "s1", NULL));
    g_assert_true(keymerge_claim(m, "b", KEY_OWNER_RCXML, "r1", NULL));
    g_assert_true(keymerge_claim(m, "c", KEY_OWNER_ACCELERATOR, "x1", NULL));
    keymerge_release_owner(m, KEY_OWNER_SETTINGS);
    g_assert_cmpuint(keymerge_size(m), ==, 2);
    g_assert_null(keymerge_source(m, "a"));
    keymerge_free(m);
}

static void test_accel_identity(void)
{
    /* equivalent spellings normalise to the same Openbox key string */
    gchar *a = accel_to_openbox("<Primary><Alt>t");
    gchar *b = accel_to_openbox("<Alt><Control>t");
    g_assert_cmpstr(a, ==, b);
    g_free(a);
    g_free(b);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/keymerge/priority", test_priority);
    g_test_add_func("/keymerge/accelerators", test_accelerators);
    g_test_add_func("/keymerge/release-owner", test_release_owner);
    g_test_add_func("/keymerge/accel-identity", test_accel_identity);
    return g_test_run();
}

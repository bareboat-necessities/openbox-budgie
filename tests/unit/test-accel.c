/* Unit tests for GTK accelerator -> Openbox key binding conversion */
/* Release builds define G_DISABLE_ASSERT (m4/openbox.m4), which would make
   the GLib test macros no-ops; the tests always need them. */
#undef G_DISABLE_ASSERT
#undef NDEBUG

#include "openbox/accel.h"
#include <glib.h>

static void check(const gchar *in, const gchar *want)
{
    gchar *got = accel_to_openbox(in);
    g_assert_cmpstr(got, ==, want);
    g_free(got);
}

static void test_basic(void)
{
    check("<Super>Left", "W-Left");
    check("<Super><Shift>Left", "S-W-Left");
    check("<Primary><Alt>t", "C-A-t");
    check("<Control><Alt>Delete", "C-A-Delete");
    check("<Ctrl>a", "C-a");
    check("<Alt>F4", "A-F4");
    check("<Alt>Tab", "A-Tab");
    check("<Shift><Alt>Tab", "A-S-Tab");
    check("XF86AudioMute", "XF86AudioMute");
    check("Print", "Print");
    check("<Alt>Shift_L", "A-Shift_L");
    check("<Super>space", "W-space");
    check("<Mod4>e", "W-e");
}

static void test_invalid(void)
{
    check("", NULL);
    check(NULL, NULL);
    check("disabled", NULL);
    check("<Super>", NULL);
    check("<Bogus>a", NULL);
    check("<Super", NULL);
    check("a-b", NULL);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/accel/basic", test_basic);
    g_test_add_func("/accel/invalid", test_invalid);
    return g_test_run();
}

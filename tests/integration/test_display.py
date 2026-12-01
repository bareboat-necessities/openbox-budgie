"""org.gnome.Mutter.DisplayConfig backed by XRandR, on Xorg's dummy driver
(real RandR modes; a single virtual output, so hotplug and multi-monitor
layouts need physical hardware - see doc/TESTING.md)."""

import os
import time
import unittest

from obtest import SessionTest, wait_for

DC = ("org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig",
      "org.gnome.Mutter.DisplayConfig")
STATE = "(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})"


def V(fmt, *args):
    from gi.repository import GLib
    return GLib.Variant(fmt, args)


class DisplayConfig(SessionTest):
    budgie = True
    xserver = "dummy"

    def state(self):
        return self.s.call(*DC, "GetCurrentState", None, STATE).unpack()

    def mode_id(self, monitors, connector, w, h):
        for spec, modes, props in monitors:
            if spec[0] != connector:
                continue
            for m in modes:
                if (m[1], m[2]) == (w, h):
                    return m[0]
        raise AssertionError("no %dx%d mode on %s" % (w, h, connector))

    def apply(self, serial, method, connector, mode):
        return self.s.call(*DC, "ApplyMonitorsConfig",
                           V("(uua(iiduba(ssa{sv}))a{sv})", serial, method,
                             [(0, 0, 1.0, 0, True, [(connector, mode, {})])],
                             {}))

    def root_size(self):
        g = self.s.root.get_geometry()
        return (g.width, g.height)

    def test_current_state(self):
        serial, monitors, logical, props = self.state()
        self.assertEqual(props["layout-mode"], 2)
        self.assertEqual(props["renderer"], "xrandr")
        self.assertTrue(props["global-scale-required"])
        names = [m[0][0] for m in monitors]
        self.assertIn("DUMMY0", names)
        self.assertEqual(len(logical), 1)
        x, y, scale, transform, primary, specs, lprops = logical[0]
        self.assertEqual((x, y, transform, primary), (0, 0, 0, True))
        self.assertEqual(specs[0][0], "DUMMY0")
        cur = [m for m in monitors[0][1] if m[6].get("is-current")]
        self.assertEqual((cur[0][1], cur[0][2]), self.root_size())

    def test_verify_temporary_and_errors(self):
        from gi.repository import Gio, GLib
        s = self.s
        changed = []
        s.bus().signal_subscribe(DC[0], DC[2], "MonitorsChanged", DC[1], None,
                                 Gio.DBusSignalFlags.NONE,
                                 lambda *a: changed.append(1))
        serial, monitors, logical, props = self.state()
        m1024 = self.mode_id(monitors, "DUMMY0", 1024, 768)
        # verify does not change anything
        self.apply(serial, 0, "DUMMY0", m1024)
        s.settle(0.5)
        self.assertEqual(self.root_size(), (1280, 800))
        # temporary applies
        self.apply(serial, 1, "DUMMY0", m1024)
        wait_for(lambda: self.root_size() == (1024, 768), what="new mode")
        end = time.time() + 3
        while time.time() < end and not changed:
            s.pump(0.1)
        self.assertTrue(changed, "MonitorsChanged not emitted")
        serial2 = self.state()[0]
        self.assertGreater(serial2, serial)
        # a stale serial is refused
        with self.assertRaises(GLib.Error) as cm:
            self.apply(serial, 1, "DUMMY0", m1024)
        self.assertIn("AccessDenied", cm.exception.message)
        # invalid requests are refused and change nothing
        with self.assertRaises(GLib.Error) as cm:
            self.apply(serial2, 1, "DUMMY9", m1024)
        self.assertIn("InvalidArgs", cm.exception.message)
        with self.assertRaises(GLib.Error):
            self.apply(serial2, 1, "DUMMY0", "4096x4096@60.000")
        self.assertEqual(self.root_size(), (1024, 768))

    def test_persistent_revert_after_timeout(self):
        s = self.s
        serial, monitors, logical, props = self.state()
        m800 = self.mode_id(monitors, "DUMMY0", 800, 600)
        self.apply(serial, 2, "DUMMY0", m800)
        wait_for(lambda: self.root_size() == (800, 600), what="new mode")
        wait_for(lambda: s.xdotool("search", "--name", "^Displays$")
                 .stdout.strip(), what="confirmation dialog")
        s.screenshot("confirm-dialog")
        # nobody answers: mutter-compatible revert after 20 seconds
        wait_for(lambda: self.root_size() == (1280, 800), timeout=30,
                 what="revert")
        path = os.path.join(s.env["XDG_CONFIG_HOME"], "openbox-budgie",
                            "monitors.ini")
        self.assertFalse(os.path.exists(path), "reverted config was saved")

    def test_persistent_keep_is_restored_at_startup(self):
        s = self.s
        serial, monitors, logical, props = self.state()
        m1024 = self.mode_id(monitors, "DUMMY0", 1024, 768)
        self.apply(serial, 2, "DUMMY0", m1024)
        wid = wait_for(lambda: s.xdotool("search", "--name", "^Displays$")
                       .stdout.split(), what="confirmation dialog")[0]
        s.xdotool("windowactivate", "--sync", wid)
        s.settle(0.5)
        s.screenshot("confirm-keep")
        s.xdotool("key", "alt+k")   # "_Keep Changes"
        s.settle(0.5)
        s.screenshot("confirm-after-keep")
        path = os.path.join(s.env["XDG_CONFIG_HOME"], "openbox-budgie",
                            "monitors.ini")
        wait_for(lambda: os.path.exists(path), what="stored configuration")
        self.assertIn("1024x768", open(path).read())
        # another program changes the mode; the next window manager start
        # restores the stored configuration
        s.wm.terminate()
        s.wm.wait(10)
        s.run(["xrandr", "--output", "DUMMY0", "--mode", "1280x800"])
        wait_for(lambda: self.root_size() == (1280, 800), what="xrandr")
        s.start_wm()
        wait_for(lambda: self.root_size() == (1024, 768),
                 what="restored configuration")

    def test_properties(self):
        s = self.s
        get = lambda p: s.call(*DC[:2], "org.freedesktop.DBus.Properties",
                               "Get", V("(ss)", DC[2], p), "(v)").unpack()[0]
        self.assertTrue(get("ApplyMonitorsConfigAllowed"))
        self.assertFalse(get("NightLightSupported"))
        self.assertFalse(get("PanelOrientationManaged"))
        self.assertIn(get("PowerSaveMode"), (0, 1, 2, 3))
        self.assertIsInstance(get("HasExternalMonitor"), bool)
        serial, backlights = get("Backlight")
        self.assertEqual(backlights, [])


if __name__ == "__main__":
    unittest.main()

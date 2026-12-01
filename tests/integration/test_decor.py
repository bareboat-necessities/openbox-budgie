"""GTK decorations: hit targets, resize regions, maximized geometry,
compositing, and live theme/font/button-layout/scale changes."""

import os
import shutil
import signal
import subprocess
import time
import unittest

from Xlib import X

from obtest import SessionTest, Session, wait_for


def got_delete(s, win, timeout=3):
    end = time.time() + timeout
    while time.time() < end:
        while s.d.pending_events():
            e = s.d.next_event()
            if (e.type == X.ClientMessage and e.window.id == win.id and
                    e.data[1][0] == s.atom("WM_DELETE_WINDOW")):
                return True
        time.sleep(0.05)
    return False


def button_center(s, win, probe_case, button):
    """Root coordinates of a titlebar button, from the decoration backend's
    geometry for the same client size."""
    fx, fy, fw, fh = s.root_geometry(s.frame_of(win))
    for b in probe_case["buttons"]:
        if button in b:
            x, y, w, h = b[button]
            return fx + x + w // 2, fy + y + h // 2
    raise AssertionError("no %s button in %r" % (button, probe_case))


class XSettings:
    """A private XSETTINGS manager (xsettingsd) for live setting changes."""

    def __init__(self, session, **values):
        if not shutil.which("xsettingsd"):
            raise unittest.SkipTest("xsettingsd is not installed")
        self.s = session
        self.path = os.path.join(session.tmp, "xsettingsd.conf")
        self.values = {"Net/ThemeName": '"Adwaita"'}
        self.values.update(values)
        self.write()
        self.p = session._spawn(["xsettingsd", "-c", self.path],
                                "xsettingsd.log")
        time.sleep(0.8)

    def write(self):
        with open(self.path, "w") as f:
            for k, v in self.values.items():
                f.write("%s %s\n" % (k, v))

    def set(self, key, value):
        self.values[key] = value
        self.write()
        self.p.send_signal(signal.SIGHUP)
        time.sleep(1.0)


class Decorations(SessionTest):

    def test_close_button_hit_target(self):
        s = self.s
        w = s.create_window("close target", 400, 240)
        case = s.probe(400, 240)["normal-focused"]
        self.assertEqual(s.extents(w),
                         [case["visible"][0], case["visible"][2],
                          case["visible"][1], case["visible"][3]],
                         "WM and backend disagree about the borders")
        x, y = button_center(s, w, case, "close")
        s.xdotool("mousemove", x, y)
        s.settle(0.2)
        s.screenshot("close-hover")
        s.xdotool("click", 1)
        self.assertTrue(got_delete(s, w), "clicking close did not close")

    def test_maximize_button_and_double_click(self):
        s = self.s
        w = s.create_window("max target", 400, 240)
        case = s.probe(400, 240)["normal-focused"]
        x, y = button_center(s, w, case, "maximize")
        s.xdotool("mousemove", x, y, "click", 1)
        s.settle(0.5)
        self.assertIn("_NET_WM_STATE_MAXIMIZED_HORZ", s.net_state(w))
        # maximized: no invisible borders, the frame is the visible window
        frame = s.frame_of(w)
        self.assertEqual(s.root_geometry(frame), s.workarea())
        # double click on the title restores
        fx, fy, fw, fh = s.root_geometry(frame)
        s.xdotool("mousemove", fx + fw // 2, fy + 10, "click",
                  "--repeat", 2, "--delay", 80, 1)
        s.settle(0.6)
        self.assertNotIn("_NET_WM_STATE_MAXIMIZED_HORZ", s.net_state(w))

    def test_titlebar_drag_moves(self):
        s = self.s
        w = s.create_window("drag", 400, 240)
        x0, y0, _, _ = s.visible_geometry(w)
        s.xdotool("mousemove", x0 + 150, y0 + 12, "mousedown", 1)
        for i in range(1, 11):
            s.xdotool("mousemove", x0 + 150 + i * 10, y0 + 12 + i * 8)
            time.sleep(0.02)
        s.xdotool("mouseup", 1)
        s.settle(0.4)
        x1, y1, _, _ = s.visible_geometry(w)
        self.assertEqual((x1 - x0, y1 - y0), (100, 80))

    def test_border_resize(self):
        s = self.s
        w = s.create_window("resize", 400, 240)
        vx, vy, vw, vh = s.visible_geometry(w)
        # bottom-right corner of the visible border
        s.xdotool("mousemove", vx + vw - 2, vy + vh - 2, "mousedown", 1)
        for i in range(1, 6):
            s.xdotool("mousemove", vx + vw - 2 + i * 10, vy + vh - 2 + i * 6)
            time.sleep(0.03)
        s.xdotool("mouseup", 1)
        s.settle(0.5)
        g = w.get_geometry()
        self.assertEqual((g.width, g.height), (450, 270))

    def test_live_font_layout_and_scale_changes(self):
        s = self.s
        xs = XSettings(s)
        w = s.create_window("settings", 400, 240)
        top0 = s.extents(w)[2]
        # a larger UI font makes the title (and so the titlebar) taller
        xs.set("Gtk/FontName", '"Sans 20"')
        wait_for(lambda: s.extents(w)[2] > top0, what="taller titlebar")
        s.screenshot("big-font")
        xs.set("Gtk/FontName", '"Sans 10"')
        # rc.xml's <buttonLayout> takes precedence over GTK's layout
        xs.set("Gtk/DecorationLayout", '"close:"')
        s.settle(0.5)
        case = s.probe(400, 240)["normal-focused"]
        x, y = button_center(s, w, case, "close")
        s.xdotool("mousemove", x, y, "click", 1)
        self.assertTrue(got_delete(s, w), "rc.xml button layout not kept")
        # scaling doubles the decoration
        w2 = s.create_window("scaled", 300, 200)
        top1 = s.extents(w2)[2]
        xs.set("Gdk/WindowScalingFactor", "2")
        wait_for(lambda: s.extents(w2)[2] >= 2 * top1 - 4,
                 what="scaled decorations")
        s.screenshot("scale-2")

    def test_live_theme_change(self):
        s = self.s
        xs = XSettings(s)
        w = s.create_window("theme", 400, 240)
        before = s.screenshot("theme-adwaita")
        # GTK's built-in high contrast theme has different titlebars
        xs.set("Net/ThemeName", '"HighContrast"')
        s.settle(0.8)
        after = s.screenshot("theme-highcontrast")
        r = s.run(["compare", "-metric", "AE", before, after, "null:"])
        diff = float((r.stderr or "0").split()[0])
        self.assertGreater(diff, 500, "decorations did not change with theme")
        self.assertTrue(s.wm_alive())


class LayoutFromGtk(SessionTest):
    """Without a layout in rc.xml, GTK's gtk-decoration-layout applies."""
    rc = __import__("obtest").TEST_RC.replace(
        "<buttonLayout>menu:minimize,maximize,close</buttonLayout>", "")

    def test_gtk_decoration_layout_live(self):
        import json
        from obtest import find_probe
        s = self.s
        xs = XSettings(s, **{"Gtk/DecorationLayout":
                             '"menu:minimize,maximize,close"'})
        w = s.create_window("layout", 400, 240)
        xs.set("Gtk/DecorationLayout", '"close:"')
        s.settle(0.5)
        fx, fy, fw, fh = s.root_geometry(s.frame_of(w))
        r = s.run([find_probe(), "--theme", "Adwaita", "--layout", "close:",
                   "--client", "400x240"])
        case = {c["state"]: c for c in json.loads(r.stdout)["cases"]}
        cx, cy, cw, ch = case["normal-focused"]["buttons"][0]["close"]
        self.assertLess(cx, fw // 2)
        s.xdotool("mousemove", fx + cx + cw // 2, fy + cy + ch // 2,
                  "click", 1)
        self.assertTrue(got_delete(s, w), "close button did not move left")


class CompositedDecorations(SessionTest):
    composite = True

    def test_invisible_resize_border_and_shadow(self):
        s = self.s
        w = s.create_window("composited", 400, 240)
        case = s.probe(400, 240, composited=True)["normal-focused"]
        frame = s.frame_of(w)
        fx, fy, fw, fh = s.root_geometry(frame)
        il, it, ir, ib = case["invisible"]
        self.assertGreater(il, 0, "no invisible border while composited")
        self.assertEqual(fw, case["size"][0])
        # we draw the shadow, so the compositor must not add another
        self.assertEqual(s.prop(frame, "_OB_BUDGIE_FRAME_SHADOW"), [1])
        vx, vy, vw, vh = s.visible_geometry(w)
        self.assertEqual((vx, vy), (fx + il, fy + it))
        # grab the invisible border just outside the right edge and resize
        s.xdotool("mousemove", vx + vw + 3, vy + vh // 2, "mousedown", 1)
        for i in range(1, 6):
            s.xdotool("mousemove", vx + vw + 3 + i * 8, vy + vh // 2)
            time.sleep(0.03)
        s.xdotool("mouseup", 1)
        s.settle(0.5)
        self.assertEqual(w.get_geometry().width, 440)
        s.screenshot("composited")

    def test_compositor_stop_switches_to_opaque_frames(self):
        s = self.s
        w = s.create_window("cm", 400, 240)
        frame = s.frame_of(w)
        self.assertEqual(s.prop(frame, "_OB_BUDGIE_FRAME_SHADOW"), [1])
        s.picom.terminate()
        s.picom.wait(5)
        wait_for(lambda: s.prop(frame, "_OB_BUDGIE_FRAME_SHADOW") == [0],
                 what="opaque frames after the compositor stopped")
        fx, fy, fw, fh = s.root_geometry(frame)
        self.assertEqual((fw, fh), s.visible_geometry(w)[2:],
                         "invisible borders remain without a compositor")


if __name__ == "__main__":
    unittest.main()

"""Real toolkit clients: GTK 3 client-side decorations (HeaderBar),
GTK 4/libadwaita, GTK 3 server-side, and xterm.  No double titlebars,
CSD shadows excluded from geometry, maximized CSD windows fill the work
area, and the GTK window menu request works."""

import time
import unittest

from Xlib import X, error as Xerror

from obtest import SessionTest, wait_for


def find_window(s, title, timeout=15):
    def look():
        r = s.xdotool("search", "--onlyvisible", "--name", "^%s$" % title)
        ids = [int(x) for x in r.stdout.split()]
        for i in ids:
            w = s.d.create_resource_object("window", i)
            if s.prop(w, "WM_STATE"):
                return w
        return None
    w = wait_for(look, timeout=timeout, what="client %s" % title)
    s.settle(0.5)
    return w


def mapped_children(s, frame):
    return [c for c in frame.query_tree().children
            if c.get_attributes().map_state == X.IsViewable]


class ToolkitClients(SessionTest):

    def check_csd(self, w, composited):
        s = self.s
        frame = s.frame_of(w)
        self.assertEqual(s.extents(w), [0, 0, 0, 0],
                         "server-side decorations added to a CSD window")
        kids = mapped_children(s, frame)
        self.assertEqual([k.id for k in kids], [w.id],
                         "decoration windows mapped around a CSD window")
        self.assertEqual(s.root_geometry(frame), s.root_geometry(w))
        gtk = s.prop(w, "_GTK_FRAME_EXTENTS")
        if composited:
            self.assertTrue(gtk and gtk[0] > 0,
                            "GTK did not draw its shadow (_GTK_FRAME_EXTENTS)")

    def check_csd_maximize(self, w):
        s = self.s
        s.set_state(w, 1, "_NET_WM_STATE_MAXIMIZED_VERT",
                    "_NET_WM_STATE_MAXIMIZED_HORZ")
        s.settle(1.0)
        # the window the user sees fills the work area; no shadow margin
        # pushes it off screen
        self.assertEqual(s.visible_geometry(w), s.workarea())

    def test_gtk3_headerbar(self):
        s = self.s
        s.python_client("gtk3_window.py", "GTK3 CSD", "csd")
        w = find_window(s, "GTK3 CSD")
        self.check_csd(w, self.composite)
        s.screenshot("gtk3-csd")
        self.check_csd_maximize(w)

    def test_gtk4_libadwaita(self):
        s = self.s
        s.python_client("gtk4_adw_window.py", "GTK4 Adw")
        w = find_window(s, "GTK4 Adw")
        self.check_csd(w, self.composite)
        s.screenshot("gtk4-adw")
        self.check_csd_maximize(w)

    def test_gtk3_server_side(self):
        s = self.s
        s.python_client("gtk3_window.py", "GTK3 SSD", "ssd")
        w = find_window(s, "GTK3 SSD")
        self.assertGreater(s.extents(w)[2], 16,
                           "a conventional GTK window got no titlebar")
        self.assertIsNone(s.prop(w, "_GTK_FRAME_EXTENTS"))

    def test_xterm(self):
        s = self.s
        s.spawn_client(["xterm", "-T", "XTermTest", "-e", "sleep", "60"],
                       "xterm.log")
        w = find_window(s, "XTermTest")
        self.assertGreater(s.extents(w)[2], 16)
        self.assertEqual(s.active_window(), w.id)

    def test_gtk_window_menu_request(self):
        s = self.s
        s.python_client("gtk3_window.py", "Menu Req", "csd")
        w = find_window(s, "Menu Req")
        before = set(c.id for c in s.root.query_tree().children)
        vx, vy, vw, vh = s.visible_geometry(w)
        # right click on the GTK headerbar sends _GTK_SHOW_WINDOW_MENU
        s.xdotool("mousemove", vx + vw // 2, vy + 15, "click", 3)

        def menu_window():
            for c in s.root.query_tree().children:
                if c.id in before:
                    continue
                a = c.get_attributes()
                cls = c.get_wm_class() or ("", "")
                if (a.override_redirect and a.map_state == X.IsViewable and
                        cls[0] == "openbox-budgie" and
                        c.get_geometry().height > 40):
                    return c
            return None
        menu = wait_for(menu_window, what="window menu")

        def menu_has_keyboard_grab():
            # the menu takes its grab after mapping; Escape typed before
            # that would go to the client instead of the menu
            r = s.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync,
                                     X.CurrentTime)
            if r == X.GrabSuccess:
                s.d.ungrab_keyboard(X.CurrentTime)
                s.d.flush()
                return False
            return r == X.AlreadyGrabbed
        wait_for(menu_has_keyboard_grab, what="the menu's keyboard grab")
        s.screenshot("window-menu")
        s.xdotool("key", "Escape")
        def menu_closed():
            # GTK may unmap the menu window or destroy it
            try:
                return menu.get_attributes().map_state != X.IsViewable
            except Xerror.BadWindow:
                return True
        wait_for(menu_closed, what="menu to close")
        # no grab is left behind
        r = s.root.grab_pointer(False, X.ButtonPressMask, X.GrabModeAsync,
                                X.GrabModeAsync, X.NONE, X.NONE,
                                X.CurrentTime)
        self.assertEqual(r, X.GrabSuccess, "a pointer grab was left behind")
        s.d.ungrab_pointer(X.CurrentTime)
        s.d.flush()


class CompositedToolkitClients(ToolkitClients):
    composite = True


if __name__ == "__main__":
    unittest.main()

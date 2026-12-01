"""Window management: manage/unmanage, focus, stacking, workspaces,
minimize/maximize/fullscreen, transients and modal dialogs, struts."""

import os
import time
import unittest

from Xlib import X, Xatom

import obtest
from obtest import SessionTest, wait_for


class WindowManagement(SessionTest):

    def test_manage_unmanage(self):
        s = self.s
        w = s.create_window("manage", 400, 300)
        frame = s.frame_of(w)
        self.assertIsNotNone(frame, "client was not reparented")
        l, r, t, b = s.extents(w)
        self.assertGreater(t, 16, "no titlebar in _NET_FRAME_EXTENTS")
        fx, fy, fw, fh = s.root_geometry(frame)
        self.assertEqual((fw, fh), (400 + l + r, 300 + t + b),
                         "frame window size does not match the extents")
        self.assertIn(w.id, s.root_prop("_NET_CLIENT_LIST"))
        self.assertEqual(s.wm_state(w), 1)  # NormalState
        w.unmap()
        s.settle(0.4)
        self.assertNotIn(w.id, s.root_prop("_NET_CLIENT_LIST") or [])
        self.assertIsNone(s.frame_of(w), "client still reparented")
        w.destroy()

    def test_focus_and_stacking(self):
        s = self.s
        a = s.create_window("A", 300, 200)
        b = s.create_window("B", 300, 200)
        self.assertEqual(s.active_window(), b.id, "new window not focused")
        s.activate(a)
        self.assertEqual(s.active_window(), a.id)
        self.assertEqual(s.stacking()[-1], a.id, "activated window not on top")
        # focus follows destruction to the other window
        a.destroy()
        s.settle(0.5)
        self.assertEqual(s.active_window(), b.id)

    def test_maximize_respects_workarea(self):
        s = self.s
        w = s.create_window("max", 300, 200)
        s.set_state(w, 1, "_NET_WM_STATE_MAXIMIZED_VERT",
                    "_NET_WM_STATE_MAXIMIZED_HORZ")
        self.assertTrue({"_NET_WM_STATE_MAXIMIZED_VERT",
                         "_NET_WM_STATE_MAXIMIZED_HORZ"} <= s.net_state(w))
        wa = s.workarea()
        self.assertEqual(s.visible_geometry(w), wa,
                         "maximized frame does not fill the work area")
        s.set_state(w, 0, "_NET_WM_STATE_MAXIMIZED_VERT",
                    "_NET_WM_STATE_MAXIMIZED_HORZ")
        g = w.get_geometry()
        self.assertEqual((g.width, g.height), (300, 200),
                         "size not restored after unmaximize")

    def test_struts_shrink_the_workarea(self):
        s = self.s
        sw, sh = s.d.screen().width_in_pixels, s.d.screen().height_in_pixels
        panel = s.create_window("panel", sw, 32, 0, 0,
                                type_atom="_NET_WM_WINDOW_TYPE_DOCK",
                                map=False)
        panel.change_property(s.atom("_NET_WM_STRUT_PARTIAL"),
                              Xatom.CARDINAL, 32,
                              [0, 0, 32, 0, 0, 0, 0, 0, 0, sw - 1, 0, 0])
        panel.map()
        s.settle(0.5)
        wait_for(lambda: s.workarea() == (0, 32, sw, sh - 32),
                 what="workarea below the panel")
        w = s.create_window("under panel", 300, 200)
        s.set_state(w, 1, "_NET_WM_STATE_MAXIMIZED_VERT",
                    "_NET_WM_STATE_MAXIMIZED_HORZ")
        vx, vy, vw, vh = s.visible_geometry(w)
        self.assertGreaterEqual(vy, 32, "maximized window overlaps the panel")
        self.assertEqual(vy + vh, sh)

    def test_fullscreen(self):
        s = self.s
        w = s.create_window("fs", 300, 200)
        s.set_state(w, 1, "_NET_WM_STATE_FULLSCREEN")
        self.assertIn("_NET_WM_STATE_FULLSCREEN", s.net_state(w))
        sw, sh = s.d.screen().width_in_pixels, s.d.screen().height_in_pixels
        self.assertEqual(s.root_geometry(w), (0, 0, sw, sh))
        self.assertEqual(s.extents(w), [0, 0, 0, 0],
                         "fullscreen window still has decorations")
        s.set_state(w, 0, "_NET_WM_STATE_FULLSCREEN")
        self.assertGreater(s.extents(w)[2], 0, "decorations not restored")

    def test_minimize_and_restore(self):
        s = self.s
        w = s.create_window("mini", 300, 200)
        # ICCCM iconify request
        s.client_message(w, "WM_CHANGE_STATE", [3])
        wait_for(lambda: s.wm_state(w) == 3, what="IconicState")
        self.assertIn("_NET_WM_STATE_HIDDEN", s.net_state(w))
        s.activate(w)
        self.assertEqual(s.wm_state(w), 1)
        self.assertEqual(s.active_window(), w.id)

    def test_workspaces(self):
        s = self.s
        self.assertEqual(s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0], 4)
        w = s.create_window("ws", 300, 200)
        s.client_message(w, "_NET_WM_DESKTOP", [2, 2])
        wait_for(lambda: s.prop(w, "_NET_WM_DESKTOP") == [2],
                 what="the window on desktop 2")
        wait_for(lambda: s.wm_state(w) == 3,
                 what="the window hidden on the other desktop")
        s.client_message(s.root, "_NET_CURRENT_DESKTOP", [2, X.CurrentTime])
        wait_for(lambda: s.root_prop("_NET_CURRENT_DESKTOP") == [2],
                 what="desktop 2 current")
        wait_for(lambda: s.wm_state(w) == 1, what="the window shown")

    def test_transient_dialog_and_parent_exit(self):
        s = self.s
        parent = s.create_window("parent", 500, 400)
        dlg = s.create_window("dialog", 200, 100, transient=parent,
                              type_atom="_NET_WM_WINDOW_TYPE_DIALOG")
        # the dialog is placed over its parent and stacked above it
        px, py, pw, ph = s.visible_geometry(parent)
        dx, dy, dw, dh = s.visible_geometry(dlg)
        self.assertTrue(px <= dx and dx + dw <= px + pw,
                        "dialog not placed over its parent")
        st = s.stacking()
        self.assertGreater(st.index(dlg.id), st.index(parent.id))
        # the application exits while the dialog is open
        parent.destroy()
        dlg.destroy()
        s.settle(0.5)
        self.assertTrue(s.wm_alive())

    def test_modal_dialog(self):
        s = self.s
        parent = s.create_window("modal parent", 500, 400)
        dlg = s.create_window("modal", 200, 100, transient=parent,
                              type_atom="_NET_WM_WINDOW_TYPE_DIALOG",
                              map=False)
        dlg.change_property(s.atom("_NET_WM_STATE"), Xatom.ATOM, 32,
                            [s.atom("_NET_WM_STATE_MODAL")])
        dlg.map()
        s.wait_managed(dlg)
        self.assertIn("_NET_WM_STATE_MODAL", s.net_state(dlg))
        # activating the parent focuses the modal child instead
        s.activate(parent)
        self.assertEqual(s.active_window(), dlg.id)

    def test_close_request(self):
        s = self.s
        w = s.create_window("close me", 300, 200)
        s.client_message(w, "_NET_CLOSE_WINDOW", [X.CurrentTime, 2])
        # our test client does not exit by itself; a WM_DELETE_WINDOW
        # ClientMessage must have arrived
        got = None
        end = time.time() + 3
        while time.time() < end and got is None:
            while s.d.pending_events():
                e = s.d.next_event()
                if (e.type == X.ClientMessage and e.window.id == w.id and
                        e.data[1][0] == s.atom("WM_DELETE_WINDOW")):
                    got = e
            time.sleep(0.05)
        self.assertIsNotNone(got, "WM_DELETE_WINDOW not delivered")

    def test_started_programs_get_the_users_environment(self):
        # GDK_GL=disable is set only while GTK initialises in the window
        # manager; programs it starts must not inherit it
        s = self.s
        s.settle(0.3)
        s.xdotool("key", "super+F12")
        path = os.path.join(s.tmp, "home", "child-env")
        wait_for(lambda: os.path.exists(path) and os.path.getsize(path) > 0,
                 what="the started program's environment")
        time.sleep(0.2)
        with open(path) as f:
            env = dict(l.rstrip("\n").split("=", 1) for l in f if "=" in l)
        self.assertNotIn("GDK_GL", env)
        self.assertIn("DISPLAY", env)

    def test_request_frame_extents(self):
        s = self.s
        w = s.create_window("rfe", 300, 200, map=False)
        s.client_message(w, "_NET_REQUEST_FRAME_EXTENTS", [])
        wait_for(lambda: s.extents(w), what="_NET_FRAME_EXTENTS")
        l, r, t, b = s.extents(w)
        w.map()
        s.wait_managed(w)
        self.assertEqual(s.extents(w), [l, r, t, b],
                         "requested extents differ from the real ones")

    def test_undecorated_client(self):
        s = self.s
        w = s.create_window("nodecor", 300, 200, undecorated=True)
        self.assertEqual(s.extents(w), [0, 0, 0, 0])
        frame = s.frame_of(w)
        self.assertEqual(s.root_geometry(frame)[2:], (300, 200))



class MaximizeRule(SessionTest):
    """<applications> rule maximizing normal windows: resizable windows open
    maximized; fixed-size windows and dialogs are left alone, and their
    state says so."""
    rc = obtest.TEST_RC.replace("</openbox_config>", """
<applications>
  <application type="normal">
    <maximized>yes</maximized>
  </application>
</applications>
</openbox_config>""")

    def test_resizable_windows_open_maximized(self):
        from Xlib import Xutil
        s = self.s
        normal = s.create_window("resizable", 400, 300)
        fixed = s.create_window("fixed", 400, 300, map=False)
        fixed.set_wm_normal_hints(flags=Xutil.PMinSize | Xutil.PMaxSize,
                                  min_width=400, min_height=300,
                                  max_width=400, max_height=300)
        fixed.map()
        s.d.sync()
        s.wait_managed(fixed)
        dialog = s.create_window("dialog", 300, 200, transient=normal)
        s.settle(0.5)
        maxed = {"_NET_WM_STATE_MAXIMIZED_VERT",
                 "_NET_WM_STATE_MAXIMIZED_HORZ"}
        self.assertTrue(maxed <= s.net_state(normal))
        wx, wy, ww, wh = s.workarea()
        self.assertEqual(s.root_geometry(s.frame_of(normal))[2], ww)
        self.assertFalse(maxed & s.net_state(fixed),
                         "a window that cannot be resized claims to be "
                         "maximized")
        self.assertEqual(s.root_geometry(fixed)[2:], (400, 300))
        self.assertFalse(maxed & s.net_state(dialog))


if __name__ == "__main__":
    unittest.main()

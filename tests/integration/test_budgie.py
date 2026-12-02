"""Budgie mode: D-Bus services with observable outcomes, Budgie settings
as the authority, shortcuts with one owner per key."""

import os
import time
import unittest

from Xlib import X
from Xlib.error import BadDrawable, BadPixmap

from obtest import SessionTest, wait_for

SHELL = ("org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell")
BUDGIEWM = ("org.budgie_desktop.BudgieWM", "/org/budgie_desktop/BudgieWM",
            "org.budgie_desktop.BudgieWM")


def V(fmt, *args):
    from gi.repository import GLib
    return GLib.Variant(fmt, args)


def got_delete(s, win, timeout=4):
    end = time.time() + timeout
    while time.time() < end:
        while s.d.pending_events():
            e = s.d.next_event()
            if (e.type == X.ClientMessage and e.window.id == win.id and
                    e.data[1][0] == s.atom("WM_DELETE_WINDOW")):
                return True
        time.sleep(0.05)
    return False


class BudgieServices(SessionTest):
    budgie = True

    def test_switcher_protocol_compatibility(self):
        from gi.repository import Gio

        s = self.s
        switcher = "org.budgie_desktop.TabSwitcher"
        path = "/org/budgie_desktop/TabSwitcher"
        dbus = ("org.freedesktop.DBus", "/org/freedesktop/DBus",
                "org.freedesktop.DBus")
        schema = "org.gnome.desktop.wm.keybindings"

        s.gsettings_set(schema, "switch-applications", "[]")
        s.gsettings_set(schema, "switch-windows", "['<Alt>Tab']")
        first = s.create_window("First")
        second = s.create_window("Second")
        calls = []

        def show_switcher(connection, sender, object_path, interface, method,
                          args, invocation):
            calls.append(args.unpack())
            invocation.return_value(V("()"))

        def register(signature):
            xml = (f'<node><interface name="{switcher}">'
                   '<method name="ShowSwitcher">'
                   f'<arg type="{signature}" direction="in"/>'
                   '</method></interface></node>')
            interface = Gio.DBusNodeInfo.new_for_xml(xml).interfaces[0]
            registration = s.bus().register_object(path, interface,
                                                   show_switcher, None, None)
            result = s.call(*dbus, "RequestName", V("(su)", switcher, 0),
                            "(u)").unpack()[0]
            self.assertEqual(result, 1)
            return registration

        def modern_call_received():
            s.xdotool("key", "alt+Tab").check_returncode()
            s.pump()
            return bool(calls)

        modern = register("b")
        wait_for(modern_call_received, timeout=10, what="native switcher call")
        self.assertTrue(all(args == (False,) for args in calls))

        s.call(*dbus, "ReleaseName", V("(s)", switcher))
        s.bus().unregister_object(modern)
        register("u")
        # Service changes trigger a debounced rebind. Give the reload a
        # chance to finish while servicing the daemon's D-Bus requests.
        s.pump(0.5)
        call_count = len(calls)
        s.activate(second)
        s.xdotool("key", "alt+Tab").check_returncode()
        wait_for(lambda: s.active_window() == first.id, what="fallback focus cycle")
        s.pump()
        self.assertEqual(len(calls), call_count)

    def test_services_registered(self):
        s = self.s
        for name in ("org.gnome.Shell", "org.budgie_desktop.BudgieWM",
                     "org.gnome.Mutter.DisplayConfig",
                     "org.buddiesofbudgie.BudgieScreenshot"):
            wait_for(lambda: s.dbus_has_owner(name), what=name)
        # only the implemented members are exported
        xml = s.call("org.gnome.Shell", "/org/gnome/Shell",
                     "org.freedesktop.DBus.Introspectable", "Introspect",
                     None, "(s)").unpack()[0]
        self.assertIn("GrabAccelerators", xml)
        self.assertNotIn("FocusSearch", xml)
        self.assertNotIn("Eval", xml)

    def test_workspaces_via_budgiewm(self):
        s = self.s
        n0 = s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0]
        idx = s.call(*BUDGIEWM, "AppendNewWorkspace", V("(u)", 0),
                     "(i)").unpack()[0]
        self.assertEqual(idx, n0)
        wait_for(lambda: s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0] == n0 + 1,
                 what="a new workspace")
        wait_for(lambda: s.gsettings_get("org.gnome.desktop.wm.preferences",
                                         "num-workspaces") == str(n0 + 1),
                 what="num-workspaces written")
        # a window on the second workspace moves to the first when the
        # second is removed
        w = s.create_window("ws1", 300, 200)
        s.client_message(w, "_NET_WM_DESKTOP", [1, 2])
        wait_for(lambda: s.prop(w, "_NET_WM_DESKTOP") == [1],
                 what="the window on the second workspace")
        s.call(*BUDGIEWM, "RemoveWorkspaceByIndex", V("(iu)", 1, 0))
        wait_for(lambda: s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0] == n0,
                 what="workspace removal")
        self.assertEqual(s.prop(w, "_NET_WM_DESKTOP"), [0])
        # budgie-wm caps workspaces at 8
        for _ in range(10):
            last = s.call(*BUDGIEWM, "AppendNewWorkspace", V("(u)", 0),
                          "(i)").unpack()[0]
        self.assertEqual(last, -1)
        self.assertEqual(s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0], 8)

    def test_num_workspaces_setting(self):
        s = self.s
        s.gsettings_set("org.gnome.desktop.wm.preferences", "num-workspaces",
                        "3")
        wait_for(lambda: s.root_prop("_NET_NUMBER_OF_DESKTOPS")[0] == 3,
                 what="num-workspaces applied")

    def test_store_restore_focus(self):
        s = self.s
        a = s.create_window("A", 300, 200)
        b = s.create_window("B", 300, 200)
        s.activate(a)
        s.call(*BUDGIEWM, "StoreFocused")
        s.activate(b)
        self.assertEqual(s.active_window(), b.id)
        s.call(*BUDGIEWM, "RestoreFocused")
        wait_for(lambda: s.active_window() == a.id, what="restored focus")

    def test_accelerators(self):
        from gi.repository import Gio
        s = self.s
        got = []
        s.bus().signal_subscribe("org.gnome.Shell", "org.gnome.Shell",
                                 "AcceleratorActivated", "/org/gnome/Shell",
                                 None, Gio.DBusSignalFlags.NONE,
                                 lambda *a: got.append(a[5].unpack()))
        action = s.call(*SHELL, "GrabAccelerator",
                        V("(suu)", "<Super>F7", 0, 0), "(u)").unpack()[0]
        self.assertGreater(action, 0)
        # several at once; a key the window manager uses is refused (0)
        actions = s.call(*SHELL, "GrabAccelerators",
                         V("(a(suu))", [("XF86AudioMute", 0, 0),
                                        ("<Super>d", 0, 0),
                                        ("<Super>F7", 0, 0)]),
                         "(au)").unpack()[0]
        self.assertGreater(actions[0], 0)
        self.assertEqual(actions[1], 0, "a WM shortcut was given away")
        self.assertEqual(actions[2], 0, "the same key was granted twice")
        s.settle(0.3)
        s.xdotool("key", "super+F7")
        end = time.time() + 3
        while time.time() < end and not got:
            s.pump(0.1)
        self.assertTrue(got, "AcceleratorActivated not emitted")
        self.assertEqual(got[0][0], action)
        self.assertIn("timestamp", got[0][1])
        # a different client may not ungrab it
        r = s.run(["gdbus", "call", "--session", "--dest", "org.gnome.Shell",
                   "--object-path", "/org/gnome/Shell", "--method",
                   "org.gnome.Shell.UngrabAccelerator", str(action)])
        self.assertIn("false", r.stdout)
        # the owner can
        self.assertTrue(s.call(*SHELL, "UngrabAccelerator",
                               V("(u)", action), "(b)").unpack()[0])

    def test_raw_keycode_accelerator(self):
        # "0x.." names a keycode, not a keysym: keycode 0xb7 exists even
        # though the keyboard has no keysym 0xb7 (periodcentered)
        s = self.s
        action = s.call(*SHELL, "GrabAccelerator",
                        V("(suu)", "<Super>0xb7", 0, 0), "(u)").unpack()[0]
        self.assertGreater(action, 0, "a raw keycode accelerator was refused")
        # a keycode beyond the display's range is refused
        action = s.call(*SHELL, "GrabAccelerator",
                        V("(suu)", "<Super>0x100", 0, 0), "(u)").unpack()[0]
        self.assertEqual(action, 0, "an impossible keycode was granted")

    def test_accelerators_released_when_client_leaves(self):
        s = self.s
        # gdbus call disconnects right after the call: its grab is released
        r = s.run(["gdbus", "call", "--session", "--dest", "org.gnome.Shell",
                   "--object-path", "/org/gnome/Shell", "--method",
                   "org.gnome.Shell.GrabAccelerator", "<Super>F8", "0", "0"])
        self.assertNotIn("(uint32 0,)", r.stdout)
        s.settle(0.5)
        action = s.call(*SHELL, "GrabAccelerator",
                        V("(suu)", "<Super>F8", 0, 0), "(u)").unpack()[0]
        self.assertGreater(action, 0, "a departed client kept its key")

    def test_show_osd_without_budgie_osd(self):
        s = self.s
        from gi.repository import GLib
        s.call(*SHELL, "ShowOSD",
               V("(a{sv})", {"icon": GLib.Variant(
                   "s", "audio-volume-high-symbolic")}))
        self.assertTrue(s.wm_alive())

    def test_end_session_dialog_fallback(self):
        from gi.repository import Gio
        s = self.s
        got = []
        s.bus().signal_subscribe(None, "org.gnome.SessionManager.EndSessionDialog",
                                 None, "/org/gnome/SessionManager/EndSessionDialog",
                                 None, Gio.DBusSignalFlags.NONE,
                                 lambda *a: got.append(a[4]))
        s.call("org.gnome.Shell", "/org/gnome/SessionManager/EndSessionDialog",
               "org.gnome.SessionManager.EndSessionDialog", "Open",
               V("(uuuao)", 0, 0, 60, []))
        # without budgie-daemon a GTK dialog asks the user
        r = wait_for(lambda: s.xdotool("search", "--name", "^End Session$")
                     .stdout.strip(), what="fallback dialog")
        s.screenshot("end-session")
        s.call("org.gnome.Shell", "/org/gnome/SessionManager/EndSessionDialog",
               "org.gnome.SessionManager.EndSessionDialog", "Close")
        end = time.time() + 3
        while time.time() < end and "Closed" not in got:
            s.pump(0.1)
        self.assertIn("Closed", got)

    def test_screenshot_service(self):
        s = self.s
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "Screenshot", V("(bbs)", False, False, "obtest-shot"),
                          "(bs)").unpack()
        self.assertTrue(ok)
        self.assertTrue(os.path.exists(used), used)
        import gi
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import GdkPixbuf
        pb = GdkPixbuf.Pixbuf.new_from_file(used)
        self.assertEqual((pb.get_width(), pb.get_height()),
                         (s.d.screen().width_in_pixels,
                          s.d.screen().height_in_pixels))
        # the pixels are the screen's
        px = pb.get_pixels()
        stride, n = pb.get_rowstride(), pb.get_n_channels()
        for x, y in ((5, 5), (pb.get_width() // 2, pb.get_height() // 2)):
            raw = s.root.get_image(x, y, 1, 1, X.ZPixmap, 0xffffffff).data
            want = (raw[2], raw[1], raw[0])          # BGRX
            off = y * stride + x * n
            self.assertEqual(tuple(px[off:off + 3]), want, (x, y))
        os.unlink(used)
        w = s.create_window("shot", 320, 200)
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "ScreenshotWindow",
                          V("(bbbs)", False, False, False, "obtest-win"),
                          "(bs)").unpack()
        pb = GdkPixbuf.Pixbuf.new_from_file(used)
        self.assertEqual((pb.get_width(), pb.get_height()), (320, 200))
        os.unlink(used)


class BudgieSettings(SessionTest):
    budgie = True

    def test_color_scheme_dark_titlebars(self):
        # Budgie's dark theme switch sets color-scheme (budgie-daemon);
        # like the stock window manager, title bars then use the theme's
        # dark variant
        s = self.s
        iface = "org.gnome.desktop.interface"
        w = s.create_window("scheme", 400, 240)

        def title_luma():
            x, y, ww, hh = s.visible_geometry(w)
            raw = s.root.get_image(x + 40, y + 6, 1, 1, X.ZPixmap,
                                   0xffffffff).data
            return (raw[0] + raw[1] + raw[2]) / 3
        s.gsettings_set(iface, "color-scheme", "'default'")
        wait_for(lambda: title_luma() > 150, what="a light title bar")
        s.gsettings_set(iface, "color-scheme", "'prefer-dark'")
        wait_for(lambda: title_luma() < 100, what="a dark title bar")
        s.gsettings_set(iface, "color-scheme", "'prefer-light'")
        wait_for(lambda: title_luma() > 150, what="a light title bar again")

    def test_titlebar_font_setting(self):
        s = self.s
        w = s.create_window("font", 400, 240)
        top = s.extents(w)[2]
        s.gsettings_set("org.gnome.desktop.wm.preferences",
                        "titlebar-uses-system-font", "false")
        s.gsettings_set("org.gnome.desktop.wm.preferences", "titlebar-font",
                        "'Sans Bold 22'")
        wait_for(lambda: s.extents(w)[2] > top, what="taller titlebar")

    def test_shortcut_setting_overrides_rcxml(self):
        s = self.s
        # rc.xml binds W-F12 to Execute; the setting takes the key over
        s.gsettings_set("org.gnome.desktop.wm.keybindings",
                        "switch-to-workspace-3", "['<Super>F12']")
        s.settle(1.0)  # reconfigure
        s.xdotool("key", "super+F12")
        wait_for(lambda: s.root_prop("_NET_CURRENT_DESKTOP")[0] == 2,
                 what="workspace 3 via the setting")
        # and a WM action setting
        w = s.create_window("close key", 300, 200)
        s.gsettings_set("org.gnome.desktop.wm.keybindings", "close",
                        "['<Alt>F9']")
        s.settle(1.0)
        s.activate(w)
        s.xdotool("key", "alt+F9")
        self.assertTrue(got_delete(s, w), "close shortcut setting not used")

    def test_edge_tiling_setting(self):
        s = self.s
        s.gsettings_set("org.gnome.mutter", "edge-tiling", "true")
        w = s.create_window("tile", 400, 240)
        vx, vy, vw, vh = s.visible_geometry(w)
        s.xdotool("mousemove", vx + 100, vy + 12, "mousedown", 1)
        for x in range(vx + 100, -1, -40):
            s.xdotool("mousemove", max(x, 0), vy + 12)
            time.sleep(0.02)
        s.xdotool("mousemove", 0, 300)
        time.sleep(0.3)
        s.screenshot("tile-preview")
        s.xdotool("mouseup", 1)
        s.settle(0.6)
        wa = s.workarea()
        self.assertEqual(s.visible_geometry(w),
                         (wa[0], wa[1], wa[2] // 2, wa[3]))

    def test_attach_modal_dialogs(self):
        from Xlib import Xatom
        s = self.s
        s.gsettings_set("org.gnome.mutter", "attach-modal-dialogs", "true")
        parent = s.create_window("attach parent", 600, 400)
        dlg = s.create_window("attached", 200, 100, transient=parent,
                              type_atom="_NET_WM_WINDOW_TYPE_DIALOG",
                              map=False)
        dlg.change_property(s.atom("_NET_WM_STATE"), Xatom.ATOM, 32,
                            [s.atom("_NET_WM_STATE_MODAL")])
        dlg.map()
        s.wait_managed(dlg)
        px, py, pw, ph = s.visible_geometry(parent)
        dx, dy, dw, dh = s.visible_geometry(dlg)
        self.assertEqual(dx, px + (pw - dw) // 2, "not centred on the parent")
        self.assertEqual(dy, py + s.extents(parent)[2],
                         "not attached below the parent's titlebar")
        # moving the parent moves the dialog
        s.client_message(parent, "_NET_MOVERESIZE_WINDOW",
                         [(1 << 8) | (1 << 9) | 1, px + 50, py + 30, 0, 0])
        s.settle(0.6)
        self.assertEqual(s.visible_geometry(dlg)[:2], (dx + 50, dy + 30))

    def test_center_new_windows(self):
        s = self.s
        s.gsettings_set("org.gnome.mutter", "center-new-windows", "true")
        w = s.create_window("centered", 400, 240)
        vx, vy, vw, vh = s.visible_geometry(w)
        wa = s.workarea()
        self.assertAlmostEqual(vx + vw / 2, wa[0] + wa[2] / 2, delta=1)
        self.assertAlmostEqual(vy + vh / 2, wa[1] + wa[3] / 2, delta=1)

    def test_button_layout_setting(self):
        s = self.s
        w = s.create_window("layout", 400, 240)
        before = s.screenshot("layout-before")
        s.gsettings_set("org.gnome.desktop.wm.preferences", "button-layout",
                        "'close,minimize:'")
        s.settle(0.8)
        after = s.screenshot("layout-after")
        r = s.run(["compare", "-metric", "AE", before, after, "null:"])
        self.assertGreater(float((r.stderr or "0").split()[0]), 100)



def root_pixmap_pixel(s, x, y):
    """(r, g, b) of the desktop background pixmap at (x, y), or None."""
    pid = s.root_prop("_XROOTPMAP_ID")
    if not pid:
        return None
    pix = s.d.create_resource_object("pixmap", pid[0])
    try:
        raw = pix.get_image(x, y, 1, 1, X.ZPixmap, 0xffffffff).data
    except (BadDrawable, BadPixmap):
        return None     # replaced by a newer wallpaper meanwhile; retry
    return (raw[2], raw[1], raw[0])


def mappings(pid):
    # the pathname is the sixth field and may contain spaces, e.g.
    # "/SYSV00000000 (deleted)" for a removed shared memory segment
    with open("/proc/%d/maps" % pid) as f:
        return [p[5].strip() for p in (l.split(maxsplit=5) for l in f)
                if len(p) == 6]


def shm_mappings(pid):
    """[(pathname, size in kB)] of System V shared memory mappings."""
    out = []
    with open("/proc/%d/maps" % pid) as f:
        for l in f:
            p = l.split(maxsplit=5)
            if len(p) == 6 and p[5].startswith("/SYSV"):
                a, b = (int(x, 16) for x in p[0].split("-"))
                out.append((p[5].strip(), (b - a) // 1024))
    return out


class BudgieBackgroundAndMemory(SessionTest):
    budgie = True

    def test_background_color_and_picture(self):
        s = self.s
        bg = "org.gnome.desktop.background"
        s.gsettings_set(bg, "picture-options", "'none'")
        s.gsettings_set(bg, "color-shading-type", "'solid'")
        s.gsettings_set(bg, "primary-color", "'#123456'")
        wait_for(lambda: root_pixmap_pixel(s, 100, 100) == (0x12, 0x34, 0x56),
                 what="the solid background colour")
        import gi
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import GdkPixbuf
        path = os.path.join(s.tmp, "wallpaper.png")
        pb = GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB, False, 8, 32, 32)
        pb.fill(0xc81e32ff)
        pb.savev(path, "png", [], [])
        # Budgie's dark theme sets color-scheme to prefer-dark, and Budgie
        # leaves picture-uri-dark at GNOME's (often missing) default: the
        # stock window manager draws picture-uri, so must we
        s.gsettings_set("org.gnome.desktop.interface", "color-scheme",
                        "'prefer-dark'")
        s.gsettings_set(bg, "picture-uri-dark",
                        "'file:///nonexistent/obtest-dark.png'")
        s.gsettings_set(bg, "picture-uri", "'file://%s'" % path)
        s.gsettings_set(bg, "picture-options", "'stretched'")
        wait_for(lambda: root_pixmap_pixel(s, 300, 200) == (0xc8, 0x1e, 0x32),
                 what="the background picture")

    def test_no_gl_stack_or_lingering_shared_memory(self):
        # The window manager draws nothing with OpenGL: GDK's GLX setup
        # mapped Mesa and LLVM (~50 MB).  Wallpaper and screenshots went
        # through cairo-xlib, which kept MIT-SHM segments of screen size.
        s = self.s
        bg = "org.gnome.desktop.background"
        # a missing picture used to pop up an error dialog on every
        # background change (and that dialog's drawing a shared memory pool)
        s.gsettings_set(bg, "picture-uri",
                        "'file:///nonexistent/obtest-wallpaper.png'")
        s.gsettings_set(bg, "picture-options", "'zoom'")
        s.settle(0.5)
        s.gsettings_set(bg, "primary-color", "'#203040'")
        s.settle(0.5)
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "Screenshot", V("(bbs)", False, False, "obtest-mem"),
                          "(bs)").unpack()
        self.assertTrue(ok)
        os.unlink(used)
        s.settle(0.5)
        maps = mappings(s.wm.pid)
        # (libepoxy itself is linked by GTK and loads GL only on demand)
        for lib in ("libGL.so", "libGLX", "libEGL", "libLLVM", "libgallium"):
            self.assertFalse([m for m in maps if lib in m],
                             "%s is mapped into the window manager" % lib)
        shm = shm_mappings(s.wm.pid)
        if shm:
            log = os.path.join(s.logdir, "wm.log")
            tail = open(log).read()[-3000:] if os.path.exists(log) else ""
            self.fail("shared memory left mapped: %s\nwindow manager log:\n%s"
                      % (shm, tail))



class BudgieScreenshotScaled(SessionTest):
    budgie = True

    def test_screenshots_at_scale_2(self):
        # GDK works in logical pixels at scale 2, X in physical ones: a
        # full screenshot is the whole screen and a window screenshot the
        # window's physical size
        from test_decor import XSettings
        import gi
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import GdkPixbuf
        s = self.s
        w = s.create_window("scaled shot", 320, 200)
        top = s.extents(w)[2]
        xs = XSettings(s)
        xs.set("Gdk/WindowScalingFactor", "2")
        wait_for(lambda: s.extents(w)[2] >= 2 * top - 4,
                 what="the window manager at scale 2")
        sw = s.d.screen().width_in_pixels
        sh = s.d.screen().height_in_pixels
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "Screenshot", V("(bbs)", False, False, "obtest-s2"),
                          "(bs)").unpack()
        self.assertTrue(ok)
        pb = GdkPixbuf.Pixbuf.new_from_file(used)
        self.assertEqual((pb.get_width(), pb.get_height()), (sw, sh))
        os.unlink(used)
        s.activate(w)
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "ScreenshotWindow",
                          V("(bbbs)", False, False, False, "obtest-w2"),
                          "(bs)").unpack()
        self.assertTrue(ok)
        pb = GdkPixbuf.Pixbuf.new_from_file(used)
        self.assertEqual((pb.get_width(), pb.get_height()), (320, 200))
        os.unlink(used)
        # an area in logical pixels covers twice as many physical ones
        ok, used = s.call("org.buddiesofbudgie.BudgieScreenshot",
                          "/org/buddiesofbudgie/Screenshot",
                          "org.buddiesofbudgie.BudgieScreenshot",
                          "ScreenshotArea",
                          V("(iiiibbs)", 10, 10, 100, 50, False, False,
                            "obtest-a2"), "(bs)").unpack()
        self.assertTrue(ok)
        pb = GdkPixbuf.Pixbuf.new_from_file(used)
        self.assertEqual((pb.get_width(), pb.get_height()), (200, 100))
        os.unlink(used)


if __name__ == "__main__":
    unittest.main()

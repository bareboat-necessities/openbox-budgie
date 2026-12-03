"""Integration test harness for Openbox Budgie.

Every test runs in an isolated session: a private Xvfb server, a private
D-Bus session bus, a temporary HOME/XDG directories and (in Budgie mode) a
private dconf database.  The developer's own desktop is never touched.

Environment:
  OB_BUDGIE_WM       the window manager to test (default: openbox-budgie
                     on $PATH, i.e. the installed package)
  OB_BUDGIE_PROBE    openbox-budgie-decor-probe (default: next to the WM
                     in the build tree, else the installed helper)
  OB_TEST_ARTIFACTS  directory for logs and screenshots
"""

import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

from Xlib import X, Xatom, display, protocol
from Xlib.error import BadWindow

HERE = os.path.dirname(os.path.abspath(__file__))
ARTIFACTS = os.environ.get("OB_TEST_ARTIFACTS",
                           os.path.join(tempfile.gettempdir(),
                                        "openbox-budgie-test-artifacts"))
os.makedirs(ARTIFACTS, exist_ok=True)


def find_wm():
    wm = os.environ.get("OB_BUDGIE_WM")
    if wm:
        return os.path.abspath(wm)
    found = shutil.which("openbox-budgie")
    if not found:
        raise RuntimeError("openbox-budgie not found; set OB_BUDGIE_WM")
    return found


def find_probe():
    p = os.environ.get("OB_BUDGIE_PROBE")
    if p:
        return p
    wm = find_wm()
    cand = os.path.join(os.path.dirname(os.path.dirname(wm)), "tools",
                        "decor-probe", "openbox-budgie-decor-probe")
    if os.path.exists(cand):
        return cand
    for d in ("/usr/libexec/openbox-budgie",):
        cand = os.path.join(d, "openbox-budgie-decor-probe")
        if os.path.exists(cand):
            return cand
    raise RuntimeError("openbox-budgie-decor-probe not found")


def wait_for(pred, timeout=5.0, interval=0.05, what="condition"):
    end = time.time() + timeout
    last = None
    while time.time() < end:
        try:
            last = pred()
            if last:
                return last
        except BadWindow:
            pass
        time.sleep(interval)
    raise AssertionError("timed out waiting for %s (last=%r)" % (what, last))


def poll(pred, timeout=3.0, interval=0.05):
    """Like wait_for, but returns False on timeout instead of failing: for
    helpers whose callers assert the outcome themselves."""
    try:
        return wait_for(pred, timeout, interval)
    except AssertionError:
        return False


TEST_RC = """<?xml version="1.0" encoding="UTF-8"?>
<openbox_config xmlns="http://openbox.org/3.4/rc">
  <focus><focusNew>yes</focusNew><followMouse>no</followMouse></focus>
  <placement><policy>Smart</policy></placement>
  <theme>
    <buttonLayout>menu:minimize,maximize,close</buttonLayout>
    <animateIconify>no</animateIconify>
  </theme>
  <desktops><number>4</number></desktops>
  <resize><drawContents>yes</drawContents><edgeTiling>yes</edgeTiling></resize>
  <compositor><command></command></compositor>
  <keyboard>
    <keybind key="A-F4"><action name="Close"/></keybind>
    <keybind key="W-d"><action name="ToggleShowDesktop"/></keybind>
    <keybind key="W-F12"><action name="Execute"><command>sh -c 'env &gt; "$HOME/child-env"'</command></action></keybind>
  </keyboard>
  <mouse>
    <dragThreshold>1</dragThreshold>
    <doubleClickTime>500</doubleClickTime>
    <context name="Frame">
      <mousebind button="A-Left" action="Drag"><action name="Move"/></mousebind>
    </context>
    <context name="Titlebar">
      <mousebind button="Left" action="Press"><action name="Focus"/><action name="Raise"/></mousebind>
      <mousebind button="Left" action="Drag"><action name="Move"/></mousebind>
      <mousebind button="Left" action="DoubleClick"><action name="ToggleMaximize"/></mousebind>
      <mousebind button="Right" action="Press"><action name="Focus"/><action name="Raise"/><action name="BudgieWindowMenu"/></mousebind>
    </context>
    <context name="Top"><mousebind button="Left" action="Drag"><action name="Resize"/></mousebind></context>
    <context name="Left"><mousebind button="Left" action="Drag"><action name="Resize"/></mousebind></context>
    <context name="Right"><mousebind button="Left" action="Drag"><action name="Resize"/></mousebind></context>
    <context name="Bottom"><mousebind button="Left" action="Drag"><action name="Resize"/></mousebind></context>
    <context name="BRCorner"><mousebind button="Left" action="Drag"><action name="Resize"/></mousebind></context>
    <context name="Client">
      <mousebind button="Left" action="Press"><action name="Focus"/><action name="Raise"/></mousebind>
    </context>
    <context name="Close"><mousebind button="Left" action="Click"><action name="Close"/></mousebind></context>
    <context name="Maximize"><mousebind button="Left" action="Click"><action name="ToggleMaximize"/></mousebind></context>
    <context name="Iconify"><mousebind button="Left" action="Click"><action name="Iconify"/></mousebind></context>
    <context name="Root">
      <mousebind button="Right" action="Press"><action name="ShowMenu"><menu>root-menu</menu></action></mousebind>
    </context>
  </mouse>
  <menu><file>menu.xml</file></menu>
</openbox_config>
"""

TEST_MENU = """<?xml version="1.0" encoding="UTF-8"?>
<openbox_menu xmlns="http://openbox.org/3.4/menu">
<menu id="pipe" label="Pipe" execute="sh %(pipe)s"/>
<menu id="root-menu" label="Root">
  <item label="_Marker"><action name="Execute"><command>touch %(marker)s</command></action></item>
  <menu id="pipe"/>
  <separator label="Header"/>
  <item label="Other"/>
</menu>
</openbox_menu>
"""


class Session:
    """An isolated X11 + D-Bus session with the window manager running."""

    def __init__(self, name, budgie=False, composite=False,
                 screen="1280x800x24", extra_args=(), rc=None,
                 settings=None, xserver="xvfb"):
        self.name = name
        self.budgie = budgie
        self.composite = composite
        self.screen = screen
        self.extra_args = list(extra_args)
        self.rc = rc
        self.settings = settings or []
        self.xserver = xserver
        self.procs = []
        self.files = []
        self.tmp = tempfile.mkdtemp(prefix="obtest-")
        self.logdir = os.path.join(ARTIFACTS, name)
        os.makedirs(self.logdir, exist_ok=True)
        self.wm = None
        self.d = None

    # -- processes ----------------------------------------------------------
    def _spawn(self, argv, log, env=None, **kw):
        f = open(os.path.join(self.logdir, log), "ab")
        self.files.append(f)
        p = subprocess.Popen(argv, stdout=f, stderr=subprocess.STDOUT,
                             env=env or self.env, **kw)
        self.procs.append(p)
        return p

    def start(self):
        home = os.path.join(self.tmp, "home")
        for sub in ("home", "home/.config/openbox-budgie", "runtime",
                    "home/.cache", "home/.local/share"):
            os.makedirs(os.path.join(self.tmp, sub), exist_ok=True)
        os.chmod(os.path.join(self.tmp, "runtime"), 0o700)
        self.marker = os.path.join(self.tmp, "menu-marker")
        cfg = os.path.join(home, ".config", "openbox-budgie")
        with open(os.path.join(cfg, "rc.xml"), "w") as f:
            f.write(self.rc if self.rc is not None else TEST_RC)
        self.pipe_marker = os.path.join(self.tmp, "pipe-marker")
        pipe = os.path.join(self.tmp, "pipe.sh")
        with open(pipe, "w") as f:
            f.write("cat <<EOF\n<openbox_pipe_menu><item label=\"Piped\">"
                    "<action name=\"Execute\"><command>touch %s</command>"
                    "</action></item></openbox_pipe_menu>\nEOF\n"
                    % self.pipe_marker)
        with open(os.path.join(cfg, "menu.xml"), "w") as f:
            f.write(TEST_MENU % {"marker": self.marker, "pipe": pipe})

        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": home,
            "XDG_CONFIG_HOME": os.path.join(home, ".config"),
            "XDG_CACHE_HOME": os.path.join(home, ".cache"),
            "XDG_DATA_HOME": os.path.join(home, ".local", "share"),
            "XDG_RUNTIME_DIR": os.path.join(self.tmp, "runtime"),
            "LANG": "C.UTF-8",
            "GTK_THEME": "Adwaita",
            "NO_AT_BRIDGE": "1",
            "GDK_BACKEND": "x11",
        }
        for k in ("LD_LIBRARY_PATH", "ASAN_OPTIONS", "UBSAN_OPTIONS",
                  "LSAN_OPTIONS", "XDG_DATA_DIRS"):
            if k in os.environ:
                env[k] = os.environ[k]
        if self.budgie:
            env["XDG_CURRENT_DESKTOP"] = "Budgie:GNOME"
            env["GSETTINGS_BACKEND"] = "dconf"
        else:
            env["XDG_CURRENT_DESKTOP"] = "X-Generic"
            env["GSETTINGS_BACKEND"] = "memory"
        self.env = env

        # X server; -displayfd picks a free display
        r, w = os.pipe()
        xlog = open(os.path.join(self.logdir, "xserver.log"), "ab")
        self.files.append(xlog)
        if self.xserver == "dummy":
            # Xorg with the dummy driver: a real RandR mode list
            argv = ["Xorg", "-displayfd", str(w), "-config",
                    os.path.join(HERE, "xorg", "dummy.conf"), "-noreset",
                    "-nolisten", "tcp", "-logfile",
                    os.path.join(self.logdir, "Xorg.log")]
        else:
            argv = ["Xvfb", "-displayfd", str(w), "-screen", "0",
                    self.screen, "-nolisten", "tcp",
                    "+extension", "Composite", "+extension", "RANDR"]
        xs = subprocess.Popen(argv, pass_fds=(w,), stdout=xlog,
                              stderr=subprocess.STDOUT)
        self.procs.append(xs)
        os.close(w)
        num = b""
        while not num.endswith(b"\n"):
            c = os.read(r, 1)
            if not c:
                raise RuntimeError("the X server did not start")
            num += c
        os.close(r)
        env["DISPLAY"] = ":" + num.decode().strip()

        # private session bus
        bus = subprocess.run(["dbus-daemon", "--session", "--fork",
                              "--print-address=1", "--print-pid=1"],
                             env=env, capture_output=True, text=True,
                             check=True)
        addr, pid = bus.stdout.split()[:2]
        env["DBUS_SESSION_BUS_ADDRESS"] = addr
        self.bus_pid = int(pid)

        for schema, key, value in self.settings:
            self.gsettings_set(schema, key, value)

        self.d = display.Display(env["DISPLAY"])
        self.root = self.d.screen().root

        if self.composite:
            self.start_compositor()
        self.start_wm()
        return self

    def start_compositor(self, config="/dev/null"):
        if not shutil.which("picom"):
            raise unittest.SkipTest("picom is not installed")
        self.picom = self._spawn(["picom", "--backend", "xrender",
                                  "--config", config, "--no-fading-openclose"],
                                 "picom.log")
        wait_for(lambda: self.d.get_selection_owner(
                     self.d.intern_atom("_NET_WM_CM_S0")) != X.NONE,
                 what="compositor")

    def start_wm(self, args=None):
        argv = [find_wm(), "--sm-disable"] + (args or self.extra_args)
        if self.budgie and "--budgie" not in argv:
            argv.append("--budgie")
        if not self.budgie and "--no-budgie" not in argv:
            argv.append("--no-budgie")
        self.wm = self._spawn(argv, "wm.log")
        check = self.atom("_NET_SUPPORTING_WM_CHECK")

        def ready():
            if self.wm.poll() is not None:
                raise AssertionError("window manager exited with %s"
                                     % self.wm.returncode)
            p = self.root.get_full_property(check, Xatom.WINDOW)
            if not p:
                return False
            w = self.d.create_resource_object("window", p.value[0])
            name = w.get_full_property(self.atom("_NET_WM_NAME"),
                                       self.atom("UTF8_STRING"))
            # The WM announces its name before setting up the desktops.
            # This property is set after desktop setup and cleared on exit.
            return (name and name.value == b"Openbox Budgie"
                    and self.root_prop("_NET_SHOWING_DESKTOP") is not None)
        wait_for(ready, timeout=15, what="window manager startup")
        if self.budgie:
            wait_for(lambda: self.dbus_has_owner("org.gnome.Shell"),
                     timeout=10, what="org.gnome.Shell owner")
        time.sleep(0.3)

    def stop(self):
        try:
            self.screenshot("final")
        except Exception:
            pass
        if getattr(self, "_bus", None) is not None:
            try:
                self._bus.close_sync(None)
            except Exception:
                pass
            self._bus = None
        if self.d:
            try:
                self.d.close()
            except Exception:
                pass
        for p in reversed(self.procs):
            if p.poll() is None:
                p.send_signal(signal.SIGTERM)
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
        try:
            os.kill(self.bus_pid, signal.SIGTERM)
        except Exception:
            pass
        for f in self.files:
            f.close()
        shutil.rmtree(self.tmp, ignore_errors=True)

    def wm_alive(self):
        return self.wm.poll() is None

    # -- helpers --------------------------------------------------------------
    def atom(self, name):
        return self.d.intern_atom(name)

    def screenshot(self, tag):
        path = os.path.join(self.logdir, "%s.png" % tag)
        subprocess.run(["import", "-window", "root", path], env=self.env,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=20)
        return path

    def run(self, argv, **kw):
        return subprocess.run(argv, env=self.env, capture_output=True,
                              text=True, timeout=kw.pop("timeout", 30), **kw)

    def xdotool(self, *args):
        return self.run(["xdotool"] + [str(a) for a in args])

    def gsettings_set(self, schema, key, value):
        r = self.run(["gsettings", "set", schema, key, value])
        if r.returncode != 0:
            raise AssertionError("gsettings set %s %s: %s"
                                 % (schema, key, r.stderr))

    def gsettings_get(self, schema, key):
        return self.run(["gsettings", "get", schema, key]).stdout.strip()

    def gdbus_call(self, dest, path, method, *args, timeout=10):
        r = self.run(["gdbus", "call", "--session", "--dest", dest,
                      "--object-path", path, "--method", method]
                     + [str(a) for a in args], timeout=timeout)
        return r

    def bus(self):
        """A Gio connection to the private session bus (kept open)."""
        if getattr(self, "_bus", None) is None:
            import gi
            gi.require_version("Gio", "2.0")
            from gi.repository import Gio
            self._bus = Gio.DBusConnection.new_for_address_sync(
                self.env["DBUS_SESSION_BUS_ADDRESS"],
                Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT |
                Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
        return self._bus

    def call(self, dest, path, iface, method, params=None, reply=None,
             timeout=10000):
        from gi.repository import Gio, GLib
        return self.bus().call_sync(dest, path, iface, method, params,
                                    GLib.VariantType(reply) if reply else None,
                                    Gio.DBusCallFlags.NO_AUTO_START, timeout,
                                    None)

    def pump(self, seconds=0.2):
        from gi.repository import GLib
        ctx = GLib.MainContext.default()
        end = time.time() + seconds
        while time.time() < end:
            while ctx.pending():
                ctx.iteration(False)
            time.sleep(0.01)

    def dbus_has_owner(self, name):
        r = self.run(["gdbus", "call", "--session", "--dest",
                      "org.freedesktop.DBus", "--object-path",
                      "/org/freedesktop/DBus", "--method",
                      "org.freedesktop.DBus.NameHasOwner", name])
        return "true" in r.stdout

    def spawn_client(self, argv, log="client.log"):
        return self._spawn(argv, log)

    def python_client(self, script, *args, log=None):
        return self._spawn([sys.executable, os.path.join(HERE, "clients",
                                                         script)]
                           + [str(a) for a in args],
                           log or (script + ".log"))

    # -- X11 ------------------------------------------------------------------
    def create_window(self, title, w=400, h=300, x=0, y=0, transient=None,
                      undecorated=False, gtk_extents=None, type_atom=None,
                      min_size=None, max_size=None, map=True):
        win = self.root.create_window(x, y, w, h, 0, self.d.screen().root_depth,
                                      X.InputOutput, X.CopyFromParent,
                                      background_pixel=self.d.screen().white_pixel,
                                      event_mask=X.StructureNotifyMask |
                                      X.PropertyChangeMask |
                                      X.FocusChangeMask)
        win.set_wm_name(title)
        win.change_property(self.atom("_NET_WM_NAME"),
                            self.atom("UTF8_STRING"), 8, title.encode())
        win.set_wm_class("obtest", "ObTest")
        win.set_wm_protocols([self.atom("WM_DELETE_WINDOW")])
        hints = {"flags": 0}
        if min_size:
            hints["flags"] |= 16  # PMinSize
            hints["min_width"], hints["min_height"] = min_size
        if max_size:
            hints["flags"] |= 32  # PMaxSize
            hints["max_width"], hints["max_height"] = max_size
        if hints["flags"]:
            win.set_wm_normal_hints(hints)
        if transient is not None:
            win.set_wm_transient_for(transient)
        if undecorated:
            # _MOTIF_WM_HINTS: flags=decorations, decorations=0
            win.change_property(self.atom("_MOTIF_WM_HINTS"),
                                self.atom("_MOTIF_WM_HINTS"), 32,
                                [2, 0, 0, 0, 0])
        if gtk_extents is not None:
            win.change_property(self.atom("_GTK_FRAME_EXTENTS"),
                                Xatom.CARDINAL, 32, list(gtk_extents))
        if type_atom:
            win.change_property(self.atom("_NET_WM_WINDOW_TYPE"), Xatom.ATOM,
                                32, [self.atom(type_atom)])
        if map:
            win.map()
            self.d.sync()
            self.wait_managed(win)
        return win

    def wait_managed(self, win, timeout=5):
        wm_state = self.atom("WM_STATE")
        wait_for(lambda: win.get_full_property(wm_state, wm_state) is not None
                 and self.frame_of(win) is not None, timeout=timeout,
                 what="window to be managed")
        self.settle()

    def settle(self, t=0.25):
        self.d.sync()
        time.sleep(t)
        self.d.sync()

    def frame_of(self, win):
        tree = win.query_tree()
        if tree.parent == self.root:
            return None
        f = tree.parent
        while True:
            t = f.query_tree()
            if t.parent == self.root:
                return f
            f = t.parent

    def root_geometry(self, win):
        g = win.get_geometry()
        t = win.translate_coords(self.root, 0, 0)
        return (-t.x, -t.y, g.width, g.height)

    def prop(self, win, name, type_name=None):
        a = self.atom(name)
        p = win.get_full_property(a, self.atom(type_name) if type_name
                                  else X.AnyPropertyType)
        return list(p.value) if p else None

    def root_prop(self, name):
        return self.prop(self.root, name)

    def extents(self, win):
        return self.prop(win, "_NET_FRAME_EXTENTS")  # l, r, t, b

    def net_state(self, win):
        v = self.prop(win, "_NET_WM_STATE") or []
        return {self.d.get_atom_name(a) for a in v}

    def wm_state(self, win):
        v = self.prop(win, "WM_STATE")
        return v[0] if v else None

    def client_message(self, win, type_name, data, target=None):
        ev = protocol.event.ClientMessage(window=win,
                                          client_type=self.atom(type_name),
                                          data=(32, (list(data) + [0] * 5)[:5]))
        mask = X.SubstructureRedirectMask | X.SubstructureNotifyMask
        (target or self.root).send_event(ev, event_mask=mask)
        self.d.flush()

    def set_state(self, win, action, *props):
        # action: 0 remove, 1 add, 2 toggle
        atoms = [self.atom(p) for p in props] + [0, 0]
        self.client_message(win, "_NET_WM_STATE",
                            [action, atoms[0], atoms[1], 1, 0])
        # wait for the window manager to publish the new state (it may
        # refuse; the caller asserts the outcome)
        if action in (0, 1):
            poll(lambda: all((p in self.net_state(win)) == (action == 1)
                             for p in props))
        else:
            self.settle(0.4)
        self.settle(0.1)

    def activate(self, win):
        self.client_message(win, "_NET_ACTIVE_WINDOW", [2, X.CurrentTime, 0])
        # focus may go elsewhere (e.g. to a modal child); callers check
        poll(lambda: self.active_window() == win.id)
        self.settle(0.1)

    def active_window(self):
        v = self.root_prop("_NET_ACTIVE_WINDOW")
        return v[0] if v else None

    def workarea(self):
        v = self.root_prop("_NET_WORKAREA")
        return tuple(v[:4]) if v else None

    def stacking(self):
        return self.root_prop("_NET_CLIENT_LIST_STACKING") or []

    def visible_geometry(self, win):
        """The frame rectangle with its invisible GTK margins removed."""
        x, y, w, h = self.root_geometry(win)
        l, r, t, b = self.extents(win)
        x, y, w, h = x - l, y - t, w + l + r, h + t + b
        gtk = self.prop(win, "_GTK_FRAME_EXTENTS")
        if gtk is None:
            frame = self.frame_of(win)
            if frame is not None:
                gtk = self.prop(frame, "_GTK_FRAME_EXTENTS")
        if gtk:
            gl, gr, gt, gb = gtk
            return (x + gl, y + gt, w - gl - gr, h - gt - gb)
        return (x, y, w, h)

    # -- decoration geometry from the shared backend -------------------------
    def probe(self, cw, ch, composited=False):
        argv = [find_probe(), "--theme", "Adwaita", "--layout",
                "menu:minimize,maximize,close", "--client",
                "%dx%d" % (cw, ch)]
        if composited:
            argv.append("--composited")
        r = self.run(argv)
        if r.returncode != 0:
            raise AssertionError("decor probe failed: %s" % r.stderr)
        return {c["state"]: c for c in json.loads(r.stdout)["cases"]}


class SessionTest(unittest.TestCase):
    budgie = False
    composite = False
    settings = None
    rc = None
    xserver = "xvfb"

    def setUp(self):
        self.s = Session(self.id().split(".")[-2] + "." +
                         self.id().split(".")[-1],
                         budgie=self.budgie, composite=self.composite,
                         settings=self.settings, rc=self.rc,
                         xserver=self.xserver)
        try:
            self.s.start()
        except Exception:
            self.s.stop()
            raise

    def tearDown(self):
        alive = self.s.wm_alive()
        self.s.stop()
        self.assertTrue(alive, "the window manager crashed during the test")

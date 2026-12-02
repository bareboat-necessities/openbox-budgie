#!/usr/bin/python3
"""Start the installed "Budgie (Openbox Budgie)" session on a private Xvfb
and session bus, using the suite's session manager. Check that the session
is complete and ends cleanly.

Needs the openbox-budgie-session and budgie-desktop packages installed."""

from configparser import ConfigParser
import os
from pathlib import Path
import platform
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

from Xlib import X, Xatom, display

ARTIFACTS = os.environ.get("OB_TEST_ARTIFACTS",
                           os.path.join(tempfile.gettempdir(),
                                        "openbox-budgie-session-test"))


def wait_for(pred, timeout=30.0, what="condition"):
    end = time.time() + timeout
    last = None
    while time.time() < end:
        try:
            last = pred()
        except Exception as e:  # windows may vanish while we look
            last = e
            last = None
        if last:
            return last
        time.sleep(0.2)
    raise AssertionError("timed out waiting for %s" % what)


def live_processes(name):
    """PIDs of running (not zombie) processes called name; in containers
    exited orphans may stay unreaped zombies."""
    pids = []
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open("/proc/%s/stat" % pid) as f:
                stat = f.read()
        except OSError:
            continue
        comm = stat[stat.index("(") + 1:stat.rindex(")")]
        state = stat[stat.rindex(")") + 2]
        if comm == name and state != "Z":
            pids.append(int(pid))
    return pids


class BudgieSession(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        # every resource registers its cleanup as soon as it exists; class
        # cleanups also run when setUpClass fails half way
        os.makedirs(ARTIFACTS, exist_ok=True)
        cls.tmp = tempfile.mkdtemp(prefix="obsession-")
        cls.addClassCleanup(shutil.rmtree, cls.tmp, ignore_errors=True)
        home = os.path.join(cls.tmp, "home")
        runtime = os.path.join(cls.tmp, "runtime")
        os.makedirs(home)
        os.makedirs(runtime, mode=0o700)
        env = {
            "PATH": "/usr/local/bin:/usr/bin:/bin",
            "HOME": home,
            "XDG_RUNTIME_DIR": runtime,
            "XDG_CONFIG_HOME": os.path.join(home, ".config"),
            "XDG_CURRENT_DESKTOP": "Budgie:GNOME",
            "XDG_SESSION_DESKTOP": "openbox-budgie",
            "XDG_SESSION_TYPE": "x11",
            "LANG": "C.UTF-8",
            "NO_AT_BRIDGE": "1",
        }
        cls.env = env
        # The session manager needs a system bus (it aborts without one). Test
        # systems such as containers may not run one; start it (the test
        # runs as root, see debian/tests/control) and stop it afterwards.
        if not os.path.exists("/run/dbus/system_bus_socket"):
            os.makedirs("/run/dbus", exist_ok=True)
            system_bus = subprocess.Popen(
                ["dbus-daemon", "--system", "--nofork", "--nopidfile"])
            cls.addClassCleanup(cls.stop_system_bus, system_bus)
            wait_for(lambda: os.path.exists("/run/dbus/system_bus_socket"),
                     10, "the system bus")

        xlog = cls.log("xvfb.log")
        r, w = os.pipe()
        cls.xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen",
                                     "0", "1280x800x24", "-nolisten", "tcp"],
                                    pass_fds=(w,), stdout=xlog,
                                    stderr=subprocess.STDOUT)
        os.close(w)
        cls.addClassCleanup(cls.stop_process, cls.xvfb)
        try:
            num = b""
            while not num.endswith(b"\n"):
                c = os.read(r, 1)
                if not c:
                    raise RuntimeError("Xvfb did not start")
                num += c
        finally:
            os.close(r)
        env["DISPLAY"] = ":" + num.decode().strip()

        bus = subprocess.run(["dbus-daemon", "--session", "--fork",
                              "--print-address=1", "--print-pid=1"],
                             env=env, capture_output=True, text=True,
                             check=True, timeout=30)
        addr, pid = bus.stdout.split()[:2]
        env["DBUS_SESSION_BUS_ADDRESS"] = addr
        cls.addClassCleanup(cls.kill_pid, int(pid))

        slog = cls.log("session.log")
        cls.session = subprocess.Popen(["openbox-budgie-session"], env=env,
                                       stdout=slog, stderr=subprocess.STDOUT,
                                       start_new_session=True)
        cls.addClassCleanup(cls.stop_session)
        cls.addClassCleanup(cls.shot, "final")
        cls.d = display.Display(env["DISPLAY"])
        cls.addClassCleanup(cls.d.close)
        cls.root = cls.d.screen().root

    @classmethod
    def log(cls, name):
        f = open(os.path.join(ARTIFACTS, name), "ab")
        cls.addClassCleanup(f.close)
        return f

    @staticmethod
    def stop_process(p):
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(10)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(10)

    @staticmethod
    def kill_pid(pid):
        try:
            os.kill(pid, signal.SIGTERM)
        except ProcessLookupError:
            pass

    @classmethod
    def stop_system_bus(cls, p):
        cls.stop_process(p)
        try:
            os.unlink("/run/dbus/system_bus_socket")
        except FileNotFoundError:
            pass

    @classmethod
    def stop_session(cls):
        if cls.session.poll() is None:
            os.killpg(cls.session.pid, signal.SIGTERM)
            try:
                cls.session.wait(10)
            except subprocess.TimeoutExpired:
                os.killpg(cls.session.pid, signal.SIGKILL)
                cls.session.wait(10)

    @classmethod
    def shot(cls, tag):
        subprocess.run(["import", "-window", "root",
                        os.path.join(ARTIFACTS, tag + ".png")],
                       env=cls.env, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    def run_(self, argv):
        return subprocess.run(argv, env=self.env, capture_output=True,
                              text=True, timeout=30)

    def has_owner(self, name):
        r = self.run_(["gdbus", "call", "--session", "--dest",
                       "org.freedesktop.DBus", "--object-path",
                       "/org/freedesktop/DBus", "--method",
                       "org.freedesktop.DBus.NameHasOwner", name])
        return "true" in r.stdout

    def wm_name(self):
        a = self.d.intern_atom
        p = self.root.get_full_property(a("_NET_SUPPORTING_WM_CHECK"),
                                        Xatom.WINDOW)
        if not p:
            return None
        w = self.d.create_resource_object("window", p.value[0])
        n = w.get_full_property(a("_NET_WM_NAME"), a("UTF8_STRING"))
        return n.value.decode() if n else None

    def test_0_session_manager_and_components(self):
        suite = platform.freedesktop_os_release()["VERSION_CODENAME"]
        manager = {
            "bookworm": "gnome-session-binary",
            "trixie": "budgie-session-binary",
        }[suite]
        cmdline = Path(f"/proc/{self.session.pid}/cmdline")

        def session_running():
            args = cmdline.read_bytes().split(b"\0")
            return (f"/usr/libexec/{manager}".encode() in args
                    and b"--builtin" in args
                    and b"--session=org.openbox_budgie.BudgieSession" in args)

        wait_for(session_running, 60, f"{manager} to start the add-on session")
        sessions = Path("/usr/share/gnome-session/sessions")

        def components(name):
            config = ConfigParser(interpolation=None)
            with (sessions / f"{name}.session").open() as stream:
                config.read_file(stream)
            return config["GNOME Session"]["RequiredComponents"].split(";")

        stock = components("org.buddiesofbudgie.BudgieDesktop")
        stock[stock.index("org.buddiesofbudgie.BudgieWm")] = (
            "org.openbox_budgie.WindowManager"
        )
        self.assertCountEqual(stock, components("org.openbox_budgie.BudgieSession"))

    def test_1_window_manager_and_services(self):
        wait_for(lambda: self.wm_name() == "Openbox Budgie", 60,
                 "Openbox Budgie as the session's window manager")
        for name in ("org.gnome.SessionManager", "org.gnome.Shell",
                     "org.budgie_desktop.BudgieWM",
                     "org.gnome.Mutter.DisplayConfig"):
            wait_for(lambda: self.has_owner(name), 30, name)
        # budgie-wm must not be started as well
        r = self.run_(["pgrep", "-x", "budgie-wm"])
        self.assertNotEqual(r.returncode, 0, "budgie-wm is running too")

    def test_2_panel_and_daemon(self):
        for name in ("org.budgie_desktop.Panel", "org.budgie_desktop.Raven",
                     "org.budgie_desktop.TabSwitcher",
                     "org.budgie_desktop.MenuManager"):
            wait_for(lambda: self.has_owner(name), 60, name)
        a = self.d.intern_atom
        sw = self.d.screen().width_in_pixels
        sh = self.d.screen().height_in_pixels

        def reduced():
            p = self.root.get_full_property(a("_NET_WORKAREA"),
                                            Xatom.CARDINAL)
            return p and tuple(p.value[:4]) != (0, 0, sw, sh)
        wait_for(reduced, 60, "the panel's strut in the work area")
        self.shot("session")

    def test_3_workspaces_from_the_panel_side(self):
        n = self.root.get_full_property(
            self.d.intern_atom("_NET_NUMBER_OF_DESKTOPS"),
            Xatom.CARDINAL).value[0]
        r = self.run_(["gdbus", "call", "--session", "--dest",
                       "org.budgie_desktop.BudgieWM", "--object-path",
                       "/org/budgie_desktop/BudgieWM", "--method",
                       "org.budgie_desktop.BudgieWM.AppendNewWorkspace", "0"])
        self.assertIn("(%d,)" % n, r.stdout)
        wait_for(lambda: self.root.get_full_property(
            self.d.intern_atom("_NET_NUMBER_OF_DESKTOPS"),
            Xatom.CARDINAL).value[0] == n + 1, 10, "new workspace")

    def test_4_raven(self):
        r = self.run_(["gdbus", "call", "--session", "--dest",
                       "org.budgie_desktop.Raven", "--object-path",
                       "/org/budgie_desktop/Raven", "--method",
                       "org.budgie_desktop.Raven.Toggle"])
        self.assertEqual(r.returncode, 0, r.stderr)
        time.sleep(1.5)
        self.shot("raven")
        r = self.run_(["gdbus", "call", "--session", "--dest",
                       "org.budgie_desktop.Raven", "--object-path",
                       "/org/budgie_desktop/Raven", "--method",
                       "org.budgie_desktop.Raven.GetExpanded"])
        self.assertIn("true", r.stdout, "Raven did not open")

    def test_5_media_keys_registered(self):
        # gnome-settings-daemon registers its media keys with org.gnome.Shell
        # (our accelerator service); a second grab of one is refused
        def taken():
            r = self.run_(["gdbus", "call", "--session", "--dest",
                           "org.gnome.Shell", "--object-path",
                           "/org/gnome/Shell", "--method",
                           "org.gnome.Shell.GrabAccelerator",
                           "XF86AudioMute", "0", "0"])
            return "(uint32 0,)" in r.stdout
        wait_for(taken, 60, "gnome-settings-daemon media key grabs")

    def test_9_logout(self):
        # the session ends cleanly and takes the window manager with it
        r = self.run_(["gdbus", "call", "--session", "--dest",
                       "org.gnome.SessionManager", "--object-path",
                       "/org/gnome/SessionManager", "--method",
                       "org.gnome.SessionManager.Logout", "1"])
        self.assertEqual(r.returncode, 0, r.stderr)
        # 1 = no confirmation; the session manager exits successfully
        self.assertEqual(self.session.wait(60), 0, "the session failed")
        wait_for(lambda: not live_processes("openbox-budgie"), 30,
                 "the window manager to exit")


if __name__ == "__main__":
    unittest.main()

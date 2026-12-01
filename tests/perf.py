#!/usr/bin/python3
# Usage: python3 tests/perf.py /path/to/openbox /path/to/openbox-budgie
"""Rough performance comparison of two window managers in Xvfb: startup,
memory, idle CPU/wakeups, move/resize round trips.  Not a hardware
benchmark (see doc/TESTING.md)."""
import json
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time

from Xlib import X, Xatom, display


def proc_stat(pid):
    """(CPU seconds, RSS kB, context switches) of a process."""
    with open(f"/proc/{pid}/stat") as f:
        parts = f.read().rsplit(")", 1)[1].split()
    ticks = os.sysconf("SC_CLK_TCK")
    cpu = (int(parts[11]) + int(parts[12])) / ticks
    st = {}
    with open(f"/proc/{pid}/status") as f:
        for line in f:
            k, v = line.split(":", 1)
            st[k] = v.strip()
    return (cpu, int(st["VmRSS"].split()[0]),
            int(st["voluntary_ctxt_switches"]) +
            int(st["nonvoluntary_ctxt_switches"]))


def next_event(d, deadline):
    """The next X event, or None once the deadline has passed."""
    while not d.pending_events():
        left = deadline - time.monotonic()
        if left <= 0:
            return None
        select.select([d.fileno()], [], [], left)
    return d.next_event()


def stop(p):
    if p is not None and p.poll() is None:
        p.terminate()
        try:
            p.wait(10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait(10)


def wm_pid(parent):
    """The window manager: the child of dbus-run-session that is not the
    bus daemon."""
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        out = subprocess.run(["pgrep", "-P", str(parent)],
                             capture_output=True, text=True).stdout.split()
        for pid in out:
            try:
                exe = os.path.basename(os.readlink(f"/proc/{pid}/exe"))
                if exe != "dbus-daemon":
                    return int(pid)
            except OSError:
                pass
        time.sleep(0.1)
    raise RuntimeError("window manager process not found")


def measure(name, argv, tmp):
    xvfb = wm = d = wmlog = None
    try:
        r, w = os.pipe()
        xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0",
                                 "1920x1080x24", "-nolisten", "tcp"],
                                pass_fds=(w,), stderr=subprocess.DEVNULL)
        os.close(w)
        ready, _, _ = select.select([r], [], [], 20)
        num = os.read(r, 16).decode().strip() if ready else ""
        os.close(r)
        if not num:
            raise RuntimeError("Xvfb did not start")
        env = dict(os.environ, DISPLAY=":" + num, HOME=tmp,
                   XDG_CONFIG_HOME=tmp + "/cfg", XDG_CACHE_HOME=tmp + "/cache",
                   GTK_THEME="Adwaita", NO_AT_BRIDGE="1",
                   GSETTINGS_BACKEND="memory")
        env.pop("DBUS_SESSION_BUS_ADDRESS", None)
        d = display.Display(":" + num)
        root = d.screen().root
        check = d.intern_atom("_NET_SUPPORTING_WM_CHECK")

        t0 = time.monotonic()
        wmlog = open(os.path.join(tmp, "wm.log"), "w")
        wm = subprocess.Popen(["dbus-run-session", "--"] + argv, env=env,
                              stdout=subprocess.DEVNULL, stderr=wmlog)
        while root.get_full_property(check, Xatom.WINDOW) is None:
            if wm.poll() is not None or time.monotonic() - t0 > 20:
                raise RuntimeError(name + ": the window manager did not start")
            time.sleep(0.005)
        startup = time.monotonic() - t0
        time.sleep(1)
        pid = wm_pid(wm.pid)
        _, rss0, _ = proc_stat(pid)

        wins = []
        for i in range(20):
            win = root.create_window(50 + i * 20, 50 + i * 20, 400, 300, 0,
                                     X.CopyFromParent, X.InputOutput,
                                     X.CopyFromParent,
                                     background_pixel=0xffffff,
                                     event_mask=X.StructureNotifyMask)
            win.set_wm_name(f"perf window {i}")
            win.set_wm_class("perf", "Perf")
            win.map()
            wins.append(win)
        d.sync()
        time.sleep(3)
        _, rss20, _ = proc_stat(pid)

        c0, _, s0 = proc_stat(pid)
        time.sleep(20)
        c1, _, s1 = proc_stat(pid)

        win = wins[-1]
        while d.pending_events():
            d.next_event()

        def roundtrips(kind, n=300):
            cs0, _, _ = proc_stat(pid)
            t = time.monotonic()
            for i in range(n):
                if kind == "resize":
                    ww, hh = 400 + (i % 100) * 5, 300 + (i % 100) * 3
                    win.configure(width=ww, height=hh)
                else:
                    win.configure(x=100 + (i % 200) * 3, y=100 + (i % 100) * 2)
                d.flush()
                deadline = time.monotonic() + 2
                while True:
                    e = next_event(d, deadline)
                    if e is None:
                        raise RuntimeError(f"{name}: no ConfigureNotify for "
                                           f"{kind} {i} within 2 s")
                    if e.type == X.ConfigureNotify and e.window.id == win.id:
                        if kind != "resize" or (e.width, e.height) == (ww, hh):
                            break
            dt = time.monotonic() - t
            cs1, _, _ = proc_stat(pid)
            return dt / n * 1000, cs1 - cs0

        res_ms, res_cpu = roundtrips("resize")
        mov_ms, mov_cpu = roundtrips("move")
        return dict(wm=name, startup_s=round(startup, 3), rss_kb_idle=rss0,
                    rss_kb_20win=rss20, idle20s_cpu_s=round(c1 - c0, 3),
                    idle20s_ctx_switches=s1 - s0,
                    resize_ms_per_roundtrip=round(res_ms, 3),
                    resize300_cpu_s=round(res_cpu, 3),
                    move_ms_per_roundtrip=round(mov_ms, 3),
                    move300_cpu_s=round(mov_cpu, 3))
    finally:
        if d is not None:
            d.close()
        stop(wm)
        stop(xvfb)
        if wmlog is not None:
            wmlog.close()


def run(name, argv):
    tmp = tempfile.mkdtemp(prefix="obperf-")
    try:
        return measure(name, argv, tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: perf.py UPSTREAM_OPENBOX OPENBOX_BUDGIE")
    print(json.dumps([run("openbox 3.7 (upstream)", [sys.argv[1]]),
                      run("openbox-budgie", [sys.argv[2]])], indent=1))

#!/usr/bin/python3
# Usage: python3 tests/perf.py /path/to/openbox /path/to/openbox-budgie
"""Rough performance comparison of two window managers in Xvfb: startup,
memory, idle CPU/wakeups, move/resize round trips.  Not a hardware benchmark."""
import os, subprocess, sys, tempfile, time, json
from Xlib import X, display, Xatom

def proc_stat(pid):
    with open(f"/proc/{pid}/stat") as f:
        parts = f.read().rsplit(")", 1)[1].split()
    ticks = os.sysconf("SC_CLK_TCK")
    cpu = (int(parts[11]) + int(parts[12])) / ticks
    st = {}
    with open(f"/proc/{pid}/status") as f:
        for line in f:
            k, v = line.split(":", 1)
            st[k] = v.strip()
    return cpu, int(st["VmRSS"].split()[0]), int(st["voluntary_ctxt_switches"]) + int(st["nonvoluntary_ctxt_switches"])

def run(name, argv, env_extra):
    tmp = tempfile.mkdtemp()
    r, w = os.pipe()
    xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "1920x1080x24", "-nolisten", "tcp"],
                            pass_fds=(w,), stderr=subprocess.DEVNULL)
    os.close(w)
    num = os.read(r, 16).decode().strip(); os.close(r)
    env = dict(os.environ, DISPLAY=":" + num, HOME=tmp, XDG_CONFIG_HOME=tmp + "/cfg",
               XDG_CACHE_HOME=tmp + "/cache", GTK_THEME="Adwaita", NO_AT_BRIDGE="1",
               GSETTINGS_BACKEND="memory", **env_extra)
    env.pop("DBUS_SESSION_BUS_ADDRESS", None)
    d = display.Display(":" + num)
    root = d.screen().root
    check = d.intern_atom("_NET_SUPPORTING_WM_CHECK")
    t0 = time.monotonic()
    wm = subprocess.Popen(["dbus-run-session", "--"] + argv, env=env,
                          stdout=subprocess.DEVNULL, stderr=open(tmp + "/wm.log", "w"))
    while root.get_full_property(check, Xatom.WINDOW) is None:
        time.sleep(0.005)
        if time.monotonic() - t0 > 20: raise SystemExit(name + ": WM did not start")
    startup = time.monotonic() - t0
    time.sleep(1)
    # the WM process (child of dbus-run-session)
    pid = int(subprocess.check_output(["pgrep", "-P", str(wm.pid), "-n"]).split()[0])
    for _ in range(50):
        exe = os.readlink(f"/proc/{pid}/exe")
        if "dbus" not in exe: break
        time.sleep(0.1)
        pid = int(subprocess.check_output(["pgrep", "-P", str(wm.pid), "-n"]).split()[0])
    _, rss0, _ = proc_stat(pid)
    wins = []
    for i in range(20):
        w = root.create_window(50 + i * 20, 50 + i * 20, 400, 300, 0, X.CopyFromParent,
                               X.InputOutput, X.CopyFromParent, background_pixel=0xffffff,
                               event_mask=X.StructureNotifyMask)
        w.set_wm_name(f"perf window {i}")
        w.set_wm_class("perf", "Perf")
        w.map(); wins.append(w)
    d.sync(); time.sleep(3)
    _, rss20, _ = proc_stat(pid)
    # idle
    c0, _, s0 = proc_stat(pid)
    time.sleep(20)
    c1, _, s1 = proc_stat(pid)
    idle_cpu = c1 - c0; idle_sw = s1 - s0
    # resize/move round trips on the top window
    w = wins[-1]
    while d.pending_events(): d.next_event()
    def roundtrips(kind, n=300):
        cs0, _, _ = proc_stat(pid)
        t = time.monotonic()
        for i in range(n):
            if kind == "resize":
                ww, hh = 400 + (i % 100) * 5, 300 + (i % 100) * 3
                w.configure(width=ww, height=hh)
            else:
                ww = None
                w.configure(x=100 + (i % 200) * 3, y=100 + (i % 100) * 2)
            d.flush()
            deadline = time.monotonic() + 2
            while time.monotonic() < deadline:
                e = d.next_event()
                if e.type == X.ConfigureNotify and e.window.id == w.id:
                    if kind != "resize" or (e.width == ww and e.height == hh):
                        break
        dt = time.monotonic() - t
        cs1, _, _ = proc_stat(pid)
        return dt / n * 1000, (cs1 - cs0)
    res_ms, res_cpu = roundtrips("resize")
    mov_ms, mov_cpu = roundtrips("move")
    wm.terminate(); wm.wait(10); xvfb.terminate(); xvfb.wait()
    return dict(wm=name, startup_s=round(startup, 3), rss_kb_idle=rss0, rss_kb_20win=rss20,
                idle20s_cpu_s=round(idle_cpu, 3), idle20s_ctx_switches=idle_sw,
                resize_ms_per_roundtrip=round(res_ms, 3), resize300_cpu_s=round(res_cpu, 3),
                move_ms_per_roundtrip=round(mov_ms, 3), move300_cpu_s=round(mov_cpu, 3))

results = []
# usage: perf.py UPSTREAM_OPENBOX OPENBOX_BUDGIE
results.append(run("openbox 3.7 (upstream)", [sys.argv[1]], {}))
results.append(run("openbox-budgie", [sys.argv[2]], {}))
print(json.dumps(results, indent=1))

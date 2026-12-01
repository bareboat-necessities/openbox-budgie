#!/usr/bin/python3
"""GTK 3 test client.  usage: gtk3_window.py TITLE csd|ssd [WxH]"""
import sys
import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk

title = sys.argv[1]
mode = sys.argv[2] if len(sys.argv) > 2 else "csd"
w, h = (int(v) for v in (sys.argv[3] if len(sys.argv) > 3 else "400x300").split("x"))

win = Gtk.Window(title=title)
win.set_default_size(w, h)
if mode == "csd":
    hb = Gtk.HeaderBar(title=title, show_close_button=True)
    hb.pack_start(Gtk.Button(label="Btn"))
    win.set_titlebar(hb)
win.add(Gtk.Label(label="GTK 3 %s client" % mode))
win.connect("destroy", Gtk.main_quit)
win.show_all()
Gtk.main()

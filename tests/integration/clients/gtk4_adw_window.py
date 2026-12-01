#!/usr/bin/python3
"""GTK 4 / libadwaita test client.  usage: gtk4_adw_window.py TITLE"""
import sys
import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk

title = sys.argv[1]


def activate(app):
    win = Adw.ApplicationWindow(application=app, title=title)
    win.set_default_size(400, 300)
    box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
    box.append(Adw.HeaderBar())
    box.append(Gtk.Label(label="GTK 4 / libadwaita client"))
    win.set_content(box)
    win.present()


app = Adw.Application(application_id="org.openbox_budgie.TestAdw")
app.connect("activate", activate)
app.run([])

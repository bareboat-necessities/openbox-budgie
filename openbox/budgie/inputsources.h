/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   inputsources.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Keyboard layouts in Budgie mode.  budgie-wm owned input sources; with
   Openbox Budgie the window manager does the same job:

    - org.gnome.desktop.input-sources "sources" and "xkb-options" define
      the XKB layout group (applied with setxkbmap, which keeps the
      server's rules and model),
    - "current" selects the active group (XkbLockGroup) and is updated when
      the group changes by other means (e.g. an xkb-options grp: toggle),
    - switch-input-source(-backward) shortcuts cycle the sources,
    - IBus input methods ("ibus" sources) are activated with `ibus engine`
      when IBus is running.

   Other input settings (pointer speed, touchpad, repeat rate, ...) remain
   gnome-settings-daemon's job, as in the stock Budgie session. */

#ifndef __ob_budgie_inputsources_h
#define __ob_budgie_inputsources_h

#include <glib.h>
#include <X11/Xlib.h>

void inputsources_startup(void);
void inputsources_shutdown(void);
void inputsources_handle_xevent(XEvent *e);

/*! Switch to the next (or previous) input source */
void inputsources_switch(gboolean backward);

#endif

/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   accel.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

#ifndef __ob_accel_h
#define __ob_accel_h

#include <glib.h>

/*! Convert a GTK/GSettings accelerator ("<Super><Shift>Left",
  "<Primary><Alt>t", "XF86AudioMute") to Openbox's key binding syntax
  ("W-S-Left", "C-A-t", "XF86AudioMute").  Returns NULL for empty,
  "disabled" or unparsable accelerators. */
gchar *accel_to_openbox(const gchar *accel);

#endif

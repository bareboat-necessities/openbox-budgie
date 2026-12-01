/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   screenshot.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* org.buddiesofbudgie.BudgieScreenshot at /org/buddiesofbudgie/Screenshot.
   Budgie's screenshot application (org.buddiesofbudgie.BudgieScreenshot in
   budgie-daemon) captures through this window-manager service, which
   budgie-wm provided:

     Screenshot(b include_cursor, b flash, s filename) -> (b success,
                                                          s filename_used)
     ScreenshotArea(i x, i y, i w, i h, b include_cursor, b flash,
                    s filename) -> (b, s)
     ScreenshotWindow(b include_frame, b include_cursor, b flash,
                      s filename) -> (b, s)
     FlashArea(i x, i y, i w, i h)

   An empty filename puts the PNG on the clipboard; a relative one is saved
   in the temporary directory, like budgie-wm. */

#ifndef __ob_budgie_screenshot_h
#define __ob_budgie_screenshot_h

#include <gio/gio.h>

void screenshot_startup(GDBusConnection *bus);
void screenshot_shutdown(void);

#endif

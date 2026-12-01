/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   popup.h for the Openbox Budgie window manager
   Copyright (c) 2003-2007   Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Small on-screen-display popups (move/resize geometry, key chains, the
   desktop switch notification), drawn with GTK using the theme's "osd"
   style. */

#ifndef __popup_h
#define __popup_h

#include "client.h"

#include <glib.h>

#define POPUP_WIDTH 320
#define POPUP_HEIGHT 48

typedef struct _ObPopup      ObPopup;
typedef struct _ObPagerPopup ObPagerPopup;

typedef enum {
    OB_POPUP_ALIGN_LEFT,
    OB_POPUP_ALIGN_CENTER,
    OB_POPUP_ALIGN_RIGHT
} ObPopupAlign;

struct _ObPopup
{
    gpointer window;     /*!< GtkWindow (GTK_WINDOW_POPUP) */
    gpointer box;
    gpointer label;
    gpointer extra;      /*!< optional widget below the label (pager) */
    gint gravity;
    gint x;
    gint y;
    gint minw;
    gint maxw;
    gint h;
    gboolean mapped;
    guint delay_timer;
    ObClient *client;    /*!< the client the popup is about, if any */
    gint align;          /*!< ObPopupAlign, or -1 for GTK's default */
    GPtrArray *measure;  /*!< strings to size for once the label exists */
};

struct _ObPagerPopup
{
    ObPopup *popup;
    guint desks;
    guint curdesk;
};

ObPopup *popup_new(void);
void popup_free(ObPopup *self);

/*! Position the popup. The gravity rules are not the same X uses for windows,
  instead of the position being the top-left of the window, the gravity
  specifies which corner of the popup will be placed at the given coords.
  Static and Forget gravity are equivilent to NorthWest.
*/
void popup_position(ObPopup *self, gint gravity, gint x, gint y);
/*! Set the minimum height of the popup */
void popup_height(ObPopup *self, gint h);
void popup_min_width(ObPopup *self, gint minw);
void popup_max_width(ObPopup *self, gint maxw);
/*! Make the popup wide enough for any of the strings */
void popup_text_width_to_strings(ObPopup *self, gchar **strings, gint num);
void popup_text_width_to_string(ObPopup *self, gchar *text);
void popup_set_text_align(ObPopup *self, ObPopupAlign align);

#define popup_show(s, t) popup_delay_show((s),0,(t))
void popup_delay_show(ObPopup *self, gulong msec, gchar *text);
void popup_hide(ObPopup *self);

ObPagerPopup *pager_popup_new(void);
void pager_popup_free(ObPagerPopup *self);

#define pager_popup_show(s, t, d) pager_popup_delay_show((s),0,(t),(d))
void pager_popup_delay_show(ObPagerPopup *self, gulong msec,
                            gchar *text, guint desk);
#define pager_popup_hide(p) popup_hide((p)->popup)
#define pager_popup_position(p, g, x, y) popup_position((p)->popup,(g),(x),(y))
#define pager_popup_height(p, h) popup_height((p)->popup,(h))
#define pager_popup_min_width(p, m) popup_min_width((p)->popup,(m))
#define pager_popup_max_width(p, m) popup_max_width((p)->popup,(m))
#define pager_popup_text_width_to_strings(p, s, n) \
    popup_text_width_to_strings((p)->popup,(s),(n))

#endif

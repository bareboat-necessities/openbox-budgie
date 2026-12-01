/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   menuframe.h for the Openbox Budgie window manager
   Copyright (c) 2006        Mikael Magnusson
   Copyright (c) 2003-2007   Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* A visible instance of an ObMenu.  Openbox Budgie presents ObMenu models
   (menu.xml menus, pipe menus, the client and client-list menus) as GTK
   menus; this is the adapter between the two.  The menu models, actions
   and XML configuration are unchanged. */

#ifndef ob__menuframe_h
#define ob__menuframe_h

#include "geom.h"
#include "window.h"

#include <glib.h>

struct _ObClient;
struct _ObMenu;
struct _ObMenuEntry;

typedef struct _ObMenuFrame ObMenuFrame;
typedef struct _ObMenuEntryFrame ObMenuEntryFrame;

/*! The visible menus, top level first */
extern GList *menu_frame_visible;

struct _ObMenuFrame
{
    struct _ObMenu *menu;

    /* The client that the visual instance of the menu is associated with for
       its actions */
    struct _ObClient *client;

    ObMenuFrame *parent;
    ObMenuEntryFrame *parent_entry;
    ObMenuFrame *child;
    ObMenuEntryFrame *child_entry;

    GList *entries;
    ObMenuEntryFrame *selected;

    /* show entries from the menu starting at this index */
    guint show_from;

    /* The menu's requested on-screen area, for ObMenuPlaceFuncs */
    Rect area;
    gint monitor; /* monitor on which to show the menu */

    /*! The GtkMenu widget */
    gpointer widget;
    /*! Set while the frame is being destroyed */
    gboolean dying;
};

struct _ObMenuEntryFrame
{
    struct _ObMenuEntry *entry;
    ObMenuFrame *frame;
    /*! The GtkMenuItem widget */
    gpointer widget;
};

void menu_frame_startup(gboolean reconfig);
void menu_frame_shutdown(gboolean reconfig);

ObMenuFrame* menu_frame_new(struct _ObMenu *menu,
                            guint show_from,
                            struct _ObClient *client);
void menu_frame_free(ObMenuFrame *self);

/*! Compute how far a menu of the frame's size at x,y must move to fit on
  its monitor */
void menu_frame_move_on_screen(ObMenuFrame *self, gint x, gint y,
                               gint *dx, gint *dy);

gboolean menu_frame_show_topmenu(ObMenuFrame *self, const GravityPoint *pos,
                                 gint monitor, gboolean mouse,
                                 gboolean user_positioned);

void menu_frame_hide_all(void);
void menu_frame_hide_all_client(struct _ObClient *client);

/*! Rebuild the items of a visible menu after its model changed */
void menu_frame_render(ObMenuFrame *self);

/*! Select an entry (keyboard focus within the GTK menu) */
void menu_frame_select(ObMenuFrame *self, ObMenuEntryFrame *entry,
                       gboolean immediate);

void menu_entry_frame_execute(ObMenuEntryFrame *self, guint state);

#endif

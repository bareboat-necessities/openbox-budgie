/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   frame.h for the Openbox window manager
   Copyright (c) 2006        Mikael Magnusson
   Copyright (c) 2003-2007   Dana Jansens

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   See the COPYING file for a copy of the GNU General Public License.
*/

#ifndef __frame_h
#define __frame_h

#include "geom.h"
#include "decor.h"

#include <X11/Xlib.h>

typedef struct _ObFrame ObFrame;

struct _ObClient;

typedef void (*ObFrameIconifyAnimateFunc)(gpointer data);

typedef enum {
    OB_FRAME_CONTEXT_NONE,
    OB_FRAME_CONTEXT_DESKTOP,
    OB_FRAME_CONTEXT_ROOT,
    OB_FRAME_CONTEXT_CLIENT,
    OB_FRAME_CONTEXT_TITLEBAR,
    OB_FRAME_CONTEXT_FRAME,
    OB_FRAME_CONTEXT_BLCORNER,
    OB_FRAME_CONTEXT_BRCORNER,
    OB_FRAME_CONTEXT_TLCORNER,
    OB_FRAME_CONTEXT_TRCORNER,
    OB_FRAME_CONTEXT_TOP,
    OB_FRAME_CONTEXT_BOTTOM,
    OB_FRAME_CONTEXT_LEFT,
    OB_FRAME_CONTEXT_RIGHT,
    OB_FRAME_CONTEXT_MAXIMIZE,
    OB_FRAME_CONTEXT_ALLDESKTOPS,
    OB_FRAME_CONTEXT_SHADE,
    OB_FRAME_CONTEXT_ICONIFY,
    OB_FRAME_CONTEXT_ICON,
    OB_FRAME_CONTEXT_CLOSE,
    /*! This is a special context, which occurs while dragging a window in
      a move/resize */
    OB_FRAME_CONTEXT_MOVE_RESIZE,
    OB_FRAME_CONTEXT_DOCK,
    OB_FRAME_NUM_CONTEXTS
} ObFrameContext;

#define FRAME_CONTEXT(co, cl) ((cl && cl->type != OB_CLIENT_TYPE_DESKTOP) ? \
                               co == OB_FRAME_CONTEXT_FRAME : FALSE)
#define CLIENT_CONTEXT(co, cl) ((cl && cl->type == OB_CLIENT_TYPE_DESKTOP) ? \
                                co == OB_FRAME_CONTEXT_DESKTOP : \
                                co == OB_FRAME_CONTEXT_CLIENT)

/*! The decorations the client window wants to be displayed on it */
typedef enum {
    OB_FRAME_DECOR_TITLEBAR    = 1 << 0, /*!< Display a titlebar */
    OB_FRAME_DECOR_HANDLE      = 1 << 1, /*!< Display a handle (bottom) */
    OB_FRAME_DECOR_GRIPS       = 1 << 2, /*!< Display grips in the handle */
    OB_FRAME_DECOR_BORDER      = 1 << 3, /*!< Display a border */
    OB_FRAME_DECOR_ICON        = 1 << 4, /*!< Display the window's icon */
    OB_FRAME_DECOR_ICONIFY     = 1 << 5, /*!< Display an iconify button */
    OB_FRAME_DECOR_MAXIMIZE    = 1 << 6, /*!< Display a maximize button */
    /*! Display a button to toggle the window's placement on
      all desktops */
    OB_FRAME_DECOR_ALLDESKTOPS = 1 << 7,
    OB_FRAME_DECOR_SHADE       = 1 << 8, /*!< Display a shade button */
    OB_FRAME_DECOR_CLOSE       = 1 << 9  /*!< Display a close button */
} ObFrameDecorations;

/*! The decoration windows of a frame.  They tile the area around the client
  and carry the GTK-rendered decoration as their background pixmap. */
typedef enum {
    OB_FRAME_STRIP_TOP,
    OB_FRAME_STRIP_BOTTOM,
    OB_FRAME_STRIP_LEFT,
    OB_FRAME_STRIP_RIGHT,
    OB_FRAME_NUM_STRIPS
} ObFrameStrip;

struct _ObFrame
{
    struct _ObClient *client;

    /*! The X frame window.  It covers area plus the invisible borders. */
    Window    window;

    /*! The visible decoration extents around the client.  These are what is
      reported in _NET_FRAME_EXTENTS (clamped to >= 0) and what placement,
      maximization and edge resistance use.  For clients drawing their own
      decorations with _GTK_FRAME_EXTENTS these are negative: the visible
      window is smaller than the client window. */
    Strut     size;
    Strut     oldsize; /* the size of the frame last told to the client */
    /*! The transparent margin of the frame window outside area (shadows and
      invisible resize borders, or a CSD client's own shadow). */
    Strut     invisible;
    Rect      area;    /*!< the visible frame rectangle, root coordinates */
    gboolean  visible;

    guint     functions;
    guint     decorations;

    Window    strip[OB_FRAME_NUM_STRIPS];
    Pixmap    strip_pixmap[OB_FRAME_NUM_STRIPS];
    Rect      strip_area[OB_FRAME_NUM_STRIPS]; /*!< frame-window coords */
    Cursor    strip_cursor[OB_FRAME_NUM_STRIPS];

    Colormap  colormap;

    /*! TRUE when the frame draws server-side decorations */
    gboolean  decorated;
    /*! The decoration state and geometry for the current client size */
    ObDecorState    dstate;
    ObDecorGeometry geom;
    guint           geom_generation;

    gboolean  max_horz;      /* when maxed some decorations are hidden */
    gboolean  max_vert;      /* when maxed some decorations are hidden */
    gboolean  shaded;        /* decorations adjust when shaded */

    /*! The titlebar button under the pointer and the one being pressed
      (OB_FRAME_CONTEXT_NONE if none) */
    ObFrameContext hover;
    ObFrameContext press;

    gboolean  focused;
    gboolean  need_render;
    /*! last value of _OB_BUDGIE_FRAME_SHADOW set on the frame window */
    gint      shadow_prop;

    gboolean  flashing;
    gboolean  flash_on;
    gint64    flash_end;
    guint     flash_timer;

    /*! Is the frame currently in an animation for iconify or restore.
      0 means that it is not animating. > 0 means it is animating an iconify.
      < 0 means it is animating a restore.
    */
    gint   iconify_animation_going;
    guint  iconify_animation_timer;
    gint64 iconify_animation_end;
};

void frame_startup(gboolean reconfig);
void frame_shutdown(gboolean reconfig);
/*! Whether frames can be translucent (an ARGB visual is in use); without
    that they are drawn opaque even when a compositor runs */
gboolean frame_has_alpha(void);

/*! The visual and depth used for all frames (32-bit ARGB when available) */
Visual *frame_visual(void);
gint frame_depth(void);

ObFrame *frame_new(struct _ObClient *c);
void frame_free(ObFrame *self);

void frame_show(ObFrame *self);
void frame_hide(ObFrame *self);
void frame_adjust_theme(ObFrame *self);
#ifdef SHAPE
void frame_adjust_shape_kind(ObFrame *self, int kind);
#endif
void frame_adjust_shape(ObFrame *self);
void frame_adjust_area(ObFrame *self, gboolean moved,
                       gboolean resized, gboolean fake);
void frame_adjust_client_area(ObFrame *self);
void frame_adjust_state(ObFrame *self);
void frame_adjust_focus(ObFrame *self, gboolean hilite);
void frame_adjust_title(ObFrame *self);
void frame_adjust_icon(ObFrame *self);
/*! Re-measure and redraw after global decoration settings changed */
void frame_adjust_decor_settings(ObFrame *self);

/*! Pointer feedback for titlebar buttons.  @con is the context under the
  pointer (any context; non-button contexts clear the hover). */
void frame_set_hover(ObFrame *self, ObFrameContext con);
/*! Set or clear the pressed titlebar button */
void frame_set_press(ObFrame *self, ObFrameContext con);
/*! Update the cursor shown over a decoration window for a context */
void frame_update_cursor(ObFrame *self, Window win, ObFrameContext con);

/*! Is the window one of the frame's decoration windows */
gboolean frame_is_decoration_window(ObFrame *self, Window win);

/*! The frame extents to report to clients (never negative) */
void frame_get_extents(ObFrame *self, gulong vals[4]);
void frame_grab_client(ObFrame *self);
void frame_release_client(ObFrame *self);

ObFrameContext frame_context_from_string(const gchar *name);

/*! Parses a ObFrameContext from a string of space-separated context names.
  @names The list of context names, the first of which is removed from the
         string.
  @cx The ObFrameContext is returned here.  If an invalid name is found, this
      is set to OB_FRAME_CONTEXT_NONE.
  @return TRUE if there was something to read in @names, FALSE if it was an
          empty input.
*/
gboolean frame_next_context_from_string(gchar *names, ObFrameContext *cx);

/*! Classify a pointer position.  @x, @y are relative to @win. */
ObFrameContext frame_context(struct _ObClient *self, Window win,
                             gint x, gint y);

/*! Map a decoration hit to a frame context */
ObFrameContext frame_context_from_decor_hit(ObDecorHit hit);

/*! Applies gravity to the client's position to find where the frame should
  be positioned.
  @return The proper coordinates for the frame, based on the client.
*/
void frame_client_gravity(ObFrame *self, gint *x, gint *y);

/*! Reversly applies gravity to the frame's position to find where the client
  should be positioned.
    @return The proper coordinates for the client, based on the frame.
*/
void frame_frame_gravity(ObFrame *self, gint *x, gint *y);

/*! Convert a rectangle in client coordinates/sizes to what it would be
  for the frame, given its current decorations sizes */
void frame_rect_to_frame(ObFrame *self, Rect *r);

/*! Convert a rectangle in frame coordinates/sizes to what it would be for the
  client, given its current decorations sizes */
void frame_rect_to_client(ObFrame *self, Rect *r);

void frame_flash_start(ObFrame *self);
void frame_flash_stop(ObFrame *self);

/*! Start an animation for iconifying or restoring a frame. The callback
  will be called when the animation finishes. But if another animation is
  started in the meantime, the callback will never get called. */
void frame_begin_iconify_animation(ObFrame *self, gboolean iconifying);
void frame_end_iconify_animation(gpointer data);

#define frame_iconify_animating(f) (f->iconify_animation_going != 0)

#endif

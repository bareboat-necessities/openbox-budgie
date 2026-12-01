/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   decor.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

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

/*! @file decor.h
  The decoration interface.

  This is the only boundary between window management (frame.c, client.c,
  event.c, ...) and decoration appearance.  A backend measures a frame for a
  given state, describes where every interactive element is, and draws it.
  The same ObDecorGeometry drives

   - client positioning and _NET_FRAME_EXTENTS (the visible borders),
   - the size of the X frame window (visible + invisible borders),
   - pointer hit testing (decor_hit_test), and
   - rendering (decor_draw).

  The default and only backend in this release draws with GTK 3 styling via
  libmetacity's GTK theme implementation (decor_metacity.c).  Nothing in this
  header depends on X11, so the backend can be unit-tested headless.
*/

#ifndef __ob_decor_h
#define __ob_decor_h

#include <glib.h>
#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

G_BEGIN_DECLS

typedef struct {
    gint left;
    gint top;
    gint right;
    gint bottom;
} ObDecorBorder;

typedef struct {
    gint x, y, width, height;
} ObDecorRect;

typedef enum {
    OB_DECOR_BUTTON_MENU,
    OB_DECOR_BUTTON_MINIMIZE,
    OB_DECOR_BUTTON_MAXIMIZE,
    OB_DECOR_BUTTON_CLOSE,
    OB_DECOR_NUM_BUTTONS
} ObDecorButtonType;

typedef enum {
    OB_DECOR_BUTTON_STATE_NORMAL,
    OB_DECOR_BUTTON_STATE_PRELIGHT,
    OB_DECOR_BUTTON_STATE_PRESSED
} ObDecorButtonState;

typedef enum {
    OB_DECOR_TYPE_NORMAL,
    OB_DECOR_TYPE_DIALOG,
    OB_DECOR_TYPE_MODAL_DIALOG,
    OB_DECOR_TYPE_UTILITY,
    OB_DECOR_TYPE_MENU,
    OB_DECOR_TYPE_BORDER,     /*!< a border without a titlebar */
    OB_DECOR_TYPE_ATTACHED    /*!< an attached modal dialog */
} ObDecorType;

typedef enum {
    OB_DECOR_FLAG_FOCUSED          = 1 << 0,
    OB_DECOR_FLAG_MAXIMIZED        = 1 << 1, /*!< maximized both ways */
    OB_DECOR_FLAG_SHADED           = 1 << 2,
    OB_DECOR_FLAG_FULLSCREEN       = 1 << 3,
    OB_DECOR_FLAG_TILED_LEFT       = 1 << 4,
    OB_DECOR_FLAG_TILED_RIGHT      = 1 << 5,
    OB_DECOR_FLAG_FLASHING         = 1 << 6, /*!< urgent / demands attention */
    OB_DECOR_FLAG_STUCK            = 1 << 7,
    OB_DECOR_FLAG_ABOVE            = 1 << 8,
    OB_DECOR_FLAG_ALLOWS_MENU      = 1 << 9,
    OB_DECOR_FLAG_ALLOWS_MINIMIZE  = 1 << 10,
    OB_DECOR_FLAG_ALLOWS_MAXIMIZE  = 1 << 11,
    OB_DECOR_FLAG_ALLOWS_CLOSE     = 1 << 12,
    OB_DECOR_FLAG_ALLOWS_HRESIZE   = 1 << 13,
    OB_DECOR_FLAG_ALLOWS_VRESIZE   = 1 << 14,
    OB_DECOR_FLAG_ALLOWS_MOVE      = 1 << 15,
    OB_DECOR_FLAG_ALLOWS_SHADE     = 1 << 16
} ObDecorFlags;

/*! The appearance-relevant state of one frame. */
typedef struct {
    ObDecorType  type;
    ObDecorFlags flags;
    /*! The client's requested theme variant (_GTK_THEME_VARIANT), e.g. "dark",
      or NULL for the default variant */
    const gchar *variant;
    /*! Extra plain border (in device pixels) added to the left/right/bottom
      visible borders so that a frame remains resizable when the theme's
      borders are very thin and no invisible resize borders are available
      (no compositing manager).  Filled by the decoration background. */
    gint         pad;
} ObDecorState;

typedef struct {
    ObDecorButtonType type;
    ObDecorRect       rect;  /*!< frame-window coordinates */
} ObDecorButton;

/*! The complete geometry of a frame, in device pixels.
  The frame window's origin is the outer edge of the invisible border. */
typedef struct {
    /*! Borders that are drawn and count as the window's size for placement,
      maximization, struts and _NET_FRAME_EXTENTS. */
    ObDecorBorder visible;
    /*! Transparent area outside the visible borders (shadows and the
      invisible resize area).  Only non-zero with a compositing manager. */
    ObDecorBorder invisible;
    /*! The part of the invisible border that accepts input for resizing.
      Always <= invisible on each side. */
    ObDecorBorder resize;
    gint width;          /*!< whole frame window width */
    gint height;         /*!< whole frame window height */
    ObDecorRect title;   /*!< the title text area (may be empty) */
    gint n_buttons;
    ObDecorButton buttons[OB_DECOR_NUM_BUTTONS];
    /*! Corner radii of the visible frame: tl, tr, bl, br */
    guint radius[4];
    /*! Height of the area along the top edge of the titlebar that resizes
      when there is no invisible top resize border. */
    gint top_grab;
    /*! Width of the corner resize zones along edges. */
    gint corner_grab;
    /*! Offset of this geometry relative to the backend's own frame origin
      when invisible borders were stripped (maximized/fullscreen). */
    gint strip_dx, strip_dy;
} ObDecorGeometry;

/*! What a point in a frame represents.  Mirrors the relevant subset of
  ObFrameContext without depending on frame.h. */
typedef enum {
    OB_DECOR_HIT_NONE,
    OB_DECOR_HIT_CLIENT,
    OB_DECOR_HIT_TITLEBAR,
    OB_DECOR_HIT_FRAME,      /*!< visible border that is not resizable */
    OB_DECOR_HIT_TOP,
    OB_DECOR_HIT_BOTTOM,
    OB_DECOR_HIT_LEFT,
    OB_DECOR_HIT_RIGHT,
    OB_DECOR_HIT_TLCORNER,
    OB_DECOR_HIT_TRCORNER,
    OB_DECOR_HIT_BLCORNER,
    OB_DECOR_HIT_BRCORNER,
    OB_DECOR_HIT_MENU,
    OB_DECOR_HIT_MINIMIZE,
    OB_DECOR_HIT_MAXIMIZE,
    OB_DECOR_HIT_CLOSE
} ObDecorHit;

typedef ObDecorButtonState (*ObDecorButtonStateFunc)(ObDecorButtonType type,
                                                     gpointer data);

typedef void (*ObDecorChangedFunc)(gpointer data);

/*! The settings that influence every frame.  All fields are owned by the
  caller and copied by decor_configure(). */
typedef struct {
    const gchar *gtk_theme;        /*!< GTK theme name, NULL = GTK default */
    const gchar *button_layout;    /*!< metacity/GTK syntax "menu:minimize,maximize,close" */
    const gchar *titlebar_font;    /*!< Pango font description or NULL to use the theme */
    gboolean     rtl;              /*!< right-to-left layout */
    gboolean     composited;       /*!< a compositing manager is running */
    gint         scale;            /*!< integer window scaling factor */
    gdouble      dpi;              /*!< font DPI */
    gboolean     prefer_dark;      /*!< default to the dark variant */
    /*! GTK's interface font and icon theme: when they change the theme's
      cached styles (title font metrics, fallback icon) are rebuilt */
    const gchar *gtk_font;
    const gchar *icon_theme;
} ObDecorSettings;

/*! Initialize the decoration backend.  GTK must already be initialized. */
gboolean decor_startup(const ObDecorSettings *settings, GError **error);
void decor_shutdown(void);

/*! Apply new global settings.  Returns TRUE if anything that affects frame
  geometry or appearance changed (callers then refresh all frames).  Cached
  measurements are invalidated only when necessary. */
gboolean decor_configure(const ObDecorSettings *settings);

/*! The settings currently applied */
const ObDecorSettings *decor_settings(void);

/*! A string describing the backend and theme for diagnostics */
const gchar *decor_describe(void);

/*! Measure a frame around a client of the given size. */
void decor_measure(const ObDecorState *state, gint client_w, gint client_h,
                   ObDecorGeometry *geom);

/*! Draw a frame.  The cairo context's origin is the frame window's origin.
  Only the area outside the client rectangle is guaranteed to be painted. */
void decor_draw(cairo_t *cr, const ObDecorState *state,
                gint client_w, gint client_h, const gchar *title,
                ObDecorButtonStateFunc button_state, gpointer data,
                GdkPixbuf *mini_icon);

/*! Classify a point given in frame-window coordinates.  This is backend
  independent: it uses only the geometry. */
ObDecorHit decor_hit_test(const ObDecorGeometry *geom,
                          const ObDecorState *state, gint x, gint y);

/*! The rectangle of the client inside the frame window. */
void decor_client_rect(const ObDecorGeometry *geom, ObDecorRect *r);

/*! The visible frame rectangle inside the frame window. */
void decor_visible_rect(const ObDecorGeometry *geom, ObDecorRect *r);

/*! Number of times the measurement cache was invalidated (for tests) */
guint decor_cache_generation(void);

G_END_DECLS

#endif

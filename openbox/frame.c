/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   frame.c for the Openbox Budgie window manager
   Copyright (c) 2006        Mikael Magnusson
   Copyright (c) 2003-2007   Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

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

/* Openbox Budgie: the frame no longer consists of one X window per theme
   element.  The decoration interface (decor.h) measures the frame, and the
   frame window holds the client plus up to four "strip" windows (top,
   bottom, left, right) whose background pixmaps carry the GTK-rendered
   decoration.  Input is classified by geometry (decor_hit_test), so drawing,
   hit testing, client placement and _NET_FRAME_EXTENTS all come from the
   same ObDecorGeometry.

   With a compositing manager the frame uses a 32-bit ARGB visual so that
   GTK theme shadows and rounded corners are drawn in the transparent
   invisible border, and the input shape limits clicks to the visible frame
   plus the resize margin.  Without one, there are no invisible borders and
   rounded corners are cut with a bounding shape. */

#include "frame.h"
#include "client.h"
#include "openbox.h"
#include "grab.h"
#include "debug.h"
#include "config.h"
#include "compositor.h"
#include "gtkui.h"
#include "focus_cycle.h"
#include "focus_cycle_indicator.h"
#include "moveresize.h"
#include "screen.h"
#include "stacking.h"
#include "window.h"
#include "obt/display.h"
#include "obt/xqueue.h"
#include "obt/prop.h"

#include <string.h>
#include <math.h>
#include <cairo.h>
#include <X11/extensions/Xrender.h>
#include <X11/Xutil.h>
#ifdef SHAPE
#include <X11/extensions/shape.h>
#endif

#define FRAME_EVENTMASK (EnterWindowMask | LeaveWindowMask | \
                         ButtonPressMask | ButtonReleaseMask | \
                         ButtonMotionMask | PointerMotionMask | \
                         SubstructureRedirectMask | FocusChangeMask)
#define ELEMENT_EVENTMASK (ButtonPressMask | ButtonReleaseMask | \
                           ButtonMotionMask | PointerMotionMask | \
                           EnterWindowMask | LeaveWindowMask)

#define FRAME_ANIMATE_ICONIFY_TIME 150000 /* .15 seconds */
#define FRAME_ANIMATE_ICONIFY_STEP_TIME (1000 / 60) /* 60 Hz */

static void flash_done(gpointer data);
static gboolean flash_timeout(gpointer data);
static gboolean frame_animate_iconify(gpointer self);
static void frame_render(ObFrame *self);
static void frame_measure(ObFrame *self);
static void frame_layout_strips(ObFrame *self);

static Visual   *visual = NULL;
static gint      depth = 0;
static Colormap  colormap = None;
static GC        gc = None;

void frame_startup(gboolean reconfig)
{
    XVisualInfo vinfo;
    const gchar *env;

    if (reconfig) return;

    visual = DefaultVisual(obt_display, ob_screen);
    depth = DefaultDepth(obt_display, ob_screen);
    colormap = DefaultColormap(obt_display, ob_screen);

    /* Use an ARGB visual for all frames when the server has one, so the
       frames do not need to be recreated when a compositing manager starts
       or stops.  Without a compositor the alpha channel is ignored and we
       never draw translucent pixels (no invisible borders, shaped corners).
       OPENBOX_BUDGIE_NO_ARGB=1 forces the default visual (troubleshooting). */
    env = g_getenv("OPENBOX_BUDGIE_NO_ARGB");
    if (!(env && *env && *env != '0') &&
        XMatchVisualInfo(obt_display, ob_screen, 32, TrueColor, &vinfo))
    {
        visual = vinfo.visual;
        depth = 32;
        colormap = XCreateColormap(obt_display, obt_root(ob_screen),
                                   visual, AllocNone);
    }
    ob_debug("Frames use a %d-bit visual", depth);
}

gboolean frame_has_alpha(void)
{
    /* the visual's picture format says whether it has an alpha channel;
       depth or unused colour bits do not (indexed visuals have no masks) */
    XRenderPictFormat *f;

    if (!visual) return FALSE;
    f = XRenderFindVisualFormat(obt_display, visual);
    return f && f->type == PictTypeDirect && f->direct.alphaMask != 0;
}

void frame_shutdown(gboolean reconfig)
{
    if (reconfig) return;

    if (gc) XFreeGC(obt_display, gc);
    gc = None;
    if (colormap && colormap != DefaultColormap(obt_display, ob_screen))
        XFreeColormap(obt_display, colormap);
    colormap = None;
}

Visual *frame_visual(void) { return visual; }
gint frame_depth(void) { return depth; }

static Window create_window(Window parent, gulong mask,
                            XSetWindowAttributes *attrib)
{
    mask |= CWColormap | CWBackPixel | CWBorderPixel;
    attrib->colormap = colormap;
    attrib->background_pixel = 0;
    attrib->border_pixel = 0;
    return XCreateWindow(obt_display, parent, 0, 0, 1, 1, 0, depth,
                         InputOutput, visual, mask, attrib);
}

ObFrame *frame_new(ObClient *client)
{
    XSetWindowAttributes attrib;
    ObFrame *self;
    gint i;

    self = g_slice_new0(ObFrame);
    self->client = client;
    self->colormap = colormap;

    attrib.bit_gravity = NorthWestGravity;
    self->window = create_window(obt_root(ob_screen), CWBitGravity, &attrib);

    attrib.event_mask = ELEMENT_EVENTMASK;
    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
        self->strip[i] = create_window(self->window, CWEventMask, &attrib);

    self->focused = FALSE;
    self->hover = OB_FRAME_CONTEXT_NONE;
    self->press = OB_FRAME_CONTEXT_NONE;

    /* make sure the size will be different the first time, so the extent hints
       will be set */
    STRUT_SET(self->oldsize, -1, -1, -1, -1);
    self->shadow_prop = -1;

    return self;
}

void frame_free(ObFrame *self)
{
    gint i;

    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
        if (self->strip_pixmap[i])
            XFreePixmap(obt_display, self->strip_pixmap[i]);
    XDestroyWindow(obt_display, self->window);

    g_slice_free(ObFrame, self);
}

void frame_show(ObFrame *self)
{
    if (!self->visible) {
        self->visible = TRUE;
        self->need_render = TRUE;
        frame_render(self);
        /* Grab the server to make sure that the frame window is mapped before
           the client gets its MapNotify, i.e. to make sure the client is
           _visible_ when it gets MapNotify. */
        grab_server(TRUE);
        XMapWindow(obt_display, self->client->window);
        XMapWindow(obt_display, self->window);
        grab_server(FALSE);
    }
}

void frame_hide(ObFrame *self)
{
    if (self->visible) {
        self->visible = FALSE;
        if (!frame_iconify_animating(self))
            XUnmapWindow(obt_display, self->window);
        /* we unmap the client itself so that we can get MapRequest
           events, and because the ICCCM tells us to! */
        XUnmapWindow(obt_display, self->client->window);
        self->client->ignore_unmaps += 1;
    }
}

void frame_adjust_theme(ObFrame *self)
{
    self->need_render = TRUE;
}

void frame_adjust_decor_settings(ObFrame *self)
{
    self->geom_generation = 0;
    frame_adjust_area(self, TRUE, TRUE, FALSE);
    client_reconfigure(self->client, FALSE);
}

/* ---------------------------------------------------------------------- */
/* decoration state                                                        */

static ObDecorType decor_type(ObClient *c)
{
    if (c->undecorated || !(c->decorations & OB_FRAME_DECOR_TITLEBAR))
        return OB_DECOR_TYPE_BORDER;

    switch (c->type) {
    case OB_CLIENT_TYPE_DIALOG:
        if (c->attached) return OB_DECOR_TYPE_ATTACHED;
        return c->modal ? OB_DECOR_TYPE_MODAL_DIALOG : OB_DECOR_TYPE_DIALOG;
    case OB_CLIENT_TYPE_UTILITY:
    case OB_CLIENT_TYPE_TOOLBAR:
        return OB_DECOR_TYPE_UTILITY;
    case OB_CLIENT_TYPE_MENU:
        return OB_DECOR_TYPE_MENU;
    default:
        return OB_DECOR_TYPE_NORMAL;
    }
}

static void build_state(ObFrame *self, ObDecorState *st)
{
    ObClient *c = self->client;
    guint f = 0;

    st->type = decor_type(c);
    st->variant = c->gtk_theme_variant;
    st->pad = 0;

    if (self->focused || (self->flashing && self->flash_on))
        f |= OB_DECOR_FLAG_FOCUSED;
    if (self->flashing)
        f |= OB_DECOR_FLAG_FLASHING;
    if (c->max_horz && c->max_vert)
        f |= OB_DECOR_FLAG_MAXIMIZED;
    if (c->shaded)
        f |= OB_DECOR_FLAG_SHADED;
    if (c->fullscreen)
        f |= OB_DECOR_FLAG_FULLSCREEN;
    if (c->tiled == OB_CLIENT_TILE_LEFT)
        f |= OB_DECOR_FLAG_TILED_LEFT;
    else if (c->tiled == OB_CLIENT_TILE_RIGHT)
        f |= OB_DECOR_FLAG_TILED_RIGHT;
    if (c->desktop == DESKTOP_ALL)
        f |= OB_DECOR_FLAG_STUCK;
    if (c->above)
        f |= OB_DECOR_FLAG_ABOVE;
    if (c->decorations & OB_FRAME_DECOR_ICON)
        f |= OB_DECOR_FLAG_ALLOWS_MENU;
    if (c->decorations & OB_FRAME_DECOR_ICONIFY)
        f |= OB_DECOR_FLAG_ALLOWS_MINIMIZE;
    if (c->decorations & OB_FRAME_DECOR_MAXIMIZE)
        f |= OB_DECOR_FLAG_ALLOWS_MAXIMIZE;
    if (c->decorations & OB_FRAME_DECOR_CLOSE)
        f |= OB_DECOR_FLAG_ALLOWS_CLOSE;
    if (c->functions & OB_CLIENT_FUNC_RESIZE) {
        f |= OB_DECOR_FLAG_ALLOWS_HRESIZE;
        if (!c->shaded)
            f |= OB_DECOR_FLAG_ALLOWS_VRESIZE;
    }
    if (c->functions & OB_CLIENT_FUNC_MOVE)
        f |= OB_DECOR_FLAG_ALLOWS_MOVE;
    if (c->functions & OB_CLIENT_FUNC_SHADE)
        f |= OB_DECOR_FLAG_ALLOWS_SHADE;

    st->flags = f;
}

/* Does this client get server-side decorations at all? */
static gboolean wants_decorations(ObClient *c)
{
    if (c->fullscreen) return FALSE;
    if (c->undecorated)
        return (c->decorations & OB_FRAME_DECOR_BORDER) != 0;
    return (c->decorations & (OB_FRAME_DECOR_TITLEBAR |
                              OB_FRAME_DECOR_BORDER)) != 0;
}

/* Compute self->geom, self->size and self->invisible for the client's
   current size and state. */
static void frame_measure(ObFrame *self)
{
    ObClient *c = self->client;

    self->decorated = wants_decorations(c);

    if (self->decorated) {
        build_state(self, &self->dstate);
        decor_measure(&self->dstate, c->area.width, c->area.height,
                      &self->geom);

        /* keep frames resizable on themes with hairline borders when there
           are no invisible resize borders */
        if (!decor_settings()->composited && config_decor_min_border > 0 &&
            self->dstate.type != OB_DECOR_TYPE_BORDER)
        {
            gint want = config_decor_min_border * decor_settings()->scale;
            gint have = MIN(self->geom.visible.left,
                            MIN(self->geom.visible.right,
                                self->geom.visible.bottom));
            if (have < want &&
                !(self->dstate.flags & (OB_DECOR_FLAG_MAXIMIZED |
                                        OB_DECOR_FLAG_FULLSCREEN)))
            {
                self->dstate.pad = want - have;
                decor_measure(&self->dstate, c->area.width, c->area.height,
                              &self->geom);
            }
        }

        STRUT_SET(self->size,
                  self->geom.visible.left, self->geom.visible.top,
                  self->geom.visible.right, self->geom.visible.bottom);
        STRUT_SET(self->invisible,
                  self->geom.invisible.left, self->geom.invisible.top,
                  self->geom.invisible.right, self->geom.invisible.bottom);
    } else if (c->has_gtk_frame_extents && !c->fullscreen) {
        /* The client draws its own frame and shadow.  The visible window is
           the client window minus its shadow, so placement, maximizing and
           snapping use the window the user sees. */
        STRUT_SET(self->size,
                  -c->gtk_frame_extents.left, -c->gtk_frame_extents.top,
                  -c->gtk_frame_extents.right, -c->gtk_frame_extents.bottom);
        self->invisible = c->gtk_frame_extents;
        memset(&self->geom, 0, sizeof(self->geom));
    } else {
        STRUT_SET(self->size, 0, 0, 0, 0);
        STRUT_SET(self->invisible, 0, 0, 0, 0);
        memset(&self->geom, 0, sizeof(self->geom));
    }
    self->geom_generation = decor_cache_generation();
}

/* Position the strip windows inside the frame window */
static void frame_layout_strips(ObFrame *self)
{
    gint w, h, ch, i;
    Rect r[OB_FRAME_NUM_STRIPS];
    Strut *s = &self->size, *v = &self->invisible;

    w = self->area.width + v->left + v->right;
    h = self->area.height + v->top + v->bottom;
    ch = self->client->shaded ? 0 : self->client->area.height;

    if (!self->decorated) {
        for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i) {
            RECT_SET(self->strip_area[i], 0, 0, 0, 0);
            XUnmapWindow(obt_display, self->strip[i]);
        }
        return;
    }

    RECT_SET(r[OB_FRAME_STRIP_TOP], 0, 0, w, v->top + s->top);
    RECT_SET(r[OB_FRAME_STRIP_BOTTOM], 0, v->top + s->top + ch,
             w, h - (v->top + s->top + ch));
    RECT_SET(r[OB_FRAME_STRIP_LEFT], 0, v->top + s->top, v->left + s->left, ch);
    RECT_SET(r[OB_FRAME_STRIP_RIGHT], w - (v->right + s->right),
             v->top + s->top, v->right + s->right, ch);

    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i) {
        if (r[i].width > 0 && r[i].height > 0) {
            if (!RECT_EQUAL(r[i], self->strip_area[i]))
                XMoveResizeWindow(obt_display, self->strip[i],
                                  r[i].x, r[i].y, r[i].width, r[i].height);
            XMapWindow(obt_display, self->strip[i]);
        } else
            XUnmapWindow(obt_display, self->strip[i]);
        self->strip_area[i] = r[i];
    }
}

#ifdef SHAPE
static void shape_add_rounded(XRectangle **rects, gint *n, gint x, gint y,
                              gint w, gint h, const guint radius[4])
{
    /* approximate rounded corners with one rectangle per scanline in the
       corner rows, like metacity does for unshaped frames */
    gint top = MAX(radius[0], radius[1]);
    gint bottom = MAX(radius[2], radius[3]);
    gint row;

    for (row = 0; row < top && row < h; ++row) {
        gint il = 0, ir = 0;
        if ((guint)row < radius[0]) {
            gdouble d = radius[0] - row - 0.5;
            il = radius[0] - (gint)(sqrt(radius[0] * radius[0] - d * d) + 0.5);
        }
        if ((guint)row < radius[1]) {
            gdouble d = radius[1] - row - 0.5;
            ir = radius[1] - (gint)(sqrt(radius[1] * radius[1] - d * d) + 0.5);
        }
        *rects = g_renew(XRectangle, *rects, *n + 1);
        (*rects)[*n].x = x + il;
        (*rects)[*n].y = y + row;
        (*rects)[*n].width = MAX(0, w - il - ir);
        (*rects)[*n].height = 1;
        ++*n;
    }
    for (row = 0; row < bottom && row < h - top; ++row) {
        gint il = 0, ir = 0;
        if ((guint)row < radius[2]) {
            gdouble d = radius[2] - row - 0.5;
            il = radius[2] - (gint)(sqrt(radius[2] * radius[2] - d * d) + 0.5);
        }
        if ((guint)row < radius[3]) {
            gdouble d = radius[3] - row - 0.5;
            ir = radius[3] - (gint)(sqrt(radius[3] * radius[3] - d * d) + 0.5);
        }
        *rects = g_renew(XRectangle, *rects, *n + 1);
        (*rects)[*n].x = x + il;
        (*rects)[*n].y = y + h - 1 - row;
        (*rects)[*n].width = MAX(0, w - il - ir);
        (*rects)[*n].height = 1;
        ++*n;
    }
    *rects = g_renew(XRectangle, *rects, *n + 1);
    (*rects)[*n].x = x;
    (*rects)[*n].y = y + top;
    (*rects)[*n].width = w;
    (*rects)[*n].height = MAX(0, h - top - bottom);
    ++*n;
}
#endif

void frame_adjust_shape_kind(ObFrame *self, int kind)
{
#ifdef SHAPE
    ObClient *c = self->client;
    gboolean composited = decor_settings()->composited;
    gboolean shaped;
    XRectangle *rects = NULL;
    gint n = 0, fx, fy, fw, fh;
    gint cx = self->invisible.left + self->size.left;
    gint cy = self->invisible.top + self->size.top;

    shaped = (kind == ShapeBounding && c->shaped);
#ifdef ShapeInput
    shaped |= (kind == ShapeInput && c->shaped_input);
#endif

    /* the visible frame rectangle in frame window coordinates */
    fx = self->invisible.left;
    fy = self->invisible.top;
    fw = self->area.width;
    fh = self->area.height;

    if (shaped) {
        /* make the frame's shape match the client's, plus the decorations */
        XShapeCombineShape(obt_display, self->window, kind, cx, cy,
                           c->window, kind, ShapeSet);
        if (self->decorated) {
            gint i;
            rects = g_new(XRectangle, OB_FRAME_NUM_STRIPS);
            for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i) {
                if (i == OB_FRAME_STRIP_LEFT || i == OB_FRAME_STRIP_RIGHT)
                    continue;
                if (self->strip_area[i].width <= 0) continue;
                rects[n].x = self->strip_area[i].x;
                rects[n].y = self->strip_area[i].y;
                rects[n].width = self->strip_area[i].width;
                rects[n].height = self->strip_area[i].height;
                ++n;
            }
            XShapeCombineRectangles(obt_display, self->window, kind, 0, 0,
                                    rects, n, ShapeUnion, Unsorted);
        }
        g_free(rects);
        return;
    }

    if (kind == ShapeBounding) {
        if (self->decorated && !composited &&
            (self->geom.radius[0] || self->geom.radius[1] ||
             self->geom.radius[2] || self->geom.radius[3]))
        {
            /* no alpha channel available: cut the rounded corners */
            shape_add_rounded(&rects, &n, fx, fy, fw, fh, self->geom.radius);
            XShapeCombineRectangles(obt_display, self->window, kind, 0, 0,
                                    rects, n, ShapeSet, YXBanded);
        } else
            XShapeCombineMask(obt_display, self->window, kind, 0, 0,
                              None, ShapeSet);
    }
#ifdef ShapeInput
    else if (kind == ShapeInput) {
        if (self->decorated && composited &&
            (self->invisible.left || self->invisible.top ||
             self->invisible.right || self->invisible.bottom))
        {
            /* clicks in the shadow go through; the resize margin reacts */
            XRectangle r;
            r.x = fx - self->geom.resize.left;
            r.y = fy - self->geom.resize.top;
            r.width = fw + self->geom.resize.left + self->geom.resize.right;
            r.height = fh + self->geom.resize.top + self->geom.resize.bottom;
            XShapeCombineRectangles(obt_display, self->window, kind, 0, 0,
                                    &r, 1, ShapeSet, Unsorted);
        } else if (!self->decorated && c->has_gtk_frame_extents) {
            /* leave a CSD client's input as it set it up */
            XShapeCombineMask(obt_display, self->window, kind, 0, 0,
                              None, ShapeSet);
        } else
            XShapeCombineMask(obt_display, self->window, kind, 0, 0,
                              None, ShapeSet);
    }
#endif
    g_free(rects);
#else
    (void)self; (void)kind;
#endif
}

void frame_adjust_shape(ObFrame *self)
{
#ifdef SHAPE
    frame_adjust_shape_kind(self, ShapeBounding);
#ifdef ShapeInput
    frame_adjust_shape_kind(self, ShapeInput);
#endif
#endif
}

void frame_get_extents(ObFrame *self, gulong vals[4])
{
    /* Compositors use these offsets to locate the client inside the frame.
       Include the transparent margin so they repaint behind it. */
    vals[0] = MAX(0, self->size.left + self->invisible.left);
    vals[1] = MAX(0, self->size.right + self->invisible.right);
    vals[2] = MAX(0, self->size.top + self->invisible.top);
    vals[3] = MAX(0, self->size.bottom + self->invisible.bottom);
}

static void frame_update_extents(ObFrame *self, gboolean has_frame_shadow)
{
    gboolean visible_changed = !STRUT_EQUAL(self->size, self->oldsize);
    gboolean invisible_changed = !STRUT_EQUAL(self->invisible,
                                               self->oldinvisible);
    gulong vals[4];

    if (!visible_changed && !invisible_changed) return;

    /* Keep the invisible borders available to clients that need the
       visible rectangle, as with a GTK-decorated Mutter frame. */
    if (has_frame_shadow) {
        vals[0] = self->invisible.left;
        vals[1] = self->invisible.right;
        vals[2] = self->invisible.top;
        vals[3] = self->invisible.bottom;
        OBT_PROP_SETA32(self->window, GTK_FRAME_EXTENTS, CARDINAL, vals, 4);
    } else
        OBT_PROP_ERASE(self->window, GTK_FRAME_EXTENTS);

    frame_get_extents(self, vals);
    OBT_PROP_SETA32(self->client->window, NET_FRAME_EXTENTS, CARDINAL, vals, 4);

    if (visible_changed) {
        vals[0] = MAX(0, self->size.left);
        vals[1] = MAX(0, self->size.right);
        vals[2] = MAX(0, self->size.top);
        vals[3] = MAX(0, self->size.bottom);
        OBT_PROP_SETA32(self->client->window, KDE_NET_WM_FRAME_STRUT,
                        CARDINAL, vals, 4);
    }
    self->oldsize = self->size;
    self->oldinvisible = self->invisible;
}

void frame_adjust_area(ObFrame *self, gboolean moved,
                       gboolean resized, gboolean fake)
{
    if (resized) {
        self->functions = self->client->functions;
        self->decorations = self->client->decorations;
        self->max_horz = self->client->max_horz;
        self->max_vert = self->client->max_vert;
        self->shaded = self->client->shaded;

        frame_measure(self);
    }

    /* shading can change without being moved or resized */
    RECT_SET_SIZE(self->area,
                  self->client->area.width +
                  self->size.left + self->size.right,
                  (self->client->shaded ?
                   MAX(1, self->size.top + self->size.bottom) :
                   self->client->area.height +
                   self->size.top + self->size.bottom));

    if ((moved || resized) && !fake) {
        /* find the new coordinates, done after setting the frame.size, for
           frame_client_gravity. */
        self->area.x = self->client->area.x;
        self->area.y = self->client->area.y;
        frame_client_gravity(self, &self->area.x, &self->area.y);
    }

    if (!fake) {
        if (resized)
            frame_layout_strips(self);

        if (!frame_iconify_animating(self))
            /* move and resize the top level frame.
               shading can change without being moved or resized.

               but don't do this during an iconify animation. it will be
               reflected afterwards.
            */
            XMoveResizeWindow(obt_display, self->window,
                              self->area.x - self->invisible.left,
                              self->area.y - self->invisible.top,
                              MAX(1, self->area.width + self->invisible.left +
                                  self->invisible.right),
                              MAX(1, self->area.height + self->invisible.top +
                                  self->invisible.bottom));

        /* when the client has StaticGravity, it likes to move around.
           also this correctly positions the client when it maps.
           this also needs to be run when the frame's decorations sizes change!
        */
        XMoveWindow(obt_display, self->client->window,
                    self->invisible.left + self->size.left,
                    self->invisible.top + self->size.top);

        if (resized) {
            gint shadow;

            self->need_render = TRUE;
            frame_render(self);
            frame_adjust_shape(self);

            /* tell the compositing manager whether we draw the shadow
               ourselves, so it can avoid adding a second one (see
               data/picom.conf) */
            shadow = self->decorated && decor_settings()->composited &&
                (self->invisible.left || self->invisible.top ||
                 self->invisible.right || self->invisible.bottom);
            if (shadow != self->shadow_prop) {
                OBT_PROP_SET32(self->window, OB_BUDGIE_FRAME_SHADOW,
                               CARDINAL, shadow);
                self->shadow_prop = shadow;
            }
            frame_update_extents(self, shadow);
        }

        /* if this occurs while we are focus cycling, the indicator needs to
           match the changes */
        if (focus_cycle_target == self->client)
            focus_cycle_update_indicator(self->client);
    }
}

/* ---------------------------------------------------------------------- */
/* rendering                                                               */

static ObDecorButtonState button_state(ObDecorButtonType type, gpointer data)
{
    ObFrame *self = data;
    ObFrameContext con;

    switch (type) {
    case OB_DECOR_BUTTON_MENU:     con = OB_FRAME_CONTEXT_ICON; break;
    case OB_DECOR_BUTTON_MINIMIZE: con = OB_FRAME_CONTEXT_ICONIFY; break;
    case OB_DECOR_BUTTON_MAXIMIZE: con = OB_FRAME_CONTEXT_MAXIMIZE; break;
    case OB_DECOR_BUTTON_CLOSE:    con = OB_FRAME_CONTEXT_CLOSE; break;
    default: return OB_DECOR_BUTTON_STATE_NORMAL;
    }
    if (self->press == con)
        return self->hover == con ? OB_DECOR_BUTTON_STATE_PRESSED
                                  : OB_DECOR_BUTTON_STATE_PRELIGHT;
    if (self->hover == con && self->press == OB_FRAME_CONTEXT_NONE)
        return OB_DECOR_BUTTON_STATE_PRELIGHT;
    return OB_DECOR_BUTTON_STATE_NORMAL;
}

static void upload(Pixmap pix, cairo_surface_t *surf, gint w, gint h)
{
    XImage *img;

    cairo_surface_flush(surf);
    img = XCreateImage(obt_display, visual, depth, ZPixmap, 0,
                       (char*)cairo_image_surface_get_data(surf), w, h, 32,
                       cairo_image_surface_get_stride(surf));
    if (!img) return;
    img->byte_order = (G_BYTE_ORDER == G_LITTLE_ENDIAN) ? LSBFirst : MSBFirst;
    if (!gc) gc = XCreateGC(obt_display, pix, 0, NULL);
    XPutImage(obt_display, pix, gc, img, 0, 0, 0, 0, w, h);
    img->data = NULL; /* owned by cairo */
    XDestroyImage(img);
}

static void frame_render(ObFrame *self)
{
    GdkPixbuf *icon = NULL;
    gint i, cw, ch;
    gboolean opaque;

    if (frame_iconify_animating(self))
        return; /* delay redrawing until the animation is done */
    if (!self->need_render || !self->visible || !self->decorated)
        return;
    self->need_render = FALSE;

    /* the decoration state may have changed (focus, flashing, ...) */
    {
        gint pad = self->dstate.pad;
        gboolean relayout = self->geom_generation != decor_cache_generation();

        build_state(self, &self->dstate);
        self->dstate.pad = pad;
        if (!relayout) {
            /* some themes use different shadows for focused and unfocused
               windows, so the invisible borders can change with focus */
            ObDecorGeometry g;
            decor_measure(&self->dstate, self->client->area.width,
                          self->client->area.height, &g);
            relayout = memcmp(&g.visible, &self->geom.visible,
                              sizeof(g.visible)) ||
                memcmp(&g.invisible, &self->geom.invisible,
                       sizeof(g.invisible));
            if (!relayout) self->geom = g; /* buttons may have moved */
        }
        if (relayout) {
            self->need_render = TRUE;
            frame_adjust_area(self, FALSE, TRUE, FALSE);
            return; /* frame_adjust_area renders */
        }
    }

    if (self->decorations & OB_FRAME_DECOR_ICON) {
        gint size = 16 * decor_settings()->scale;
        icon = gtkui_client_icon(self->client, size);
    }

    cw = self->client->area.width;
    ch = self->client->area.height;
    opaque = !decor_settings()->composited || depth != 32;

    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i) {
        Rect *r = &self->strip_area[i];
        cairo_surface_t *surf;
        cairo_t *cr;

        if (r->width <= 0 || r->height <= 0) continue;

        surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
                                          r->width, r->height);
        cr = cairo_create(surf);
        if (opaque) {
            /* never leave undefined pixels where nothing can show through */
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_paint(cr);
        }
        cairo_translate(cr, -r->x, -r->y);
        decor_draw(cr, &self->dstate, cw, ch, self->client->title,
                   button_state, self, icon);
        cairo_destroy(cr);

        if (self->strip_pixmap[i])
            XFreePixmap(obt_display, self->strip_pixmap[i]);
        self->strip_pixmap[i] = XCreatePixmap(obt_display, self->strip[i],
                                              r->width, r->height, depth);
        upload(self->strip_pixmap[i], surf, r->width, r->height);
        cairo_surface_destroy(surf);

        XSetWindowBackgroundPixmap(obt_display, self->strip[i],
                                   self->strip_pixmap[i]);
        XClearWindow(obt_display, self->strip[i]);
    }

    if (icon) g_object_unref(icon);
}

void frame_adjust_client_area(ObFrame *self)
{
    (void)self;
}

void frame_adjust_state(ObFrame *self)
{
    self->need_render = TRUE;
    frame_render(self);
}

void frame_adjust_focus(ObFrame *self, gboolean hilite)
{
    ob_debug_type(OB_DEBUG_FOCUS,
                  "Frame for 0x%x has focus: %d",
                  self->client->window, hilite);
    self->focused = hilite;
    self->need_render = TRUE;
    frame_render(self);
    XFlush(obt_display);
}

void frame_adjust_title(ObFrame *self)
{
    self->need_render = TRUE;
    frame_render(self);
}

void frame_adjust_icon(ObFrame *self)
{
    self->need_render = TRUE;
    frame_render(self);
}

/* ---------------------------------------------------------------------- */
/* pointer feedback                                                        */

static gboolean is_button_context(ObFrameContext con)
{
    return con == OB_FRAME_CONTEXT_ICON || con == OB_FRAME_CONTEXT_ICONIFY ||
        con == OB_FRAME_CONTEXT_MAXIMIZE || con == OB_FRAME_CONTEXT_CLOSE;
}

void frame_set_hover(ObFrame *self, ObFrameContext con)
{
    if (!is_button_context(con))
        con = OB_FRAME_CONTEXT_NONE;
    if (self->hover != con) {
        self->hover = con;
        frame_adjust_state(self);
    }
}

void frame_set_press(ObFrame *self, ObFrameContext con)
{
    if (!is_button_context(con))
        con = OB_FRAME_CONTEXT_NONE;
    if (self->press != con) {
        self->press = con;
        frame_adjust_state(self);
    }
}

static ObCursor context_cursor(ObFrameContext con)
{
    switch (con) {
    case OB_FRAME_CONTEXT_TOP:      return OB_CURSOR_NORTH;
    case OB_FRAME_CONTEXT_BOTTOM:   return OB_CURSOR_SOUTH;
    case OB_FRAME_CONTEXT_LEFT:     return OB_CURSOR_WEST;
    case OB_FRAME_CONTEXT_RIGHT:    return OB_CURSOR_EAST;
    case OB_FRAME_CONTEXT_TLCORNER: return OB_CURSOR_NORTHWEST;
    case OB_FRAME_CONTEXT_TRCORNER: return OB_CURSOR_NORTHEAST;
    case OB_FRAME_CONTEXT_BLCORNER: return OB_CURSOR_SOUTHWEST;
    case OB_FRAME_CONTEXT_BRCORNER: return OB_CURSOR_SOUTHEAST;
    default:                        return OB_CURSOR_NONE;
    }
}

void frame_update_cursor(ObFrame *self, Window win, ObFrameContext con)
{
    gint i;
    Cursor cur = ob_cursor(context_cursor(con));

    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i) {
        if (self->strip[i] == win) {
            if (self->strip_cursor[i] != cur) {
                XDefineCursor(obt_display, win, cur);
                self->strip_cursor[i] = cur;
            }
            return;
        }
    }
}

gboolean frame_is_decoration_window(ObFrame *self, Window win)
{
    gint i;
    if (win == self->window) return TRUE;
    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
        if (self->strip[i] == win) return TRUE;
    return FALSE;
}

/* ---------------------------------------------------------------------- */

void frame_grab_client(ObFrame *self)
{
    gint i;

    /* DO NOT map the client window here. we used to do that, but it is bogus.
       we need to set up the client's dimensions and everything before we
       send a mapnotify or we create race conditions.
    */

    /* reparent the client to the frame */
    XReparentWindow(obt_display, self->client->window, self->window, 0, 0);

    /*
      When reparenting the client window, it is usually not mapped yet, since
      this occurs from a MapRequest. However, in the case where Openbox is
      starting up, the window is already mapped, so we'll see an unmap event
      for it.
    */
    if (ob_state() == OB_STATE_STARTING)
        ++self->client->ignore_unmaps;

    /* select the event mask on the client's parent (to receive config/map
       req's) the ButtonPress is to catch clicks on the client border */
    XSelectInput(obt_display, self->window, FRAME_EVENTMASK);

    /* set all the windows for the frame in the window_map */
    window_add(&self->window, CLIENT_AS_WINDOW(self->client));
    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
        window_add(&self->strip[i], CLIENT_AS_WINDOW(self->client));
}

static gboolean find_reparent(XEvent *e, gpointer data)
{
    const ObFrame *self = data;

    /* Find ReparentNotify events for the window that aren't being reparented into the
       frame, thus the client reparenting itself off the frame. */
    return e->type == ReparentNotify && e->xreparent.window == self->client->window &&
        e->xreparent.parent != self->window;
}

void frame_release_client(ObFrame *self)
{
    gint i;

    /* if there was any animation going on, kill it */
    if (self->iconify_animation_timer)
        g_source_remove(self->iconify_animation_timer);

    /* check if the app has already reparented its window away */
    if (!xqueue_exists_local(find_reparent, self)) {
        /* according to the ICCCM - if the client doesn't reparent itself,
           then we will reparent the window to root for them */
        XReparentWindow(obt_display, self->client->window, obt_root(ob_screen),
                        self->client->area.x, self->client->area.y);
    }

    /* remove all the windows for the frame from the window_map */
    window_remove(self->window);
    for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
        window_remove(self->strip[i]);

    if (self->flash_timer) g_source_remove(self->flash_timer);
}

gboolean frame_next_context_from_string(gchar *names, ObFrameContext *cx)
{
    gchar *p, *n;

    if (!*names) /* empty string */
        return FALSE;

    /* find the first space */
    for (p = names; *p; p = g_utf8_next_char(p)) {
        const gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c)) break;
    }

    if (p == names) {
        /* leading spaces in the string */
        n = g_utf8_next_char(names);
        if (!frame_next_context_from_string(n, cx))
            return FALSE;
    } else {
        n = p;
        if (*p) {
            /* delete the space with null zero(s) */
            while (n < g_utf8_next_char(p))
                *(n++) = '\0';
        }

        *cx = frame_context_from_string(names);

        /* find the next non-space */
        for (; *n; n = g_utf8_next_char(n)) {
            const gunichar c = g_utf8_get_char(n);
            if (!g_unichar_isspace(c)) break;
        }
    }

    /* delete everything we just read (copy everything at n to the start of
       the string */
    for (p = names; *n; ++p, ++n)
        *p = *n;
    *p = *n;

    return TRUE;
}

ObFrameContext frame_context_from_string(const gchar *name)
{
    if (!g_ascii_strcasecmp("Desktop", name))
        return OB_FRAME_CONTEXT_DESKTOP;
    else if (!g_ascii_strcasecmp("Root", name))
        return OB_FRAME_CONTEXT_ROOT;
    else if (!g_ascii_strcasecmp("Client", name))
        return OB_FRAME_CONTEXT_CLIENT;
    else if (!g_ascii_strcasecmp("Titlebar", name))
        return OB_FRAME_CONTEXT_TITLEBAR;
    else if (!g_ascii_strcasecmp("Frame", name))
        return OB_FRAME_CONTEXT_FRAME;
    else if (!g_ascii_strcasecmp("TLCorner", name))
        return OB_FRAME_CONTEXT_TLCORNER;
    else if (!g_ascii_strcasecmp("TRCorner", name))
        return OB_FRAME_CONTEXT_TRCORNER;
    else if (!g_ascii_strcasecmp("BLCorner", name))
        return OB_FRAME_CONTEXT_BLCORNER;
    else if (!g_ascii_strcasecmp("BRCorner", name))
        return OB_FRAME_CONTEXT_BRCORNER;
    else if (!g_ascii_strcasecmp("Top", name))
        return OB_FRAME_CONTEXT_TOP;
    else if (!g_ascii_strcasecmp("Bottom", name))
        return OB_FRAME_CONTEXT_BOTTOM;
    else if (!g_ascii_strcasecmp("Left", name))
        return OB_FRAME_CONTEXT_LEFT;
    else if (!g_ascii_strcasecmp("Right", name))
        return OB_FRAME_CONTEXT_RIGHT;
    else if (!g_ascii_strcasecmp("Maximize", name))
        return OB_FRAME_CONTEXT_MAXIMIZE;
    else if (!g_ascii_strcasecmp("AllDesktops", name))
        return OB_FRAME_CONTEXT_ALLDESKTOPS;
    else if (!g_ascii_strcasecmp("Shade", name))
        return OB_FRAME_CONTEXT_SHADE;
    else if (!g_ascii_strcasecmp("Iconify", name))
        return OB_FRAME_CONTEXT_ICONIFY;
    else if (!g_ascii_strcasecmp("Icon", name))
        return OB_FRAME_CONTEXT_ICON;
    else if (!g_ascii_strcasecmp("Close", name))
        return OB_FRAME_CONTEXT_CLOSE;
    else if (!g_ascii_strcasecmp("MoveResize", name))
        return OB_FRAME_CONTEXT_MOVE_RESIZE;
    else if (!g_ascii_strcasecmp("Dock", name))
        return OB_FRAME_CONTEXT_DOCK;

    return OB_FRAME_CONTEXT_NONE;
}

ObFrameContext frame_context_from_decor_hit(ObDecorHit hit)
{
    switch (hit) {
    case OB_DECOR_HIT_CLIENT:   return OB_FRAME_CONTEXT_CLIENT;
    case OB_DECOR_HIT_TITLEBAR: return OB_FRAME_CONTEXT_TITLEBAR;
    case OB_DECOR_HIT_FRAME:    return OB_FRAME_CONTEXT_FRAME;
    case OB_DECOR_HIT_TOP:      return OB_FRAME_CONTEXT_TOP;
    case OB_DECOR_HIT_BOTTOM:   return OB_FRAME_CONTEXT_BOTTOM;
    case OB_DECOR_HIT_LEFT:     return OB_FRAME_CONTEXT_LEFT;
    case OB_DECOR_HIT_RIGHT:    return OB_FRAME_CONTEXT_RIGHT;
    case OB_DECOR_HIT_TLCORNER: return OB_FRAME_CONTEXT_TLCORNER;
    case OB_DECOR_HIT_TRCORNER: return OB_FRAME_CONTEXT_TRCORNER;
    case OB_DECOR_HIT_BLCORNER: return OB_FRAME_CONTEXT_BLCORNER;
    case OB_DECOR_HIT_BRCORNER: return OB_FRAME_CONTEXT_BRCORNER;
    case OB_DECOR_HIT_MENU:     return OB_FRAME_CONTEXT_ICON;
    case OB_DECOR_HIT_MINIMIZE: return OB_FRAME_CONTEXT_ICONIFY;
    case OB_DECOR_HIT_MAXIMIZE: return OB_FRAME_CONTEXT_MAXIMIZE;
    case OB_DECOR_HIT_CLOSE:    return OB_FRAME_CONTEXT_CLOSE;
    case OB_DECOR_HIT_NONE:
    default:                    return OB_FRAME_CONTEXT_NONE;
    }
}

ObFrameContext frame_context(ObClient *client, Window win, gint x, gint y)
{
    ObFrame *self;
    ObWindow *obwin;
    gint i, fx, fy;

    if (moveresize_in_progress)
        return OB_FRAME_CONTEXT_MOVE_RESIZE;

    if (win == obt_root(ob_screen))
        return OB_FRAME_CONTEXT_ROOT;
    if ((obwin = window_find(win))) {
        if (WINDOW_IS_DOCK(obwin)) {
          return OB_FRAME_CONTEXT_DOCK;
        }
    }
    if (client == NULL) return OB_FRAME_CONTEXT_NONE;
    if (win == client->window) {
        /* conceptually, this is the desktop, as far as users are
           concerned */
        if (client->type == OB_CLIENT_TYPE_DESKTOP)
            return OB_FRAME_CONTEXT_DESKTOP;
        return OB_FRAME_CONTEXT_CLIENT;
    }

    self = client->frame;

    /* translate to frame window coordinates */
    fx = x;
    fy = y;
    if (win != self->window) {
        for (i = 0; i < OB_FRAME_NUM_STRIPS; ++i)
            if (win == self->strip[i]) {
                fx += self->strip_area[i].x;
                fy += self->strip_area[i].y;
                break;
            }
        if (i == OB_FRAME_NUM_STRIPS)
            return OB_FRAME_CONTEXT_NONE;
    }

    if (!self->decorated) {
        /* an undecorated frame only exposes itself around a shaped client */
        return OB_FRAME_CONTEXT_FRAME;
    }

    {
        ObFrameContext con = frame_context_from_decor_hit(
            decor_hit_test(&self->geom, &self->dstate, fx, fy));

        /* the client window covers its own area, so a hit there means the
           frame window itself got the event (e.g. around a shaped client) */
        if (con == OB_FRAME_CONTEXT_CLIENT)
            return OB_FRAME_CONTEXT_FRAME;
        return con;
    }
}

void frame_client_gravity(ObFrame *self, gint *x, gint *y)
{
    /* horizontal */
    switch (self->client->gravity) {
    default:
    case NorthWestGravity:
    case SouthWestGravity:
    case WestGravity:
        break;

    case NorthGravity:
    case SouthGravity:
    case CenterGravity:
        /* the middle of the client will be the middle of the frame */
        *x -= (self->size.right - self->size.left) / 2;
        break;

    case NorthEastGravity:
    case SouthEastGravity:
    case EastGravity:
        /* the right side of the client will be the right side of the frame */
        *x -= self->size.right + self->size.left -
            self->client->border_width * 2;
        break;

    case ForgetGravity:
    case StaticGravity:
        /* the client's position won't move */
        *x -= self->size.left - self->client->border_width;
        break;
    }

    /* vertical */
    switch (self->client->gravity) {
    default:
    case NorthWestGravity:
    case NorthEastGravity:
    case NorthGravity:
        break;

    case CenterGravity:
    case EastGravity:
    case WestGravity:
        /* the middle of the client will be the middle of the frame */
        *y -= (self->size.bottom - self->size.top) / 2;
        break;

    case SouthWestGravity:
    case SouthEastGravity:
    case SouthGravity:
        /* the bottom of the client will be the bottom of the frame */
        *y -= self->size.bottom + self->size.top -
            self->client->border_width * 2;
        break;

    case ForgetGravity:
    case StaticGravity:
        /* the client's position won't move */
        *y -= self->size.top - self->client->border_width;
        break;
    }
}

void frame_frame_gravity(ObFrame *self, gint *x, gint *y)
{
    /* horizontal */
    switch (self->client->gravity) {
    default:
    case NorthWestGravity:
    case WestGravity:
    case SouthWestGravity:
        break;
    case NorthGravity:
    case CenterGravity:
    case SouthGravity:
        /* the middle of the client will be the middle of the frame */
        *x += (self->size.right - self->size.left) / 2;
        break;
    case NorthEastGravity:
    case EastGravity:
    case SouthEastGravity:
        /* the right side of the client will be the right side of the frame */
        *x += self->size.right + self->size.left -
            self->client->border_width * 2;
        break;
    case StaticGravity:
    case ForgetGravity:
        /* the client's position won't move */
        *x += self->size.left - self->client->border_width;
        break;
    }

    /* vertical */
    switch (self->client->gravity) {
    default:
    case NorthWestGravity:
    case NorthGravity:
    case NorthEastGravity:
        break;
    case WestGravity:
    case CenterGravity:
    case EastGravity:
        /* the middle of the client will be the middle of the frame */
        *y += (self->size.bottom - self->size.top) / 2;
        break;
    case SouthWestGravity:
    case SouthGravity:
    case SouthEastGravity:
        /* the bottom of the client will be the bottom of the frame */
        *y += self->size.bottom + self->size.top -
            self->client->border_width * 2;
        break;
    case StaticGravity:
    case ForgetGravity:
        /* the client's position won't move */
        *y += self->size.top - self->client->border_width;
        break;
    }
}

void frame_rect_to_frame(ObFrame *self, Rect *r)
{
    r->width += self->size.left + self->size.right;
    r->height += self->size.top + self->size.bottom;
    frame_client_gravity(self, &r->x, &r->y);
}

void frame_rect_to_client(ObFrame *self, Rect *r)
{
    r->width -= self->size.left + self->size.right;
    r->height -= self->size.top + self->size.bottom;
    frame_frame_gravity(self, &r->x, &r->y);
}

static void flash_done(gpointer data)
{
    ObFrame *self = data;

    self->flash_timer = 0;
}

static gboolean flash_timeout(gpointer data)
{
    ObFrame *self = data;
    gint64 now = g_get_monotonic_time();

    if (now > self->flash_end)
        self->flashing = FALSE;

    if (!self->flashing) {
        frame_adjust_state(self);
        return FALSE; /* we are done */
    }

    self->flash_on = !self->flash_on;
    frame_adjust_state(self);

    return TRUE; /* go again */
}

void frame_flash_start(ObFrame *self)
{
    self->flash_on = self->focused;

    if (!self->flashing)
        self->flash_timer = g_timeout_add_full(G_PRIORITY_DEFAULT,
                                               600, flash_timeout, self,
                                               flash_done);
    self->flash_end = g_get_monotonic_time() + G_USEC_PER_SEC * 5;

    self->flashing = TRUE;
}

void frame_flash_stop(ObFrame *self)
{
    self->flashing = FALSE;
}

static gulong frame_animate_iconify_time_left(ObFrame *self,
                                              gint64 now)
{
    gint64 time = self->iconify_animation_end - now;
    /* no negative values */
    return MAX(time, 0);
}

static gboolean frame_animate_iconify(gpointer p)
{
    ObFrame *self = p;
    gint x, y, w, h;
    gint iconx, icony, iconw;
    gint64 now;
    gulong time;
    gboolean iconifying;
    gint titleh = MAX(1, self->size.top + self->invisible.top);

    if (self->client->icon_geometry.width == 0) {
        /* there is no icon geometry set so just go straight down */
        const Rect *a;

        a = screen_physical_area_monitor(screen_find_monitor(&self->area));
        iconx = self->area.x + self->area.width / 2 + 32;
        icony = a->y + a->height;
        iconw = 64;
    } else {
        iconx = self->client->icon_geometry.x;
        icony = self->client->icon_geometry.y;
        iconw = self->client->icon_geometry.width;
    }

    iconifying = self->iconify_animation_going > 0;

    /* how far do we have left to go ? */
    now = g_get_monotonic_time();
    time = frame_animate_iconify_time_left(self, now);

    if ((time > 0 && iconifying) || (time == 0 && !iconifying)) {
        /* start where the frame is supposed to be */
        x = self->area.x - self->invisible.left;
        y = self->area.y - self->invisible.top;
        w = self->area.width + self->invisible.left + self->invisible.right;
        h = self->area.height + self->invisible.top + self->invisible.bottom;
    } else {
        /* start at the icon */
        x = iconx;
        y = icony;
        w = iconw;
        h = titleh; /* just the titlebar */
    }

    if (time > 0) {
        glong dx, dy, dw;
        glong elapsed;

        dx = self->area.x - self->invisible.left - iconx;
        dy = self->area.y - self->invisible.top - icony;
        dw = self->area.width + self->invisible.left +
            self->invisible.right - iconw;
         /* if restoring, we move in the opposite direction */
        if (!iconifying) { dx = -dx; dy = -dy; dw = -dw; }

        elapsed = FRAME_ANIMATE_ICONIFY_TIME - time;
        x = x - (dx * elapsed) / FRAME_ANIMATE_ICONIFY_TIME;
        y = y - (dy * elapsed) / FRAME_ANIMATE_ICONIFY_TIME;
        w = w - (dw * elapsed) / FRAME_ANIMATE_ICONIFY_TIME;
        h = titleh; /* just the titlebar */
    }

    XMoveResizeWindow(obt_display, self->window, x, y, MAX(1, w), MAX(1, h));
    XFlush(obt_display);

    return time > 0; /* repeat until we're out of time */
}

void frame_end_iconify_animation(gpointer data)
{
    ObFrame *self = data;
    /* see if there is an animation going */
    if (self->iconify_animation_going == 0) return;

    if (!self->visible)
        XUnmapWindow(obt_display, self->window);
    else {
        /* Send a ConfigureNotify when the animation is done, this fixes
           KDE's pager showing the window in the wrong place.  since the
           window is mapped at a different location and is then moved, we
           need to send the synthetic configurenotify, since apps may have
           read the position when the client mapped, apparently. */
        client_reconfigure(self->client, TRUE);
    }

    /* we're not animating any more ! */
    self->iconify_animation_going = 0;
    self->iconify_animation_timer = 0;

    XMoveResizeWindow(obt_display, self->window,
                      self->area.x - self->invisible.left,
                      self->area.y - self->invisible.top,
                      MAX(1, self->area.width + self->invisible.left +
                          self->invisible.right),
                      MAX(1, self->area.height + self->invisible.top +
                          self->invisible.bottom));
    /* we delay re-rendering until after we're done animating */
    frame_render(self);
    XFlush(obt_display);
}

void frame_begin_iconify_animation(ObFrame *self, gboolean iconifying)
{
    gulong time;
    gboolean new_anim = FALSE;
    gboolean set_end = TRUE;
    gint64 now;

    /* if there is no titlebar, just don't animate for now
       XXX it would be nice tho.. */
    if (!self->decorated || !(self->decorations & OB_FRAME_DECOR_TITLEBAR))
        return;

    /* get the current time */
    now = g_get_monotonic_time();

    /* get how long until the end */
    time = FRAME_ANIMATE_ICONIFY_TIME;
    if (self->iconify_animation_going) {
        if (!!iconifying != (self->iconify_animation_going > 0)) {
            /* animation was already going on in the opposite direction */
            time = time - frame_animate_iconify_time_left(self, now);
        } else
            /* animation was already going in the same direction */
            set_end = FALSE;
    } else
        new_anim = TRUE;
    self->iconify_animation_going = iconifying ? 1 : -1;

    /* set the ending time */
    if (set_end)
        self->iconify_animation_end = now + time;

    if (new_anim) {
        if (self->iconify_animation_timer)
            g_source_remove(self->iconify_animation_timer);
        self->iconify_animation_timer =
            g_timeout_add_full(G_PRIORITY_DEFAULT,
                               FRAME_ANIMATE_ICONIFY_STEP_TIME,
                               frame_animate_iconify, self,
                               frame_end_iconify_animation);


        /* do the first step */
        frame_animate_iconify(self);

        /* show it during the animation even if it is not "visible" */
        if (!self->visible)
            XMapWindow(obt_display, self->window);
    }
}

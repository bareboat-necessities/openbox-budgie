/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   decor.c for the Openbox Budgie window manager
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

/* Backend-independent decoration geometry helpers.  These only use the
   ObDecorGeometry produced by a backend, so rendering, input and placement
   share exactly the same numbers. */

#include "decor.h"

static gboolean in_rect(const ObDecorRect *r, gint x, gint y)
{
    return x >= r->x && y >= r->y &&
        x < r->x + r->width && y < r->y + r->height;
}

void decor_visible_rect(const ObDecorGeometry *g, ObDecorRect *r)
{
    r->x = g->invisible.left;
    r->y = g->invisible.top;
    r->width = MAX(0, g->width - g->invisible.left - g->invisible.right);
    r->height = MAX(0, g->height - g->invisible.top - g->invisible.bottom);
}

void decor_client_rect(const ObDecorGeometry *g, ObDecorRect *r)
{
    r->x = g->invisible.left + g->visible.left;
    r->y = g->invisible.top + g->visible.top;
    r->width = MAX(0, g->width - g->invisible.left - g->invisible.right -
                   g->visible.left - g->visible.right);
    r->height = MAX(0, g->height - g->invisible.top - g->invisible.bottom -
                    g->visible.top - g->visible.bottom);
}

/* Reduce a resize classification to what the window allows. */
static ObDecorHit restrict_resize(ObDecorHit hit, gboolean h, gboolean v,
                                  gboolean visible_area)
{
    ObDecorHit none = visible_area ? OB_DECOR_HIT_FRAME : OB_DECOR_HIT_NONE;

    switch (hit) {
    case OB_DECOR_HIT_TLCORNER:
    case OB_DECOR_HIT_TRCORNER:
    case OB_DECOR_HIT_BLCORNER:
    case OB_DECOR_HIT_BRCORNER:
        if (h && v) return hit;
        if (h) return (hit == OB_DECOR_HIT_TLCORNER ||
                       hit == OB_DECOR_HIT_BLCORNER) ?
                   OB_DECOR_HIT_LEFT : OB_DECOR_HIT_RIGHT;
        if (v) return (hit == OB_DECOR_HIT_TLCORNER ||
                       hit == OB_DECOR_HIT_TRCORNER) ?
                   OB_DECOR_HIT_TOP : OB_DECOR_HIT_BOTTOM;
        return none;
    case OB_DECOR_HIT_LEFT:
    case OB_DECOR_HIT_RIGHT:
        return h ? hit : none;
    case OB_DECOR_HIT_TOP:
    case OB_DECOR_HIT_BOTTOM:
        return v ? hit : none;
    default:
        return hit;
    }
}

static ObDecorHit classify_edges(const ObDecorRect *vis, gint corner,
                                 gint x, gint y)
{
    gboolean near_top = y < vis->y + corner;
    gboolean near_bottom = y >= vis->y + vis->height - corner;
    gboolean near_left = x < vis->x + corner;
    gboolean near_right = x >= vis->x + vis->width - corner;
    gboolean left = x < vis->x + vis->width / 2;
    gboolean top = y < vis->y + vis->height / 2;

    if ((near_top || near_bottom) && (near_left || near_right)) {
        if (top)
            return left ? OB_DECOR_HIT_TLCORNER : OB_DECOR_HIT_TRCORNER;
        else
            return left ? OB_DECOR_HIT_BLCORNER : OB_DECOR_HIT_BRCORNER;
    }
    return OB_DECOR_HIT_NONE;
}

ObDecorHit decor_hit_test(const ObDecorGeometry *g, const ObDecorState *st,
                          gint x, gint y)
{
    ObDecorRect vis, client;
    gboolean h, v, maximized, has_title;
    gint i, corner;
    ObDecorHit hit;

    if (x < 0 || y < 0 || x >= g->width || y >= g->height)
        return OB_DECOR_HIT_NONE;

    for (i = 0; i < g->n_buttons; ++i) {
        if (in_rect(&g->buttons[i].rect, x, y)) {
            switch (g->buttons[i].type) {
            case OB_DECOR_BUTTON_MENU:     return OB_DECOR_HIT_MENU;
            case OB_DECOR_BUTTON_MINIMIZE: return OB_DECOR_HIT_MINIMIZE;
            case OB_DECOR_BUTTON_MAXIMIZE: return OB_DECOR_HIT_MAXIMIZE;
            case OB_DECOR_BUTTON_CLOSE:    return OB_DECOR_HIT_CLOSE;
            default: break;
            }
        }
    }

    maximized = (st->flags & (OB_DECOR_FLAG_MAXIMIZED |
                              OB_DECOR_FLAG_FULLSCREEN)) != 0;
    h = !maximized && (st->flags & OB_DECOR_FLAG_ALLOWS_HRESIZE);
    v = !maximized && !(st->flags & OB_DECOR_FLAG_SHADED) &&
        (st->flags & OB_DECOR_FLAG_ALLOWS_VRESIZE);
    /* tiled windows only resize on the edge facing the screen center */
    has_title = st->type != OB_DECOR_TYPE_BORDER && g->visible.top > 0 &&
        g->title.height > 0;
    corner = MAX(g->corner_grab, 1);

    decor_visible_rect(g, &vis);
    decor_client_rect(g, &client);

    if (!in_rect(&vis, x, y)) {
        /* the invisible border: only the resize part reacts */
        if ((x < vis.x && vis.x - x > g->resize.left) ||
            (x >= vis.x + vis.width && x - (vis.x + vis.width) >= g->resize.right) ||
            (y < vis.y && vis.y - y > g->resize.top) ||
            (y >= vis.y + vis.height && y - (vis.y + vis.height) >= g->resize.bottom))
            return OB_DECOR_HIT_NONE;

        hit = classify_edges(&vis, corner, x, y);
        if (hit == OB_DECOR_HIT_NONE) {
            if (x < vis.x) hit = OB_DECOR_HIT_LEFT;
            else if (x >= vis.x + vis.width) hit = OB_DECOR_HIT_RIGHT;
            else if (y < vis.y) hit = OB_DECOR_HIT_TOP;
            else hit = OB_DECOR_HIT_BOTTOM;
        }
        if (st->flags & OB_DECOR_FLAG_TILED_LEFT &&
            hit != OB_DECOR_HIT_RIGHT)
            return OB_DECOR_HIT_NONE;
        if (st->flags & OB_DECOR_FLAG_TILED_RIGHT &&
            hit != OB_DECOR_HIT_LEFT)
            return OB_DECOR_HIT_NONE;
        return restrict_resize(hit, h, v, FALSE);
    }

    if (in_rect(&client, x, y))
        return OB_DECOR_HIT_CLIENT;

    /* inside the visible decorations */
    if (y < client.y) {
        /* the titlebar (or top border) */
        gboolean top_edge_resizes = g->resize.top == 0 &&
            y < vis.y + g->top_grab;

        if (top_edge_resizes) {
            if (x < vis.x + corner)
                hit = OB_DECOR_HIT_TLCORNER;
            else if (x >= vis.x + vis.width - corner)
                hit = OB_DECOR_HIT_TRCORNER;
            else
                hit = OB_DECOR_HIT_TOP;
            hit = restrict_resize(hit, h, v, TRUE);
            if (hit != OB_DECOR_HIT_FRAME)
                return hit;
        }
        if (has_title)
            return OB_DECOR_HIT_TITLEBAR;
        hit = classify_edges(&vis, corner, x, y);
        if (hit == OB_DECOR_HIT_NONE) hit = OB_DECOR_HIT_TOP;
        return restrict_resize(hit, h, v, TRUE);
    }

    hit = classify_edges(&vis, corner, x, y);
    if (hit == OB_DECOR_HIT_NONE) {
        if (x < client.x) hit = OB_DECOR_HIT_LEFT;
        else if (x >= client.x + client.width) hit = OB_DECOR_HIT_RIGHT;
        else hit = OB_DECOR_HIT_BOTTOM;
    }
    return restrict_resize(hit, h, v, TRUE);
}

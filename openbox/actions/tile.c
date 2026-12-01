/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   tile.c for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Tile <side>left|right</side>, ToggleTile <side>..., Untile:
   half-screen tiling as with org.gnome.mutter.keybindings
   toggle-tiled-left / toggle-tiled-right. */

#include "openbox/actions.h"
#include "openbox/client.h"

typedef struct {
    ObClientTile side;
    gboolean toggle;
} Options;

static gpointer setup(xmlNodePtr node, gboolean toggle, gboolean untile)
{
    Options *o = g_slice_new0(Options);
    xmlNodePtr n;

    o->toggle = toggle;
    o->side = untile ? OB_CLIENT_TILE_NONE : OB_CLIENT_TILE_LEFT;
    if (!untile && (n = obt_xml_find_node(node, "side"))) {
        gchar *s = obt_xml_node_string(n);
        if (!g_ascii_strcasecmp(s, "right"))
            o->side = OB_CLIENT_TILE_RIGHT;
        g_free(s);
    }
    return o;
}

static gpointer setup_tile(xmlNodePtr node) { return setup(node, FALSE, FALSE); }
static gpointer setup_toggle(xmlNodePtr node) { return setup(node, TRUE, FALSE); }
static gpointer setup_untile(xmlNodePtr node) { return setup(node, FALSE, TRUE); }

static void free_func(gpointer o)
{
    g_slice_free(Options, o);
}

static gboolean run_func(ObActionsData *data, gpointer options)
{
    Options *o = options;

    if (data->client) {
        actions_client_move(data, TRUE);
        if (o->toggle && data->client->tiled == o->side)
            client_tile(data->client, OB_CLIENT_TILE_NONE);
        else
            client_tile(data->client, o->side);
        actions_client_move(data, FALSE);
    }
    return FALSE;
}

void action_tile_startup(void)
{
    actions_register("Tile", setup_tile, free_func, run_func);
    actions_register("ToggleTile", setup_toggle, free_func, run_func);
    actions_register("Untile", setup_untile, free_func, run_func);
}

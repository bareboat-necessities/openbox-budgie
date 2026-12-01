/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   decor-probe.c for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* openbox-budgie-decor-probe: prints the decoration geometry produced by the GTK/libmetacity backend
   for a set of frame states and optionally renders sample frames to PNG.

   It uses the same backend as the window manager, so it shows what a theme
   gives (useful when troubleshooting themes) and the test-suite uses it to
   find buttons.  See --help. */

#include "openbox/decor.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>

static const struct { const gchar *name; ObDecorType type; guint flags; } cases[] = {
    { "normal-focused",   OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED },
    { "normal-unfocused", OB_DECOR_TYPE_NORMAL, 0 },
    { "maximized",        OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | OB_DECOR_FLAG_MAXIMIZED },
    { "tiled-left",       OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | OB_DECOR_FLAG_TILED_LEFT },
    { "shaded",           OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FOCUSED | OB_DECOR_FLAG_SHADED },
    { "dialog",           OB_DECOR_TYPE_DIALOG, OB_DECOR_FLAG_FOCUSED },
    { "utility",          OB_DECOR_TYPE_UTILITY, OB_DECOR_FLAG_FOCUSED },
    { "border",           OB_DECOR_TYPE_BORDER, OB_DECOR_FLAG_FOCUSED },
    { "fullscreen",       OB_DECOR_TYPE_NORMAL, OB_DECOR_FLAG_FULLSCREEN },
};

#define ALLOW (OB_DECOR_FLAG_ALLOWS_MENU | OB_DECOR_FLAG_ALLOWS_MINIMIZE | \
               OB_DECOR_FLAG_ALLOWS_MAXIMIZE | OB_DECOR_FLAG_ALLOWS_CLOSE | \
               OB_DECOR_FLAG_ALLOWS_HRESIZE | OB_DECOR_FLAG_ALLOWS_VRESIZE | \
               OB_DECOR_FLAG_ALLOWS_MOVE)

static const char *btn_name(ObDecorButtonType t)
{
    switch (t) {
    case OB_DECOR_BUTTON_MENU: return "menu";
    case OB_DECOR_BUTTON_MINIMIZE: return "minimize";
    case OB_DECOR_BUTTON_MAXIMIZE: return "maximize";
    case OB_DECOR_BUTTON_CLOSE: return "close";
    default: return "?";
    }
}

static ObDecorButtonState hover_close(ObDecorButtonType t, gpointer d)
{
    (void)d;
    return t == OB_DECOR_BUTTON_CLOSE ? OB_DECOR_BUTTON_STATE_PRELIGHT
        : OB_DECOR_BUTTON_STATE_NORMAL;
}

int main(int argc, char **argv)
{
    ObDecorSettings s;
    const gchar *png = NULL;
    GError *e = NULL;
    guint i;
    gint a, cw = 400, ch = 240;

    memset(&s, 0, sizeof(s));
    s.scale = 1;
    s.dpi = 96;
    s.button_layout = "menu:minimize,maximize,close";

    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "decor-probe: cannot open display\n");
        return 77;
    }
    for (a = 1; a < argc; ++a) {
        if (!strcmp(argv[a], "--theme") && a + 1 < argc) s.gtk_theme = argv[++a];
        else if (!strcmp(argv[a], "--scale") && a + 1 < argc) s.scale = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--composited")) s.composited = TRUE;
        else if (!strcmp(argv[a], "--layout") && a + 1 < argc) s.button_layout = argv[++a];
        else if (!strcmp(argv[a], "--font") && a + 1 < argc) s.titlebar_font = argv[++a];
        else if (!strcmp(argv[a], "--rtl")) s.rtl = TRUE;
        else if (!strcmp(argv[a], "--dark")) s.prefer_dark = TRUE;
        else if (!strcmp(argv[a], "--png") && a + 1 < argc) png = argv[++a];
        else if (!strcmp(argv[a], "--client") && a + 1 < argc) {
            gint w, h;
            gchar end;
            /* exactly WxH with positive sizes */
            if (sscanf(argv[++a], "%dx%d%c", &w, &h, &end) != 2 ||
                w <= 0 || h <= 0)
            {
                fprintf(stderr, "openbox-budgie-decor-probe: --client "
                        "needs WIDTHxHEIGHT, got \"%s\"\n", argv[a]);
                return 2;
            }
            cw = w;
            ch = h;
        }
        else if (!strcmp(argv[a], "--help")) {
            printf("usage: openbox-budgie-decor-probe [--theme NAME] "
                   "[--scale N] [--composited] [--rtl] [--dark]\n"
                   "       [--layout LAYOUT] [--font PANGO-FONT] "
                   "[--client WxH] [--png DIR]\n");
            return 0;
        }
    }

    if (!decor_startup(&s, &e)) {
        fprintf(stderr, "decor-probe: %s\n", e ? e->message : "failed");
        return 1;
    }
    printf("{\n  \"backend\": \"%s\",\n  \"cases\": [\n", decor_describe());
    for (i = 0; i < G_N_ELEMENTS(cases); ++i) {
        ObDecorState st = { cases[i].type, cases[i].flags | ALLOW, NULL, 0 };
        ObDecorGeometry g;
        gint b;

        decor_measure(&st, cw, ch, &g);
        printf("    {\"state\": \"%s\", \"visible\": [%d,%d,%d,%d], "
               "\"invisible\": [%d,%d,%d,%d], \"resize\": [%d,%d,%d,%d], "
               "\"size\": [%d,%d], \"title\": [%d,%d,%d,%d], "
               "\"radius\": [%u,%u,%u,%u], \"buttons\": [",
               cases[i].name,
               g.visible.left, g.visible.top, g.visible.right, g.visible.bottom,
               g.invisible.left, g.invisible.top, g.invisible.right, g.invisible.bottom,
               g.resize.left, g.resize.top, g.resize.right, g.resize.bottom,
               g.width, g.height, g.title.x, g.title.y, g.title.width, g.title.height,
               g.radius[0], g.radius[1], g.radius[2], g.radius[3]);
        for (b = 0; b < g.n_buttons; ++b)
            printf("%s{\"%s\": [%d,%d,%d,%d]}", b ? ", " : "",
                   btn_name(g.buttons[b].type), g.buttons[b].rect.x,
                   g.buttons[b].rect.y, g.buttons[b].rect.width,
                   g.buttons[b].rect.height);
        printf("]}%s\n", i + 1 < G_N_ELEMENTS(cases) ? "," : "");

        if (png && g.width > 0 && g.height > 0) {
            cairo_surface_t *surf =
                cairo_image_surface_create(CAIRO_FORMAT_ARGB32, g.width, g.height);
            cairo_t *cr = cairo_create(surf);
            gchar *path;
            ObDecorRect c;

            decor_draw(cr, &st, cw, ch, "Openbox Budgie — decoration probe",
                       hover_close, NULL, NULL);
            /* paint a client stand-in */
            decor_client_rect(&g, &c);
            cairo_set_source_rgb(cr, 0.95, 0.95, 0.95);
            cairo_rectangle(cr, c.x, c.y, c.width, c.height);
            cairo_fill(cr);
            cairo_destroy(cr);
            path = g_strdup_printf("%s/%s.png", png, cases[i].name);
            cairo_surface_write_to_png(surf, path);
            g_free(path);
            cairo_surface_destroy(surf);
        }
    }
    printf("  ]\n}\n");
    decor_shutdown();
    return 0;
}

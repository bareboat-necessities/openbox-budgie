/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   displaymodel.h for the Openbox Budgie window manager
   Copyright (c) 2026   Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* The X-independent half of the org.gnome.Mutter.DisplayConfig service:
   a snapshot of the outputs/modes (filled from XRandR by displayconfig.c),
   its serialization for GetCurrentState, validation of ApplyMonitorsConfig
   requests into a configuration, and persistence of configurations.

   Only what the X11 backend can really do is advertised: physical layout
   mode, a global integer UI scale (1 or 2), rotations/reflections the CRTC
   supports, and mirroring of outputs that share a mode size. */

#ifndef __ob_budgie_displaymodel_h
#define __ob_budgie_displaymodel_h

#include <glib.h>
#include <gio/gio.h>

#define DM_LAYOUT_MODE_PHYSICAL 2

/* org.gnome.Mutter.DisplayConfig methods */
typedef enum {
    DM_METHOD_VERIFY = 0,
    DM_METHOD_TEMPORARY = 1,
    DM_METHOD_PERSISTENT = 2
} DmMethod;

/* MetaMonitorTransform values */
typedef enum {
    DM_TRANSFORM_NORMAL,
    DM_TRANSFORM_90,
    DM_TRANSFORM_180,
    DM_TRANSFORM_270,
    DM_TRANSFORM_FLIPPED,
    DM_TRANSFORM_FLIPPED_90,
    DM_TRANSFORM_FLIPPED_180,
    DM_TRANSFORM_FLIPPED_270
} DmTransform;

typedef struct {
    gchar   *id;           /*!< unique per monitor, e.g. "1920x1080@60.000" */
    gint     width;
    gint     height;
    gdouble  refresh;
    gboolean interlaced;
    gboolean preferred;
    gulong   xid;          /*!< RRMode */
} DmMode;

typedef struct {
    gchar   *connector;    /*!< "HDMI-1" */
    gchar   *vendor;
    gchar   *product;
    gchar   *serial;
    gchar   *display_name;
    gint     width_mm;
    gint     height_mm;
    gboolean builtin;
    GPtrArray *modes;      /*!< DmMode* */
    /*! transforms the output's CRTCs can do, bit (1 << DmTransform) */
    guint    transforms;
    gulong   output_xid;

    /* current state */
    DmMode  *current;      /*!< NULL when the output is off */
    gint     x, y;
    DmTransform transform;
    gboolean primary;
} DmMonitor;

typedef struct {
    GPtrArray *monitors;   /*!< connected DmMonitor* */
    gint min_width, min_height;
    gint max_width, max_height;
    gint ui_scale;         /*!< the global integer scale in effect */
} DmState;

typedef struct {
    gchar *connector;
    DmMode *mode;          /*!< a copy owned by the configuration */
    gint x, y;
    DmTransform transform;
    gboolean primary;
} DmOutputConfig;

typedef struct {
    GPtrArray *outputs;    /*!< enabled DmOutputConfig*; others are off */
    gint scale;
} DmConfig;

DmState *dm_state_new(void);
void dm_state_free(DmState *s);
DmMonitor *dm_monitor_new(const gchar *connector);
void dm_monitor_free(DmMonitor *m);
DmMode *dm_mode_new(gint width, gint height, gdouble refresh,
                    gboolean interlaced, gulong xid);
DmMode *dm_mode_copy(const DmMode *m);
void dm_mode_free(DmMode *m);
DmMonitor *dm_state_find(DmState *s, const gchar *connector);
DmMode *dm_monitor_find_mode(DmMonitor *m, const gchar *id);

/*! Scales usable with a mode (global integer scaling on X11) */
GArray *dm_supported_scales(const DmMode *mode);

/*! The (u a(...) a(...) a{sv}) value returned by GetCurrentState */
GVariant *dm_state_to_variant(DmState *s, guint serial);

/*! Validate an ApplyMonitorsConfig logical_monitors argument
  ("a(iiduba(ssa{sv}))") against the current state.  On success returns a
  configuration; otherwise NULL and sets G_DBUS_ERROR_INVALID_ARGS. */
DmConfig *dm_config_from_variant(DmState *s, GVariant *logical_monitors,
                                 GError **error);

/*! The current configuration of a state */
DmConfig *dm_config_from_state(DmState *s);

void dm_config_free(DmConfig *c);

/*! Screen size in pixels needed by a configuration */
void dm_config_screen_size(const DmConfig *c, gint *w, gint *h);

/*! Physical size of an output in a configuration, after the transform */
void dm_output_config_size(const DmOutputConfig *o, gint *w, gint *h);

gboolean dm_config_equal(const DmConfig *a, const DmConfig *b);

/*! A key identifying the set of connected monitors (for persistence) */
gchar *dm_state_monitors_key(DmState *s);

/*! Persistence: store/load the configuration for the current monitor set
  in a GKeyFile.  Loading validates against the state like a D-Bus
  request. */
void dm_config_save(GKeyFile *kf, DmState *s, const DmConfig *c);
DmConfig *dm_config_load(GKeyFile *kf, DmState *s);

#endif

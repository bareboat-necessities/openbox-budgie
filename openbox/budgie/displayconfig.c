/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   displayconfig.c for the Openbox Budgie window manager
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

/* org.gnome.Mutter.DisplayConfig backed by XRandR.

   Consumers in Debian 13's Budgie session and what they use:
    - budgie-control-center (Displays panel): GetCurrentState,
      ApplyMonitorsConfig, MonitorsChanged, ApplyMonitorsConfigAllowed;
    - gnome-settings-daemon 48 power plugin: PowerSaveMode (DPMS when idle),
      HasExternalMonitor (lid handling), Backlight (fallback only).
   Only those members are exported.  PERSISTENT changes are confirmed by
   the user (or reverted after 20 seconds, as in mutter) and stored per set
   of connected monitors in $XDG_CONFIG_HOME/openbox-budgie/monitors.ini,
   which is applied at startup and on hotplug. */

#include "displayconfig.h"
#include "displaymodel.h"
#include "settings.h"
#include "budgie.h"
#include "../openbox.h"
#include "../debug.h"
#include "../gtkui.h"
#include "gettext.h"
#include "obt/display.h"
#include "obt/paths.h"

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/dpms.h>
#include <gtk/gtk.h>
#include <string.h>

/* runtime messages are logged, not shown in dialogs (see debug.c) */
#undef G_LOG_DOMAIN
#define G_LOG_DOMAIN "OpenboxBudgie"

#define NAME  "org.gnome.Mutter.DisplayConfig"
#define PATH  "/org/gnome/Mutter/DisplayConfig"
#define IFACE "org.gnome.Mutter.DisplayConfig"
#define CONFIRM_SECONDS 20

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='org.gnome.Mutter.DisplayConfig'>"
    "    <method name='GetCurrentState'>"
    "      <arg name='serial' direction='out' type='u'/>"
    "      <arg name='monitors' direction='out'"
    "           type='a((ssss)a(siiddada{sv})a{sv})'/>"
    "      <arg name='logical_monitors' direction='out'"
    "           type='a(iiduba(ssss)a{sv})'/>"
    "      <arg name='properties' direction='out' type='a{sv}'/>"
    "    </method>"
    "    <method name='ApplyMonitorsConfig'>"
    "      <arg name='serial' direction='in' type='u'/>"
    "      <arg name='method' direction='in' type='u'/>"
    "      <arg name='logical_monitors' direction='in'"
    "           type='a(iiduba(ssa{sv}))'/>"
    "      <arg name='properties' direction='in' type='a{sv}'/>"
    "    </method>"
    "    <signal name='MonitorsChanged'/>"
    "    <property name='PowerSaveMode' type='i' access='readwrite'/>"
    "    <property name='HasExternalMonitor' type='b' access='read'/>"
    "    <property name='ApplyMonitorsConfigAllowed' type='b' access='read'/>"
    "    <property name='PanelOrientationManaged' type='b' access='read'/>"
    "    <property name='NightLightSupported' type='b' access='read'/>"
    "    <property name='Backlight' type='(uaa{sv})' access='read'/>"
    "  </interface>"
    "</node>";

static GDBusConnection *conn = NULL;
static GDBusNodeInfo *node_info = NULL;
static guint reg_id = 0, own_id = 0;
static guint serial = 1;
static DmState *state = NULL;
static gboolean have_randr = FALSE;
static gint randr_event_base = 0;
static guint changed_id = 0;
static gchar *last_monitors_key = NULL;
static gboolean have_external = FALSE;
static gint power_save_mode = 0;

/* pending confirmation of a persistent change */
static DmConfig *previous = NULL;
static GtkWidget *confirm_dialog = NULL;
static guint confirm_timer = 0;
static gint confirm_left = 0;

static void monitors_changed(void);

/* ---------------------------------------------------------------------- */
/* XRandR snapshot                                                         */

static guint transform_rotation(DmTransform t)
{
    switch (t) {
    case DM_TRANSFORM_90:          return RR_Rotate_90;
    case DM_TRANSFORM_180:         return RR_Rotate_180;
    case DM_TRANSFORM_270:         return RR_Rotate_270;
    case DM_TRANSFORM_FLIPPED:     return RR_Rotate_0 | RR_Reflect_X;
    case DM_TRANSFORM_FLIPPED_90:  return RR_Rotate_90 | RR_Reflect_X;
    case DM_TRANSFORM_FLIPPED_180: return RR_Rotate_180 | RR_Reflect_X;
    case DM_TRANSFORM_FLIPPED_270: return RR_Rotate_270 | RR_Reflect_X;
    default:                       return RR_Rotate_0;
    }
}

static DmTransform rotation_transform(Rotation r)
{
    gboolean flip = (r & RR_Reflect_X) != 0;
    if (r & RR_Rotate_90)
        return flip ? DM_TRANSFORM_FLIPPED_90 : DM_TRANSFORM_90;
    if (r & RR_Rotate_180)
        return flip ? DM_TRANSFORM_FLIPPED_180 : DM_TRANSFORM_180;
    if (r & RR_Rotate_270)
        return flip ? DM_TRANSFORM_FLIPPED_270 : DM_TRANSFORM_270;
    return flip ? DM_TRANSFORM_FLIPPED : DM_TRANSFORM_NORMAL;
}

static guint supported_transforms(Rotation rotations)
{
    guint t, mask = 0;
    for (t = DM_TRANSFORM_NORMAL; t <= DM_TRANSFORM_FLIPPED_270; ++t) {
        guint need = transform_rotation(t);
        if ((rotations & need) == need) mask |= 1u << t;
    }
    return mask | (1u << DM_TRANSFORM_NORMAL);
}

static void parse_edid(DmMonitor *m, Display *d, RROutput output)
{
    Atom edid_atom = XInternAtom(d, "EDID", True), type;
    unsigned char *data = NULL;
    unsigned long n, after;
    int fmt;
    gint i;

    if (edid_atom == None) return;
    if (XRRGetOutputProperty(d, output, edid_atom, 0, 128, False, False,
                             AnyPropertyType, &type, &fmt, &n, &after,
                             &data) != Success || !data)
        return;
    if (n >= 128 && fmt == 8 && data[0] == 0x00 && data[1] == 0xff) {
        gchar vendor[4];
        guint16 mid = (data[8] << 8) | data[9];
        vendor[0] = 'A' + ((mid >> 10) & 0x1f) - 1;
        vendor[1] = 'A' + ((mid >> 5) & 0x1f) - 1;
        vendor[2] = 'A' + (mid & 0x1f) - 1;
        vendor[3] = '\0';
        g_free(m->vendor);
        m->vendor = g_strdup(vendor);
        g_free(m->product);
        m->product = g_strdup_printf("0x%04x", data[10] | (data[11] << 8));
        g_free(m->serial);
        m->serial = g_strdup_printf("0x%08x", data[12] | (data[13] << 8) |
                                    (data[14] << 16) |
                                    ((guint)data[15] << 24));
        /* descriptors: 0xfc monitor name, 0xff serial string */
        for (i = 54; i + 18 <= 126; i += 18) {
            if (data[i] == 0 && data[i + 1] == 0 && data[i + 3] == 0xfc) {
                gchar name[14];
                gint j;
                memcpy(name, data + i + 5, 13);
                name[13] = '\0';
                for (j = 0; j < 13; ++j)
                    if (name[j] == '\n' || name[j] == '\r') name[j] = '\0';
                g_strstrip(name);
                if (*name) {
                    g_free(m->display_name);
                    m->display_name = g_strdup(name);
                }
            }
        }
    }
    XFree(data);
}

static gint ui_scale(void)
{
    gint s = budgie_settings_scaling_factor();
    return s > 0 ? MIN(s, 2) : 1;
}

static DmState *snapshot(void)
{
    Display *d = obt_display;
    Window root = obt_root(ob_screen);
    XRRScreenResources *res;
    RROutput primary;
    DmState *s;
    gint i, j;

    s = dm_state_new();
    s->ui_scale = ui_scale();
    XRRGetScreenSizeRange(d, root, &s->min_width, &s->min_height,
                          &s->max_width, &s->max_height);

    res = XRRGetScreenResourcesCurrent(d, root);
    if (!res) return s;
    primary = XRRGetOutputPrimary(d, root);

    for (i = 0; i < res->noutput; ++i) {
        XRROutputInfo *oi = XRRGetOutputInfo(d, res, res->outputs[i]);
        DmMonitor *m;

        if (!oi) continue;
        if (oi->connection != RR_Connected || oi->nmode == 0) {
            XRRFreeOutputInfo(oi);
            continue;
        }
        m = dm_monitor_new(oi->name);
        m->output_xid = res->outputs[i];
        m->width_mm = oi->mm_width;
        m->height_mm = oi->mm_height;
        m->builtin = g_str_has_prefix(oi->name, "eDP") ||
            g_str_has_prefix(oi->name, "LVDS") ||
            g_str_has_prefix(oi->name, "DSI");
        parse_edid(m, d, res->outputs[i]);

        for (j = 0; j < oi->nmode; ++j) {
            gint k;
            for (k = 0; k < res->nmode; ++k) {
                XRRModeInfo *mi = &res->modes[k];
                gdouble refresh = 0;
                DmMode *mode;
                gboolean interlaced;

                if (mi->id != oi->modes[j]) continue;
                interlaced = (mi->modeFlags & RR_Interlace) != 0;
                if (mi->hTotal && mi->vTotal) {
                    refresh = (gdouble)mi->dotClock /
                        ((gdouble)mi->hTotal * (gdouble)mi->vTotal);
                    if (interlaced) refresh *= 2;
                    if (mi->modeFlags & RR_DoubleScan) refresh /= 2;
                }
                mode = dm_mode_new(mi->width, mi->height, refresh,
                                   interlaced, mi->id);
                /* identical timings would give duplicate ids */
                if (dm_monitor_find_mode(m, mode->id)) {
                    dm_mode_free(mode);
                    break;
                }
                mode->preferred = j < oi->npreferred;
                g_ptr_array_add(m->modes, mode);
                break;
            }
        }

        /* transforms: what all of the output's CRTCs can do */
        if (oi->ncrtc > 0) {
            Rotation rot = 0xffff;
            for (j = 0; j < oi->ncrtc; ++j) {
                XRRCrtcInfo *ci = XRRGetCrtcInfo(d, res, oi->crtcs[j]);
                if (ci) {
                    rot &= ci->rotations;
                    XRRFreeCrtcInfo(ci);
                }
            }
            m->transforms = supported_transforms(rot);
        }

        if (oi->crtc) {
            XRRCrtcInfo *ci = XRRGetCrtcInfo(d, res, oi->crtc);
            if (ci && ci->mode) {
                guint k;
                for (k = 0; k < m->modes->len; ++k) {
                    DmMode *mode = g_ptr_array_index(m->modes, k);
                    if (mode->xid == ci->mode) m->current = mode;
                }
                m->x = ci->x;
                m->y = ci->y;
                m->transform = rotation_transform(ci->rotation);
            }
            if (ci) XRRFreeCrtcInfo(ci);
        }
        m->primary = res->outputs[i] == primary;
        if (m->modes->len)
            g_ptr_array_add(s->monitors, m);
        else
            dm_monitor_free(m);
        XRRFreeOutputInfo(oi);
    }
    XRRFreeScreenResources(res);

    /* without an explicit primary, the first active output is */
    {
        gboolean any = FALSE;
        guint k;
        for (k = 0; k < s->monitors->len; ++k)
            any |= ((DmMonitor*)g_ptr_array_index(s->monitors, k))->primary &&
                ((DmMonitor*)g_ptr_array_index(s->monitors, k))->current;
        for (k = 0; !any && k < s->monitors->len; ++k) {
            DmMonitor *m = g_ptr_array_index(s->monitors, k);
            if (m->current) { m->primary = TRUE; any = TRUE; }
        }
    }
    return s;
}

static void refresh_state(void)
{
    DmState *s = snapshot();
    guint i;
    gboolean ext = FALSE;

    dm_state_free(state);
    state = s;
    for (i = 0; i < state->monitors->len; ++i)
        ext |= !((DmMonitor*)g_ptr_array_index(state->monitors, i))->builtin;
    have_external = ext;
}

/* ---------------------------------------------------------------------- */
/* applying                                                                */

static gboolean apply_config(const DmConfig *c, GError **error)
{
    Display *d = obt_display;
    Window root = obt_root(ob_screen);
    XRRScreenResources *res;
    GArray *used;
    gint w, h, i;
    guint k;
    gboolean ok = TRUE;

    res = XRRGetScreenResourcesCurrent(d, root);
    if (!res) {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                    "Unable to read XRandR resources");
        return FALSE;
    }
    dm_config_screen_size(c, &w, &h);
    used = g_array_new(FALSE, FALSE, sizeof(RRCrtc));

    XGrabServer(d);

    /* 1. switch off CRTCs that are not part of the new layout or would not
          fit the new screen size */
    for (i = 0; i < res->ncrtc; ++i) {
        XRRCrtcInfo *ci = XRRGetCrtcInfo(d, res, res->crtcs[i]);
        gboolean keep = FALSE;

        if (!ci) continue;
        if (ci->mode != None && ci->noutput > 0) {
            for (k = 0; k < c->outputs->len; ++k) {
                DmOutputConfig *o = g_ptr_array_index(c->outputs, k);
                DmMonitor *m = dm_state_find(state, o->connector);
                gint ow, oh;
                dm_output_config_size(o, &ow, &oh);
                if (m && m->output_xid == ci->outputs[0] &&
                    ci->x + (gint)ci->width <= w &&
                    ci->y + (gint)ci->height <= h)
                    keep = TRUE;
            }
            if (!keep)
                XRRSetCrtcConfig(d, res, res->crtcs[i], CurrentTime, 0, 0,
                                 None, RR_Rotate_0, NULL, 0);
        }
        XRRFreeCrtcInfo(ci);
    }

    /* 2. the screen size: keep the DPI at 96 */
    XRRSetScreenSize(d, root, w, h, (gint)(w * 25.4 / 96.0 + 0.5),
                     (gint)(h * 25.4 / 96.0 + 0.5));

    /* 3. configure each enabled output on a CRTC it can use */
    for (k = 0; k < c->outputs->len; ++k) {
        DmOutputConfig *o = g_ptr_array_index(c->outputs, k);
        DmMonitor *m = dm_state_find(state, o->connector);
        XRROutputInfo *oi;
        RRCrtc crtc = None;
        RROutput out;
        Status st;
        gint j;
        guint u;

        if (!m) continue;
        out = m->output_xid;
        oi = XRRGetOutputInfo(d, res, out);
        if (!oi) continue;

        if (oi->crtc) {
            gboolean taken = FALSE;
            for (u = 0; u < used->len; ++u)
                taken |= g_array_index(used, RRCrtc, u) == oi->crtc;
            if (!taken) crtc = oi->crtc;
        }
        for (j = 0; crtc == None && j < oi->ncrtc; ++j) {
            XRRCrtcInfo *ci = XRRGetCrtcInfo(d, res, oi->crtcs[j]);
            gboolean taken = FALSE;
            for (u = 0; u < used->len; ++u)
                taken |= g_array_index(used, RRCrtc, u) == oi->crtcs[j];
            if (ci && !taken && (ci->noutput == 0 || ci->mode == None))
                crtc = oi->crtcs[j];
            if (ci) XRRFreeCrtcInfo(ci);
        }
        XRRFreeOutputInfo(oi);

        if (crtc == None) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                        "No free CRTC for %s", o->connector);
            ok = FALSE;
            break;
        }
        st = XRRSetCrtcConfig(d, res, crtc, CurrentTime, o->x, o->y,
                              o->mode->xid, transform_rotation(o->transform),
                              &out, 1);
        if (st != RRSetConfigSuccess) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                        "XRandR refused the mode for %s", o->connector);
            ok = FALSE;
            break;
        }
        g_array_append_val(used, crtc);
        if (o->primary)
            XRRSetOutputPrimary(d, root, out);
    }

    XUngrabServer(d);
    XSync(d, False);
    g_array_free(used, TRUE);
    XRRFreeScreenResources(res);

    if (ok && c->scale != ui_scale()) {
        GSettings *iface = settings_get("org.gnome.desktop.interface");
        if (iface)
            g_settings_set_uint(iface, "scaling-factor", c->scale);
    }
    return ok;
}

static gchar *config_path(void)
{
    return g_build_filename(g_get_user_config_dir(), OB_CONFIG_DIR_NAME,
                            "monitors.ini", NULL);
}

static void store_config(const DmConfig *c)
{
    GKeyFile *kf = g_key_file_new();
    gchar *path = config_path(), *dir;
    GError *e = NULL;

    g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    dm_config_save(kf, state, c);
    dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    if (!g_key_file_save_to_file(kf, path, &e)) {
        g_message("Unable to save the display configuration: %s",
                  e->message);
        g_clear_error(&e);
    }
    g_free(dir);
    g_free(path);
    g_key_file_free(kf);
}

static DmConfig *stored_config(void)
{
    GKeyFile *kf = g_key_file_new();
    gchar *path = config_path();
    DmConfig *c = NULL;

    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL))
        c = dm_config_load(kf, state);
    g_free(path);
    g_key_file_free(kf);
    return c;
}

/* ---------------------------------------------------------------------- */
/* confirmation of persistent changes                                      */

static void confirm_finish(gboolean keep)
{
    if (confirm_timer) g_source_remove(confirm_timer);
    confirm_timer = 0;
    if (confirm_dialog) gtk_widget_destroy(confirm_dialog);
    confirm_dialog = NULL;

    if (keep) {
        DmConfig *cur;
        refresh_state();
        cur = dm_config_from_state(state);
        store_config(cur);
        dm_config_free(cur);
    } else if (previous) {
        GError *e = NULL;
        refresh_state();
        if (!apply_config(previous, &e)) {
            g_message("Unable to revert the display configuration: %s",
                      e->message);
            g_clear_error(&e);
        }
    }
    dm_config_free(previous);
    previous = NULL;
}

static void confirm_response(GtkDialog *d, gint response, gpointer data)
{
    (void)d; (void)data;
    confirm_finish(response == GTK_RESPONSE_ACCEPT);
}

static void confirm_update_text(void)
{
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(confirm_dialog),
        ngettext("Settings changes will revert in %d second",
                 "Settings changes will revert in %d seconds", confirm_left),
        confirm_left);
}

static gboolean confirm_tick(gpointer data)
{
    (void)data;
    if (--confirm_left <= 0) {
        confirm_timer = 0;
        confirm_finish(FALSE);
        return FALSE;
    }
    confirm_update_text();
    return TRUE;
}

static void confirm_show(void)
{
    confirm_dialog = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_QUESTION,
                                            GTK_BUTTONS_NONE, "%s",
                                            _("Keep these display settings?"));
    gtk_window_set_title(GTK_WINDOW(confirm_dialog), _("Displays"));
    gtk_window_set_keep_above(GTK_WINDOW(confirm_dialog), TRUE);
    gtk_window_set_position(GTK_WINDOW(confirm_dialog),
                            GTK_WIN_POS_CENTER_ALWAYS);
    gtk_window_set_icon_name(GTK_WINDOW(confirm_dialog),
                             "preferences-desktop-display");
    gtk_dialog_add_button(GTK_DIALOG(confirm_dialog), _("_Revert Settings"),
                          GTK_RESPONSE_REJECT);
    gtk_dialog_add_button(GTK_DIALOG(confirm_dialog), _("_Keep Changes"),
                          GTK_RESPONSE_ACCEPT);
    gtk_dialog_set_default_response(GTK_DIALOG(confirm_dialog),
                                    GTK_RESPONSE_REJECT);
    g_signal_connect(confirm_dialog, "response",
                     G_CALLBACK(confirm_response), NULL);
    confirm_left = CONFIRM_SECONDS;
    confirm_update_text();
    gtk_widget_show(confirm_dialog);
    confirm_timer = g_timeout_add_seconds(1, confirm_tick, NULL);
}

/* ---------------------------------------------------------------------- */
/* D-Bus                                                                   */

static void method_call(GDBusConnection *c, const gchar *sender,
                        const gchar *path, const gchar *iface,
                        const gchar *method, GVariant *params,
                        GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(method, "GetCurrentState")) {
        g_dbus_method_invocation_return_value(inv,
                                              dm_state_to_variant(state,
                                                                  serial));
    }
    else if (!g_strcmp0(method, "ApplyMonitorsConfig")) {
        guint32 req_serial, meth, layout;
        GVariant *lms, *props;
        DmConfig *cfg, *cur;
        GError *e = NULL;

        g_variant_get(params, "(uu@a(iiduba(ssa{sv}))@a{sv})", &req_serial,
                      &meth, &lms, &props);
        if (req_serial != serial) {
            g_dbus_method_invocation_return_error(
                inv, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED,
                "The requested configuration is based on stale information");
            goto done;
        }
        if (meth > DM_METHOD_PERSISTENT) {
            g_dbus_method_invocation_return_error(
                inv, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                "Invalid method %u", meth);
            goto done;
        }
        if (g_variant_lookup(props, "layout-mode", "u", &layout) &&
            layout != DM_LAYOUT_MODE_PHYSICAL)
        {
            g_dbus_method_invocation_return_error(
                inv, G_DBUS_ERROR, G_DBUS_ERROR_NOT_SUPPORTED,
                "Only the physical layout mode is supported on X11");
            goto done;
        }
        if (!(cfg = dm_config_from_variant(state, lms, &e))) {
            g_dbus_method_invocation_return_gerror(inv, e);
            g_error_free(e);
            goto done;
        }
        if (meth == DM_METHOD_VERIFY) {
            dm_config_free(cfg);
            g_dbus_method_invocation_return_value(inv, NULL);
            goto done;
        }

        /* a pending confirmation is superseded by a new request */
        if (confirm_dialog) confirm_finish(TRUE);

        cur = dm_config_from_state(state);
        if (!apply_config(cfg, &e)) {
            GError *e2 = NULL;
            /* put back what was there */
            refresh_state();
            if (!apply_config(cur, &e2)) g_clear_error(&e2);
            g_dbus_method_invocation_return_gerror(inv, e);
            g_error_free(e);
            dm_config_free(cur);
            dm_config_free(cfg);
            goto done;
        }
        if (meth == DM_METHOD_PERSISTENT) {
            if (dm_config_equal(cur, cfg)) {
                store_config(cfg);
                dm_config_free(cur);
            } else {
                previous = cur;
                confirm_show();
            }
        } else
            dm_config_free(cur);
        dm_config_free(cfg);
        g_dbus_method_invocation_return_value(inv, NULL);
        /* MonitorsChanged follows from the XRandR events */
    done:
        g_variant_unref(lms);
        g_variant_unref(props);
    }
    else
        g_dbus_method_invocation_return_error(inv, G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method);
}

static GVariant *get_property(GDBusConnection *c, const gchar *sender,
                              const gchar *path, const gchar *iface,
                              const gchar *prop, GError **error,
                              gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(prop, "PowerSaveMode")) {
        CARD16 level;
        BOOL on;
        if (DPMSInfo(obt_display, &level, &on) && on)
            power_save_mode = level == DPMSModeOn ? 0 :
                level == DPMSModeStandby ? 1 :
                level == DPMSModeSuspend ? 2 : 3;
        return g_variant_new_int32(power_save_mode);
    }
    if (!g_strcmp0(prop, "HasExternalMonitor"))
        return g_variant_new_boolean(have_external);
    if (!g_strcmp0(prop, "ApplyMonitorsConfigAllowed"))
        return g_variant_new_boolean(TRUE);
    if (!g_strcmp0(prop, "PanelOrientationManaged"))
        return g_variant_new_boolean(FALSE);
    if (!g_strcmp0(prop, "NightLightSupported"))
        return g_variant_new_boolean(FALSE);
    if (!g_strcmp0(prop, "Backlight"))
        /* backlight is controlled by gsd through udev, not through us */
        return g_variant_new("(u@aa{sv})", serial,
                             g_variant_new_array(G_VARIANT_TYPE("a{sv}"),
                                                 NULL, 0));
    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
                "Unknown property %s", prop);
    return NULL;
}

static void emit_property(const gchar *name, GVariant *value)
{
    GVariantBuilder b;
    if (!conn) return;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&b, "{sv}", name, value);
    g_dbus_connection_emit_signal(conn, NULL, PATH,
                                  "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)", IFACE, &b,
                                                NULL),
                                  NULL);
}

static gboolean set_property(GDBusConnection *c, const gchar *sender,
                             const gchar *path, const gchar *iface,
                             const gchar *prop, GVariant *value,
                             GError **error, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;

    if (!g_strcmp0(prop, "PowerSaveMode")) {
        gint mode = g_variant_get_int32(value);
        CARD16 level;

        switch (mode) {
        case 0: level = DPMSModeOn; break;
        case 1: level = DPMSModeStandby; break;
        case 2: level = DPMSModeSuspend; break;
        case 3: level = DPMSModeOff; break;
        default:
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                        "Invalid power save mode %d", mode);
            return FALSE;
        }
        if (!DPMSCapable(obt_display)) {
            g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_NOT_SUPPORTED,
                        "The X server does not support DPMS");
            return FALSE;
        }
        DPMSEnable(obt_display);
        DPMSForceLevel(obt_display, level);
        XFlush(obt_display);
        power_save_mode = mode;
        emit_property("PowerSaveMode", g_variant_new_int32(mode));
        return TRUE;
    }
    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_PROPERTY_READ_ONLY,
                "Property %s is read-only", prop);
    return FALSE;
}

static const GDBusInterfaceVTable vtable = {
    method_call, get_property, set_property, {0}
};

/* ---------------------------------------------------------------------- */
/* hotplug                                                                 */

/* With no stored configuration for a new set of monitors: switch off
   disconnected outputs and extend to the right with new ones at their
   preferred modes, keeping the existing ones where they are. */
static DmConfig *default_config(void)
{
    DmConfig *c = dm_config_from_state(state);
    gint right = 0, w, h;
    guint i;

    dm_config_screen_size(c, &w, &h);
    right = w;
    for (i = 0; i < state->monitors->len; ++i) {
        DmMonitor *m = g_ptr_array_index(state->monitors, i);
        DmOutputConfig *o;
        DmMode *pref = NULL;
        guint k;

        if (m->current) continue;
        for (k = 0; k < m->modes->len && !pref; ++k)
            if (((DmMode*)g_ptr_array_index(m->modes, k))->preferred)
                pref = g_ptr_array_index(m->modes, k);
        if (!pref) pref = g_ptr_array_index(m->modes, 0);
        o = g_new0(DmOutputConfig, 1);
        o->connector = g_strdup(m->connector);
        o->mode = dm_mode_copy(pref);
        o->x = right;
        o->y = 0;
        o->primary = c->outputs->len == 0;
        right += pref->width;
        g_ptr_array_add(c->outputs, o);
    }
    return c;
}

static void handle_monitor_set_change(void)
{
    gchar *key = dm_state_monitors_key(state);
    DmConfig *c;
    GError *e = NULL;

    if (!g_strcmp0(key, last_monitors_key)) {
        g_free(key);
        return;
    }
    g_free(last_monitors_key);
    last_monitors_key = key;
    if (!state->monitors->len) return;

    if (!(c = stored_config()))
        c = default_config();
    {
        DmConfig *cur = dm_config_from_state(state);
        gboolean same = dm_config_equal(cur, c);
        dm_config_free(cur);
        if (!same) {
            ob_debug("Applying the display configuration for %s", key);
            if (!apply_config(c, &e)) {
                g_message("Unable to configure the displays: %s",
                          e->message);
                g_clear_error(&e);
            }
        }
    }
    dm_config_free(c);
}

static gboolean changed_idle(gpointer data)
{
    (void)data;
    changed_id = 0;
    monitors_changed();
    return FALSE;
}

static void monitors_changed(void)
{
    gboolean old_ext = have_external;

    refresh_state();
    handle_monitor_set_change();
    ++serial;
    ob_debug("Monitors changed (serial %u)", serial);
    if (conn)
        g_dbus_connection_emit_signal(conn, NULL, PATH, IFACE,
                                      "MonitorsChanged", NULL, NULL);
    if (old_ext != have_external)
        emit_property("HasExternalMonitor",
                      g_variant_new_boolean(have_external));
}

gboolean displayconfig_handle_xevent(XEvent *e)
{
    if (!have_randr) return FALSE;
    if (e->type == randr_event_base + RRScreenChangeNotify ||
        e->type == randr_event_base + RRNotify)
    {
        /* coalesce bursts of events from one change */
        if (!changed_id)
            changed_id = g_timeout_add(100, changed_idle, NULL);
        return TRUE;
    }
    return FALSE;
}

static void name_lost(GDBusConnection *c, const gchar *name, gpointer d)
{
    (void)c; (void)d;
    g_message("Unable to own (or lost) the D-Bus name %s", name);
}

void displayconfig_startup(GDBusConnection *bus)
{
    GError *e = NULL;
    gint err_base, major = 0, minor = 0;

    have_randr = XRRQueryExtension(obt_display, &randr_event_base,
                                   &err_base) &&
        XRRQueryVersion(obt_display, &major, &minor) &&
        (major > 1 || (major == 1 && minor >= 3));
    if (!have_randr) {
        g_message("XRandR 1.3 is not available; the display configuration "
                  "service is disabled");
        return;
    }
    XRRSelectInput(obt_display, obt_root(ob_screen),
                   RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask |
                   RROutputChangeNotifyMask);

    refresh_state();
    /* restore the user's configuration for this set of monitors */
    handle_monitor_set_change();
    refresh_state();

    conn = g_object_ref(bus);
    node_info = g_dbus_node_info_new_for_xml(introspection_xml, &e);
    g_assert_no_error(e);
    reg_id = g_dbus_connection_register_object(conn, PATH,
                                               node_info->interfaces[0],
                                               &vtable, NULL, NULL, &e);
    if (!reg_id) {
        g_message("Unable to register %s: %s", PATH, e->message);
        g_clear_error(&e);
    }
    own_id = g_bus_own_name_on_connection(conn, NAME,
                                          G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT |
                                          G_BUS_NAME_OWNER_FLAGS_REPLACE,
                                          NULL, name_lost, NULL, NULL);
}

void displayconfig_shutdown(void)
{
    if (confirm_dialog) confirm_finish(FALSE);
    if (changed_id) g_source_remove(changed_id);
    changed_id = 0;
    if (conn) {
        if (own_id) g_bus_unown_name(own_id);
        if (reg_id) g_dbus_connection_unregister_object(conn, reg_id);
        g_dbus_node_info_unref(node_info);
        g_object_unref(conn);
    }
    own_id = reg_id = 0;
    node_info = NULL;
    conn = NULL;
    dm_state_free(state);
    state = NULL;
    g_free(last_monitors_key);
    last_monitors_key = NULL;
}

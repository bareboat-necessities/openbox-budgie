SUBDIRS = m4 po

## Openbox Budgie installation layout.
##
## Everything that could collide with Debian's openbox, libobrender/libobt or
## budgie packages is renamed or kept private:
##  * the window manager is /usr/bin/openbox-budgie,
##  * obt and obrender are private convenience libraries linked into the
##    executable (no shared library, headers or pkg-config files installed),
##  * configuration lives in /etc/xdg/openbox-budgie,
##  * helpers live in $(libexecdir)/openbox-budgie,
##  * Openbox's own themes are not installed (GTK provides the appearance).

localedir       = $(datadir)/locale
configdir       = $(sysconfdir)/xdg
rcdir           = $(configdir)/openbox-budgie
xsessionsdir    = $(datadir)/xsessions
gnomesessiondir = $(datadir)/gnome-session/sessions
appsdir         = $(datadir)/applications
helperdir       = $(libexecdir)/openbox-budgie
xsddir          = $(datadir)/openbox-budgie

AUTOMAKE_OPTIONS = subdir-objects foreign

ACLOCAL_AMFLAGS = -I m4

AM_CPPFLAGS = -I$(top_srcdir) -I$(top_builddir)

noinst_LTLIBRARIES = \
	obt/libobt.la \
	obrender/libobrender.la

bin_PROGRAMS = \
	openbox/openbox-budgie

noinst_PROGRAMS = \
	obt/obt_unittests

# a diagnostic helper: prints the GTK decoration geometry for a theme
helper_PROGRAMS = \
	tools/decor-probe/openbox-budgie-decor-probe

check_PROGRAMS = \
	tests/unit/test-decor \
	tests/unit/test-accel \
	tests/unit/test-displayconfig \
	tests/unit/test-keybind-merge

nodist_bin_SCRIPTS = \
	data/session/openbox-budgie-session

nodist_helper_SCRIPTS = \
	data/autostart/openbox-budgie-autostart

dist_helper_SCRIPTS = \
	data/autostart/openbox-budgie-xdg-autostart \
	data/compositor/openbox-budgie-compositor

# run with sh by openbox-budgie-autostart, not executed directly
nodist_rc_DATA = \
	data/autostart/autostart

## obrender: retained privately for client icon storage/caching (RrImage) and
## X visual handling.  It no longer renders any window-manager UI.

obrender_libobrender_la_CPPFLAGS = \
	$(AM_CPPFLAGS) \
	$(X_CFLAGS) \
	$(GLIB_CFLAGS) \
	$(XML_CFLAGS) \
	$(PANGO_CFLAGS) \
	$(IMLIB2_CFLAGS) \
	$(LIBRSVG_CFLAGS) \
	-DG_LOG_DOMAIN=\"ObRender\" \
	-DDEFAULT_THEME=\"Clearlooks\"
obrender_libobrender_la_LIBADD = \
	obt/libobt.la \
	$(X_LIBS) \
	$(PANGO_LIBS) \
	$(GLIB_LIBS) \
	$(IMLIB2_LIBS) \
	$(LIBRSVG_LIBS) \
	$(XML_LIBS)
obrender_libobrender_la_SOURCES = \
	gettext.h \
	obrender/button.c \
	obrender/color.h \
	obrender/color.c \
	obrender/font.h \
	obrender/font.c \
	obrender/geom.h \
	obrender/gradient.h \
	obrender/gradient.c \
	obrender/icon.h \
	obrender/image.h \
	obrender/image.c \
	obrender/imagecache.h \
	obrender/imagecache.c \
	obrender/instance.h \
	obrender/instance.c \
	obrender/mask.h \
	obrender/mask.c \
	obrender/render.h \
	obrender/render.c \
	obrender/theme.h \
	obrender/theme.c

## obt ##

obt_libobt_la_CPPFLAGS = \
	$(AM_CPPFLAGS) \
	$(X_CFLAGS) \
	$(XINERAMA_CFLAGS) \
	$(XKB_CFLAGS) \
	$(XRANDR_CFLAGS) \
	$(XSHAPE_CFLAGS) \
	$(XSYNC_CFLAGS) \
	$(GLIB_CFLAGS) \
	$(XML_CFLAGS) \
	-DG_LOG_DOMAIN=\"Obt\" \
	-DLOCALEDIR=\"$(localedir)\" \
	-DDATADIR=\"$(datadir)\" \
	-DCONFIGDIR=\"$(configdir)\"
obt_libobt_la_LIBADD = \
	$(X_LIBS) \
	$(XINERAMA_LIBS) \
	$(XKB_LIBS) \
	$(XRANDR_LIBS) \
	$(XSHAPE_LIBS) \
	$(XSYNC_LIBS) \
	$(GLIB_LIBS) \
	$(XML_LIBS)
obt_libobt_la_SOURCES = \
	obt/bsearch.h \
	obt/display.h \
	obt/display.c \
	obt/internal.h \
	obt/keyboard.h \
	obt/keyboard.c \
	obt/xml.h \
	obt/xml.c \
	obt/ddparse.h \
	obt/ddparse.c \
	obt/link.h \
	obt/link.c \
	obt/paths.h \
	obt/paths.c \
	obt/prop.h \
	obt/prop.c \
	obt/signal.h \
	obt/signal.c \
	obt/util.h \
	obt/xqueue.h \
	obt/xqueue.c

## openbox-budgie ##

OB_COMMON_CPPFLAGS = \
	$(AM_CPPFLAGS) \
	$(SM_CFLAGS) \
	$(X_CFLAGS) \
	$(XCURSOR_CFLAGS) \
	$(XFIXES_CFLAGS) \
	$(PANGO_CFLAGS) \
	$(GTK_CFLAGS) \
	$(METACITY_CFLAGS) \
	$(GIO_CFLAGS) \
	$(GLIB_CFLAGS) \
	$(LIBSN_CFLAGS) \
	$(XML_CFLAGS) \
	-DLOCALEDIR=\"$(localedir)\" \
	-DDATADIR=\"$(datadir)\" \
	-DCONFIGDIR=\"$(configdir)\" \
	-DHELPERDIR=\"$(helperdir)\" \
	-DRCDIR=\"$(rcdir)\"

OB_COMMON_LIBS = \
	$(XINERAMA_LIBS) \
	$(XRANDR_LIBS) \
	$(XFIXES_LIBS) \
	$(SM_LIBS) \
	$(GTK_LIBS) \
	$(METACITY_LIBS) \
	$(GIO_LIBS) \
	$(GLIB_LIBS) \
	$(X_LIBS) \
	$(XCURSOR_LIBS) \
	$(LIBSN_LIBS) \
	$(XML_LIBS) \
	$(LIBINTL) \
	-lm

openbox_openbox_budgie_CPPFLAGS = \
	$(OB_COMMON_CPPFLAGS) \
	-DG_LOG_DOMAIN=\"Openbox\"
openbox_openbox_budgie_LDADD = \
	$(OB_COMMON_LIBS) \
	obrender/libobrender.la \
	obt/libobt.la
openbox_openbox_budgie_LDFLAGS = -export-dynamic
openbox_openbox_budgie_SOURCES = \
	gettext.h \
	openbox/actions/all.c \
	openbox/actions/all.h \
	openbox/actions/addremovedesktop.c \
	openbox/actions/breakchroot.c \
	openbox/actions/budgie.c \
	openbox/actions/close.c \
	openbox/actions/cyclewindows.c \
	openbox/actions/debug.c \
	openbox/actions/decorations.c \
	openbox/actions/desktop.c \
	openbox/actions/dock.c \
	openbox/actions/dockautohide.c \
	openbox/actions/directionalwindows.c \
	openbox/actions/execute.c \
	openbox/actions/exit.c \
	openbox/actions/focus.c \
	openbox/actions/focusfallback.c \
	openbox/actions/focustobottom.c \
	openbox/actions/fullscreen.c \
	openbox/actions/growtoedge.c \
	openbox/actions/iconify.c \
	openbox/actions/if.c \
	openbox/actions/kill.c \
	openbox/actions/layer.c \
	openbox/actions/lower.c \
	openbox/actions/maximize.c \
	openbox/actions/move.c \
	openbox/actions/moverelative.c \
	openbox/actions/moveresizeto.c \
	openbox/actions/movetoedge.c \
	openbox/actions/omnipresent.c \
	openbox/actions/raise.c \
	openbox/actions/raiselower.c \
	openbox/actions/reconfigure.c \
	openbox/actions/resize.c \
	openbox/actions/resizerelative.c \
	openbox/actions/restart.c \
	openbox/actions/shade.c \
	openbox/actions/shadelowerraise.c \
	openbox/actions/showdesktop.c \
	openbox/actions/showmenu.c \
	openbox/actions/tile.c \
	openbox/actions/unfocus.c \
	openbox/actions.c \
	openbox/actions.h \
	openbox/accel.c \
	openbox/accel.h \
	openbox/budgie/background.c \
	openbox/budgie/background.h \
	openbox/budgie/budgie.c \
	openbox/budgie/budgie.h \
	openbox/budgie/budgiewm.c \
	openbox/budgie/budgiewm.h \
	openbox/budgie/displayconfig.c \
	openbox/budgie/displayconfig.h \
	openbox/budgie/displaymodel.c \
	openbox/budgie/displaymodel.h \
	openbox/budgie/endsession.c \
	openbox/budgie/endsession.h \
	openbox/budgie/inputsources.c \
	openbox/budgie/inputsources.h \
	openbox/budgie/keybindings.c \
	openbox/budgie/keybindings.h \
	openbox/budgie/keymerge.c \
	openbox/budgie/keymerge.h \
	openbox/budgie/screenshot.c \
	openbox/budgie/screenshot.h \
	openbox/budgie/settings.c \
	openbox/budgie/settings.h \
	openbox/budgie/shell.c \
	openbox/budgie/shell.h \
	openbox/budgie/smclient.c \
	openbox/budgie/smclient.h \
	openbox/client.c \
	openbox/client.h \
	openbox/client_list_menu.c \
	openbox/client_list_menu.h \
	openbox/client_list_combined_menu.c \
	openbox/client_list_combined_menu.h \
	openbox/client_menu.c \
	openbox/client_menu.h \
	openbox/compositor.c \
	openbox/compositor.h \
	openbox/config.c \
	openbox/config.h \
	openbox/configimport.c \
	openbox/configimport.h \
	openbox/debug.c \
	openbox/debug.h \
	openbox/decor.c \
	openbox/decor.h \
	openbox/decor_metacity.c \
	openbox/dock.c \
	openbox/dock.h \
	openbox/event.c \
	openbox/event.h \
	openbox/focus.c \
	openbox/focus.h \
	openbox/focus_cycle.c \
	openbox/focus_cycle.h \
	openbox/focus_cycle_indicator.c \
	openbox/focus_cycle_indicator.h \
	openbox/focus_cycle_popup.c \
	openbox/focus_cycle_popup.h \
	openbox/frame.c \
	openbox/frame.h \
	openbox/geom.h \
	openbox/grab.c \
	openbox/grab.h \
	openbox/group.c \
	openbox/group.h \
	openbox/gtkui.c \
	openbox/gtkui.h \
	openbox/keyboard.c \
	openbox/keyboard.h \
	openbox/keytree.c \
	openbox/keytree.h \
	openbox/menuframe.c \
	openbox/menuframe.h \
	openbox/menu.c \
	openbox/menu.h \
	openbox/misc.h \
	openbox/mouse.c \
	openbox/mouse.h \
	openbox/moveresize.c \
	openbox/moveresize.h \
	openbox/mwm.h \
	openbox/openbox.c \
	openbox/openbox.h \
	openbox/ping.c \
	openbox/ping.h \
	openbox/place.c \
	openbox/place.h \
	openbox/place_overlap.c \
	openbox/place_overlap.h \
	openbox/prompt.c \
	openbox/prompt.h \
	openbox/popup.c \
	openbox/popup.h \
	openbox/resist.c \
	openbox/resist.h \
	openbox/screen.c \
	openbox/screen.h \
	openbox/session.c \
	openbox/session.h \
	openbox/stacking.c \
	openbox/stacking.h \
	openbox/startupnotify.c \
	openbox/startupnotify.h \
	openbox/translate.c \
	openbox/translate.h \
	openbox/window.c \
	openbox/window.h

## decor-probe: prints GTK/libmetacity decoration measurements and renders
## sample frames.  Used for the renderer evaluation and by the test-suite.

tools_decor_probe_openbox_budgie_decor_probe_CPPFLAGS = \
	$(AM_CPPFLAGS) \
	$(GTK_CFLAGS) \
	$(METACITY_CFLAGS)
tools_decor_probe_openbox_budgie_decor_probe_LDADD = \
	$(GTK_LIBS) \
	$(METACITY_LIBS) \
	$(GLIB_LIBS)
tools_decor_probe_openbox_budgie_decor_probe_SOURCES = \
	tools/decor-probe/decor-probe.c \
	openbox/decor.c \
	openbox/decor_metacity.c \
	openbox/decor.h

## unit tests (no X server required unless noted) ##

tests_unit_test_decor_CPPFLAGS = $(OB_COMMON_CPPFLAGS) -DG_LOG_DOMAIN=\"TestDecor\"
tests_unit_test_decor_LDADD = $(GTK_LIBS) $(METACITY_LIBS) $(GLIB_LIBS) -lm
tests_unit_test_decor_SOURCES = \
	tests/unit/test-decor.c \
	openbox/decor.c \
	openbox/decor_metacity.c \
	openbox/decor.h

tests_unit_test_accel_CPPFLAGS = $(OB_COMMON_CPPFLAGS) -DG_LOG_DOMAIN=\"TestAccel\"
tests_unit_test_accel_LDADD = $(GTK_LIBS) $(GLIB_LIBS)
tests_unit_test_accel_SOURCES = \
	tests/unit/test-accel.c \
	openbox/accel.c \
	openbox/accel.h

tests_unit_test_displayconfig_CPPFLAGS = $(OB_COMMON_CPPFLAGS) -DG_LOG_DOMAIN=\"TestDisplay\"
tests_unit_test_displayconfig_LDADD = $(GIO_LIBS) $(GLIB_LIBS) -lm
tests_unit_test_displayconfig_SOURCES = \
	tests/unit/test-displayconfig.c \
	openbox/budgie/displaymodel.c \
	openbox/budgie/displaymodel.h

tests_unit_test_keybind_merge_CPPFLAGS = $(OB_COMMON_CPPFLAGS) -DG_LOG_DOMAIN=\"TestKeymerge\"
tests_unit_test_keybind_merge_LDADD = $(GTK_LIBS) $(GLIB_LIBS)
tests_unit_test_keybind_merge_SOURCES = \
	tests/unit/test-keybind-merge.c \
	openbox/budgie/keymerge.c \
	openbox/budgie/keymerge.h \
	openbox/accel.c \
	openbox/accel.h

TESTS = \
	tests/unit/test-decor \
	tests/unit/test-accel \
	tests/unit/test-displayconfig \
	tests/unit/test-keybind-merge \
	obt/obt_unittests

## obt_unittests ##

obt_obt_unittests_CPPFLAGS = \
	$(AM_CPPFLAGS) \
	$(GLIB_CFLAGS) \
	-DLOCALEDIR=\"$(localedir)\" \
	-DDATADIR=\"$(datadir)\" \
	-DCONFIGDIR=\"$(configdir)\" \
	-DG_LOG_DOMAIN=\"Obt-Unittests\"
obt_obt_unittests_LDADD = \
	$(GLIB_LIBS) \
	obt/libobt.la
obt_obt_unittests_LDFLAGS = -export-dynamic
obt_obt_unittests_SOURCES = \
	obt/unittest_base.h \
	obt/unittest_base.c \
	obt/bsearch_unittest.c

## data ##

dist_rc_DATA = \
	data/environment \
	data/rc.xml \
	data/menu.xml \
	data/picom.conf

dist_xsd_DATA = \
	data/rc.xsd \
	data/menu.xsd

nodist_apps_DATA = \
	data/session/org.openbox_budgie.WindowManager.desktop

nodist_xsessions_DATA = \
	data/session/openbox-budgie.desktop

nodist_gnomesession_DATA = \
	data/session/org.openbox_budgie.BudgieSession.session

edit = $(SED) \
	-e 's!@version\@!$(VERSION)!' \
	-e 's!@configdir\@!$(configdir)!' \
	-e 's!@rcdir\@!$(rcdir)!' \
	-e 's!@helperdir\@!$(helperdir)!' \
	-e 's!@libexecdir\@!$(libexecdir)!' \
	-e 's!@sessionmanager\@!$(OB_SESSION_MANAGER)!' \
	-e 's!@bindir\@!$(bindir)!'

data/autostart/autostart: $(top_srcdir)/data/autostart/autostart.in Makefile
	@echo make: creating $@
	@$(MKDIR_P) $(@D)
	@$(edit) $< >$@

data/autostart/openbox-budgie-autostart: $(top_srcdir)/data/autostart/openbox-budgie-autostart.in Makefile
	@echo make: creating $@
	@$(MKDIR_P) $(@D)
	@$(edit) $< >$@

data/session/%: $(top_srcdir)/data/session/%.in Makefile
	@echo make: creating $@
	@$(MKDIR_P) $(@D)
	@$(edit) $< >$@

doc/%.1: $(top_srcdir)/doc/%.1.in Makefile
	@echo make: creating $@
	@$(MKDIR_P) $(@D)
	@$(edit) $< >$@

dist_noinst_DATA = \
	data/autostart/autostart.in \
	data/autostart/openbox-budgie-autostart.in \
	data/session/openbox-budgie-session.in \
	data/session/openbox-budgie.desktop.in \
	data/session/org.openbox_budgie.WindowManager.desktop.in \
	data/session/org.openbox_budgie.BudgieSession.session.in \
	doc/openbox-budgie.1.in \
	doc/openbox-budgie-session.1.in \
	tests/README.md

# COPYING and the upstream CHANGELOG are installed by the packaging
dist_doc_DATA = \
	README.md \
	AUTHORS \
	COMPLIANCE \
	doc/rc-mouse-focus.xml

nodist_man_MANS = \
	doc/openbox-budgie.1 \
	doc/openbox-budgie-session.1

EXTRA_DIST = \
	config.rpath \
	CHANGELOG \
	COPYING \
	README

CLEANFILES = \
	$(nodist_man_MANS) \
	$(nodist_bin_SCRIPTS) \
	$(nodist_helper_SCRIPTS) \
	$(nodist_xsessions_DATA) \
	$(nodist_apps_DATA) \
	$(nodist_gnomesession_DATA) \
	$(nodist_rc_SCRIPTS)

distclean-local:
	for d in . m4 po obrender parser obt openbox; do \
		for p in core core.* gmon.out *\~ *.orig *.rej .\#*; do \
			rm -f "$$d/$$p"; \
		done \
	done

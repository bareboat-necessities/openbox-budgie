# Upstream provenance, licensing and updates

## Base

* Upstream: Openbox, https://github.com/danakj/openbox
* Imported commit: `3a2fbc65186c54855915490ec3d0b4b2ddc079ea`
  ("Include X.h from screen.h for Window and Time", 2026-05-31), Openbox
  version 3.7.
* `main` of this repository starts with the unmodified upstream history up
  to that commit.  All Openbox Budgie changes are separate commits on top.
* The commit is recorded in `configure.ac` (`OB_UPSTREAM_COMMIT`), printed by
  `openbox-budgie --version`, and written to each CI build's `MANIFEST.txt`.

## Licensing

Openbox and Openbox Budgie are distributed under the GNU General Public
License, version 2 or (at your option) any later version (`COPYING`).
Upstream copyright notices, `AUTHORS` and translations are kept.  Files
changed or added by Openbox Budgie carry an additional copyright line;
`debian/copyright` lists them.  The complete corresponding source is the
Debian source package published with every build and release (`.dsc`,
`.orig.tar.xz`, `.debian.tar.xz`), and this repository.

Main modifications:

* new: `openbox/decor*`, `gtkui.*`, `compositor.*`, `configimport.*`,
  `accel.*`, `openbox/budgie/`, `openbox/actions/budgie.c`, `tile.c`,
  `tools/decor-probe/`, `tests/`, `data/session/`, `debian/`, `scripts/`;
* rewritten: `frame.c` (framerender.c removed), `menuframe.c`, `popup.c`,
  `prompt.c`, `focus_cycle_popup.c`;
* adapted: `client.c`, `event.c`, `config.c`, `openbox.c`, `moveresize.c`,
  `place.c`, `keyboard.c`, `mouse.c`, `screen.c`, `dock.c`,
  `focus_cycle_indicator.c`, `obt/prop.*`, the build system;
* removed: Openbox themes, obxprop, gdm-control, gnome-panel-control, the
  old upstream `debian/` and release scripts, Openbox session files.

## Updating from upstream

    git remote add upstream https://github.com/danakj/openbox
    git fetch upstream main
    git log --oneline 3a2fbc65..upstream/main     # what changed
    git checkout -b update-upstream
    git merge upstream/main                        # resolve conflicts

Expect conflicts in the rewritten files listed above; port upstream fixes to
them by hand (upstream changes to `framerender.c` or Openbox themes usually
do not apply).  Then update `OB_UPSTREAM_COMMIT`/`OB_UPSTREAM_VERSION` in
`configure.ac` and this file, run the unit and integration tests, and add a
`debian/changelog` entry.

# Development, packaging, CI and releases

## Building from source

On Debian 12 (Bookworm) or Debian 13 (Trixie):

    sudo apt build-dep ./          # build dependencies from debian/control
    ./bootstrap
    ./configure --prefix=/usr --sysconfdir=/etc --libexecdir=/usr/libexec
    make -j"$(nproc)"
    xvfb-run -a make check         # unit tests

Run the built window manager without installing in a nested X server:

    Xephyr :2 -screen 1280x800 &
    DISPLAY=:2 openbox/openbox-budgie --debug

`openbox/openbox-budgie --budgie` additionally starts the Budgie services
(it replaces the owners of `org.gnome.Shell` etc. on your session bus, so
do this in a throwaway session).

The `obt` and `obrender` libraries are private convenience libraries linked
into the executable; nothing installs `libobt`/`libobrender`, so Debian's
Openbox packages are unaffected.

## One entry point: `scripts/ci.sh`

GitHub Actions only calls `scripts/ci.sh`, so every CI step can be run
locally in the official Debian image for the target suite:

    docker run --rm -it -v "$PWD":/src -w /src debian:trixie bash
    apt-get update && apt-get install -y git
    git config --global --add safe.directory /src
    scripts/ci.sh deps                       # build tools + build-deps
    scripts/ci.sh check                      # shellcheck, XML, desktop files, YAML
    scripts/ci.sh source out                 # source package (.dsc, tarballs)
    scripts/ci.sh binary out/*.dsc out full  # binary packages (amd64: arch any + all)
    scripts/ci.sh lintian out                # lintian, errors fail
    apt-get install -y ./out/*.deb
    scripts/ci.sh test-deps
    scripts/ci.sh integration /usr/bin/openbox-budgie out/tests
    scripts/ci.sh sanitizer out/sanitizer    # ASan/UBSan build + tests
    scripts/ci.sh manifest out amd64         # MANIFEST.txt + SHA256SUMS

For arm64 and armhf, use `binary ... any`. The architecture-independent
`openbox-budgie-session` and `openbox-budgie-src` packages are built once
per suite on amd64. Use the same suite as the window manager.

The source package is built from the committed tree (`git archive HEAD`);
commit before building.

## Versions

* `configure.ac` holds the upstream version of the next release. For a
  `vX.Y.Z` tag, the top committed `debian/changelog` entry must be `X.Y.Z-1`
  (or the applicable Debian revision) for both `bookworm trixie`.
* `scripts/ci.sh source` writes the target suite and appends
  `+deb12u1+YYYYMMDDHHmm` for Bookworm or `+deb13u1+YYYYMMDDHHmm` for Trixie
  before creating the `.dsc`. The minute comes from the source commit in
  UTC, so every architecture and retry uses the same version. For example,
  `0.1.6-1+deb13u1+202612021936` sorts above `0.1.5-1+deb13u1`.
* Snapshots add `~git<UTC commit time>.<sha10>` to the upstream component,
  ordering below their tagged release.
* The Debian version is the package's internal control field. Displayed
  asset names may be normalized by GitHub and are recorded after upload.
* Different binary bytes require a new Debian version and a new release tag.
  A repeated publication with identical bytes skips existing assets.

## Packaging

`debian/` is a regular debhelper (compat 13) packaging, format
`3.0 (quilt)`: the upstream tarball is `git archive` without `debian/`.

The root [embarcos-pkg.json](../embarcos-pkg.json) gives the repository URL,
intended release tag, display name and description to the
[EmbarcOS package registry](https://github.com/EmbarcOS/embarcos-repo-deb).
Set `schema_version` to the integer `1`. Maintain the marker on the default
branch and in the source at the matching release tag. The release asset
`debian-packages.json` records the target coverage,
binary filenames, Debian versions, sizes and hashes from the tested builds.

* `openbox-budgie` (any): `/usr/bin/openbox-budgie`, helpers in
  `/usr/libexec/openbox-budgie/`, `/etc/xdg/openbox-budgie/`, man page,
  docs, translations (domain `openbox-budgie`).
* `openbox-budgie-session` (all): `/usr/bin/openbox-budgie-session`,
  `/usr/share/xsessions/openbox-budgie.desktop`, the budgie-session
  definition and the window manager's session component.
* `openbox-budgie-src` (all): the `.dsc` and referenced source tarballs
  in `/usr/src/openbox-budgie/`. Use `dpkg-source -x` on the installed `.dsc`
  to unpack the source for rebuilding.
* Hardening: `DEB_BUILD_MAINT_OPTIONS = hardening=+all`.
* No file collides with `openbox`, `openbox-*`, `budgie-*` packages; no
  alternatives, diversions or default-session changes.
* `debian/tests/` holds the autopkgtests (smoke, integration, real Budgie
  session).
* `debian/lintian-ci-suppressions` lists tags suppressed in CI with
  reasons; errors are never suppressed.

## CI (`.github/workflows/ci.yml`)

1. Static checks and the shared release publisher's unit tests run in Trixie.
   CI checks the package marker's URL and intended release tag.
2. Source packaging generates a `.dsc` and tarballs for each suite from the
   exact commit. Builds verify the container's suite and Debian architecture.
3. The six targets build their binaries and run unit tests and Lintian in
   matching official Debian containers. amd64 and arm64 run natively. armhf
   uses the official ARMv7 Debian container under QEMU. Each suite's amd64
   build also produces the architecture-independent session and source packages.
4. A fresh target container runs the installed smoke, integration and real
   Budgie session autopkgtests. A separate fresh target container tests
   package installation, upgrade, reinstall, removal, purge and
   co-installation with official Openbox and Budgie. It extracts the installed
   source package with `dpkg-source` to verify the tarballs against the `.dsc`.
5. amd64 runs ASan/UBSan in both suites with unit and integration tests.
6. After those gates pass, CI stages and verifies `debian-packages.json`,
   `SHA256SUMS` and the exact files intended for release. Staging and
   publication check the generated manifest's repository and tag against
   the tracked marker. Download `openbox-budgie-release-staging` and run
   `python3 scripts/debian_release.py verify PATH --marker embarcos-pkg.json`
   for a local check. The per-target `openbox-budgie-<suite>-<arch>`
   artifacts retain their packages, source, build provenance and test logs.

## Releases (`.github/workflows/release.yml`)

1. Set the intended version in `configure.ac` and `debian/changelog` and
   enter the matching `release_tag` in `embarcos-pkg.json`. Merge the
   changes to `main`. The workflow verifies the version and creates the
   matching `vX.Y.Z` tag at the merge commit. A manual push of a matching
   tag also starts the release workflow.
2. The release invokes the same CI gates and stages the exact tested files.
   The publisher resolves the tag to the source commit, uploads into a draft,
   verifies assets and records their returned names in the manifest before
   publishing the release.
3. The release includes `debian-packages.json`, `SHA256SUMS`, and one
   per-target build archive containing the `.dsc`, source tarballs,
   `.changes`, `.buildinfo` and build manifest. The archive uses the original
   Debian filenames to retain the relationships between its files. Debug
   symbol packages are available in the upstream release and omitted from
   the mirror manifest. The manifest includes the window manager, session and
   installable source package. Each suite has one session package and one source
   package with `architecture: all`.
4. Retry a failed publication job using the same staged artifact. The
   publisher verifies already-uploaded assets and uploads missing assets.
   A byte conflict fails publication and keeps the conflicting asset intact.
   Inspect the conflict and use a new package revision and release for changed
   binaries. Existing releases before v0.1.5 retain their original assets.

Publishing the prepared stable release in the GitHub UI also invokes the
same six-target workflow. For an already published release missing the
manifest, run **Release** from the default branch under **Actions**. The
workflow uses the tag advertised by `embarcos-pkg.json`, checks that its
commit is in the default branch history, and tests that exact commit. The
publisher verifies existing assets and uploads new ones before attaching
the manifest. This can complete a mutable release without moving its tag.

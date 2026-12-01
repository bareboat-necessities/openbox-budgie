# Development, packaging, CI and releases

## Building from source

On Debian 13 (trixie):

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
locally in a Debian 13 container:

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

On arm64 use `binary ... any`: the architecture-independent
`openbox-budgie-session` package is built once, on amd64.

The source package is built from the committed tree (`git archive HEAD`);
commit before building.

## Versions

* `configure.ac` holds the upstream version of the next release
  (`AC_INIT([openbox-budgie], [0.1.1])`).
* A commit tagged `vX.Y.Z` builds Debian version `X.Y.Z-1`; the tag must
  match `configure.ac`, otherwise the build fails.
* Any other commit builds `X.Y.Z~git<UTC commit time>.<sha10>-1`, e.g.
  `0.1.0~git20261201093000.0123456789-1`.  It sorts before the release and
  after older snapshots, so apt upgrades snapshot → snapshot → release.
  `scripts/ci.sh source` adds the snapshot changelog entry; the committed
  `debian/changelog` only has release entries.
* The binary carries the build id (`openbox-budgie --version`), and every
  build's `MANIFEST.txt` records the fork commit, the upstream base,
  distribution, compiler and library versions.

## Packaging

`debian/` is a regular debhelper (compat 13) packaging, format
`3.0 (quilt)`: the upstream tarball is `git archive` without `debian/`.

* `openbox-budgie` (any): `/usr/bin/openbox-budgie`, helpers in
  `/usr/libexec/openbox-budgie/`, `/etc/xdg/openbox-budgie/`, man page,
  docs, translations (domain `openbox-budgie`).
* `openbox-budgie-session` (all): `/usr/bin/openbox-budgie-session`,
  `/usr/share/xsessions/openbox-budgie.desktop`, the budgie-session
  definition and the window manager's session component.
* Hardening: `DEB_BUILD_MAINT_OPTIONS = hardening=+all`.
* No file collides with `openbox`, `openbox-*`, `budgie-*` packages; no
  alternatives, diversions or default-session changes.
* `debian/tests/` holds the autopkgtests (smoke, integration, real Budgie
  session).
* `debian/lintian-ci-suppressions` lists tags suppressed in CI with
  reasons; errors are never suppressed.

## CI (`.github/workflows/ci.yml`)

Runs on pull requests, pushes and manual dispatch:

1. **check** – static checks.
2. **source** – the source package, built once.
3. **build-amd64** (`ubuntu-24.04`) and **build-arm64**
   (`ubuntu-24.04-arm`) – native builds in `debian:trixie` containers from
   that same `.dsc`, unit tests during the build, lintian.
4. **autopkgtest** (amd64, arm64) – a fresh trixie container runs
   `debian/tests` with autopkgtest's null runner: the built `.deb`s and
   each test's dependencies are installed with apt, then the smoke test,
   the integration suite and the real Budgie session test run against the
   installed packages.
5. **install** (amd64, arm64) – another fresh container installs an older
   build, upgrades to this one (user configuration and a modified conffile
   kept), co-installs Debian's `openbox`, reinstalls, removes and purges.
6. **sanitizer** – ASan/UBSan build with the unit and integration tests;
   any sanitizer report fails the job.
7. **artifacts** – only when everything above passed: per architecture,
   `.deb`s (including the `all` package), `.changes`, `.buildinfo`, the
   source package, `SHA256SUMS`, `MANIFEST.txt`, build/lintian/test logs,
   retained 30 days, named `openbox-budgie-<version>-<arch>`.  The
   intermediate `build-<arch>`, `autopkgtest-<arch>`, `install-test-<arch>`
   and `sanitizer` artifacts are kept even when a later job fails.

Actions are pinned to commit SHAs, the token is read-only, every job has a
timeout and older runs of the same branch are cancelled.

## Releases (`.github/workflows/release.yml`)

1. Update `configure.ac` (`AC_INIT` version) and add a `debian/changelog`
   entry `X.Y.Z-1` (distribution `trixie`); merge to `main`.
2. Tag the merge commit and push the tag:

       git tag -s vX.Y.Z -m "Openbox Budgie X.Y.Z"
       git push origin vX.Y.Z

3. The release workflow builds and tests exactly as CI does, and only when
   every job passed, the `publish` job (the only one with `contents: write`)
   creates the GitHub release with the `.deb`s for both architectures, the
   source package, `.changes`, `.buildinfo`, `SHA256SUMS` and
   `MANIFEST.txt`.  It refuses tags that do not match `configure.ac` or the
   changelog.

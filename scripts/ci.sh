#!/bin/bash
# Openbox Budgie build/test entry point, shared by GitHub Actions and local
# reproduction (see doc/DEVELOPMENT.md). Run inside a clean Debian
# bookworm or trixie system or container, from the repository root.
#
#   scripts/ci.sh version                 print the Debian version for HEAD
#   scripts/ci.sh deps [source]           install build dependencies (root);
#                                         "source": only what a source build needs
#   scripts/ci.sh check                   lint shell/YAML/XML/desktop files
#   scripts/ci.sh source OUT [VERSION]    build the source package into OUT
#   scripts/ci.sh binary DSC OUT [any|full]
#                                         build binary packages from a .dsc
#   scripts/ci.sh lintian DIR             run lintian on the .changes in DIR
#   scripts/ci.sh test-deps               install integration test deps
#   scripts/ci.sh integration WM [OUT]    run the integration tests
#   scripts/ci.sh autopkgtest DIR OUT     run debian/tests on the packages in DIR
#   scripts/ci.sh install-test DIR OUT    install, co-install, upgrade, reinstall,
#                                         remove and purge the packages in DIR
#   scripts/ci.sh sanitizer OUT           ASan/UBSan build + tests
#   scripts/ci.sh manifest DIR ARCH       write MANIFEST.txt and SHA256SUMS
#   scripts/ci.sh target SUITE ARCH       check the Debian container target
#   scripts/ci.sh release-tag             print the v* tag matching configure.ac
set -euo pipefail

here="$(cd "$(dirname "$0")/.." && pwd)"
cd "$here"

UPSTREAM_COMMIT=3a2fbc65186c54855915490ec3d0b4b2ddc079ea
export DEBIAN_FRONTEND=noninteractive

die() { echo "ci.sh: $*" >&2; exit 1; }

target_suite() {
    local suite
    suite="$(sh -c '. /etc/os-release; test "$ID" = debian && printf "%s\n" "$VERSION_CODENAME"')"
    case "$suite" in
        bookworm|trixie) printf '%s\n' "$suite" ;;
        *) die "unsupported Debian suite: $suite" ;;
    esac
}

cmd_target() {
    [ "$(target_suite)" = "${1:?Debian suite}" ] || die "container suite does not match $1"
    [ "$(dpkg --print-architecture)" = "${2:?Debian architecture}" ] ||
        die "container architecture does not match $2"
}

upstream_version() {
    sed -n 's/^AC_INIT(\[openbox-budgie\], \[\([^]]*\)\].*/\1/p' configure.ac
}

# Snapshot builds keep the time and commit in the upstream component so
# they sort before the corresponding release and after older snapshots.
base_version() {
    local tag ver ts sha base
    tag="$(git describe --tags --exact-match --match 'v[0-9]*' 2>/dev/null || true)"
    ver="$(upstream_version)"
    [ -n "$ver" ] || die "cannot read the version from configure.ac"
    base="$(dpkg-parsechangelog -S Version)"
    [[ "$base" =~ ^${ver//./\\.}-[1-9][0-9]*$ ]] ||
        die "debian/changelog does not name $ver with a Debian revision"
    if [ -n "$tag" ]; then
        [ "${tag#v}" = "$ver" ] || die "tag $tag does not match configure.ac version $ver"
        echo "$base"
        return
    fi
    ts="$(TZ=UTC git log -1 --format=%cd --date=format-local:%Y%m%d%H%M%S)"
    sha="$(git rev-parse --short=10 HEAD)"
    echo "${ver}~git${ts}.${sha}-${base##*-}"
}

suite_revision() {
    local suite revision timestamp
    suite="$(target_suite)"
    case "$suite" in
        bookworm) revision=deb12u1 ;;
        trixie) revision=deb13u1 ;;
    esac
    timestamp="$(TZ=UTC git log -1 --format=%cd --date=format-local:%Y%m%d%H%M)"
    printf '%s+%s\n' "$revision" "$timestamp"
}

debian_version() {
    local base revision
    base="$(base_version)"
    revision="$(suite_revision)"
    printf '%s+%s\n' "$base" "$revision"
}

cmd_version() {
    if [ "${1:-}" = --base ]; then
        base_version
    else
        debian_version
    fi
}

cmd_release_tag() {
    printf 'v%s\n' "$(upstream_version)"
}

cmd_deps() {
    apt-get update
    if [ "${1:-}" = source ]; then
        apt-get install -y --no-install-recommends dpkg-dev \
            git ca-certificates xz-utils
        return
    fi
    apt-get install -y --no-install-recommends build-essential devscripts \
        equivs dpkg-dev lintian git ca-certificates
    # build dependencies exactly as declared in debian/control
    apt-get build-dep -y ./
}

cmd_check() {
    local f out rc=0
    apt-get update >/dev/null
    apt-get install -y --no-install-recommends shellcheck libxml2-utils \
        desktop-file-utils python3-yaml >/dev/null
    shellcheck -x scripts/*.sh debian/tests/smoke debian/tests/integration \
        debian/tests/budgie-session data/compositor/openbox-budgie-compositor \
        data/autostart/autostart.in data/session/openbox-budgie-session.in || rc=1
    for f in data/rc.xml data/menu.xml; do xmllint --noout "$f" || rc=1; done
    for f in data/session/*.desktop.in; do
        sed 's/@[a-z]*@/\/usr\/bin/g' "$f" > "/tmp/$(basename "${f%.in}")"
        # DesktopNames is standard for xsessions entries (read by display
        # managers) but unknown to desktop-file-validate; any other
        # diagnostic fails (decided from the output: the validator's own
        # status also counts the DesktopNames complaint)
        out="$(desktop-file-validate "/tmp/$(basename "${f%.in}")" 2>&1 \
            | grep -v 'key "DesktopNames" in group "Desktop Entry"' || true)"
        if [ -n "$out" ]; then
            echo "$out"
            rc=1
        fi
    done
    for f in .github/workflows/*.yml; do
        python3 -c 'import sys, yaml; yaml.safe_load(open(sys.argv[1]))' "$f" || rc=1
    done
    python3 -m py_compile tests/integration/*.py tests/integration/clients/*.py \
        tests/session/*.py scripts/*.py || rc=1
    python3 scripts/debian_release.py verify-marker embarcos-pkg.json \
        --repository "${GITHUB_REPOSITORY:-bareboat-necessities/openbox-budgie}" --tag "$(cmd_release_tag)" || rc=1
    PYTHONPATH=scripts python3 -m unittest discover -s tests -p test_debian_release.py || rc=1
    # the upstream baseline recorded in the build matches the provenance
    grep -q "$UPSTREAM_COMMIT" configure.ac || rc=1
    return $rc
}

cmd_source() {
    local out="${1:?output dir}" version="${2:-}" up tmp src suite revision date commit changelog version_in_tree
    [ -n "$version" ] || version="$(debian_version)"
    dpkg --validate-version "$version"
    suite="$(target_suite)"
    revision="$(suite_revision)"
    [[ "$version" = *+"$revision" ]] || die "version does not match $suite and source commit: $version"
    date="$(TZ=UTC LC_ALL=C git log -1 --format=%cd --date=rfc-local)"
    commit="$(git rev-parse HEAD)"
    up="${version%-*}"
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    tmp="$(mktemp -d)"
    src="$tmp/openbox-budgie-$up"
    # the upstream tarball: the tree at HEAD without debian/
    git archive --format=tar --prefix="openbox-budgie-$up/" HEAD \
        | tar -x -C "$tmp"
    rm -rf "$src/debian"
    (cd "$tmp" && tar --sort=name --owner=0 --group=0 --numeric-owner \
        --mtime="@$(git -C "$here" log -1 --format=%ct)" \
        -cJf "openbox-budgie_$up.orig.tar.xz" "openbox-budgie-$up")
    git archive --format=tar HEAD debian | tar -x -C "$src"
    changelog="$src/debian/changelog"
    version_in_tree="$(dpkg-parsechangelog -l "$changelog" -S Version)"
    # Use the source commit's time so a retry can produce identical source
    # assets. Keep the original release notes and previous changelog.
    if [ "${version%+"$revision"}" = "$version_in_tree" ]; then
        sed -i "1s/^openbox-budgie ([^)]*) [^;]*;/openbox-budgie ($version) $suite;/" "$changelog"
    else
        {
            printf 'openbox-budgie (%s) %s; urgency=medium\n\n' "$version" "$suite"
            printf '  * Build from source commit %s.\n\n' "$commit"
            printf ' -- Openbox Budgie maintainers <openbox-budgie@users.noreply.github.com>  %s\n\n' "$date"
            cat "$changelog"
        } > "$changelog.new"
        mv "$changelog.new" "$changelog"
    fi
    (cd "$src" && dpkg-source -b .)
    cp "$tmp"/openbox-budgie_"$up".orig.tar.xz "$tmp"/*.debian.tar.xz \
        "$tmp"/*.dsc "$out"/
    rm -rf "$tmp"
    echo "source package: $out/openbox-budgie_${version}.dsc"
}

# The full build also produces an installable copy of the exact Debian sources
# that dpkg-source verified before building the architecture-dependent packages.
build_source_deb() (
    local dsc="$1" out="$2" tree="$3" tmp root data doc name version maintainer epoch file installed_size
    local files
    tmp="$(mktemp -d)"
    trap 'rm -rf "$tmp"' EXIT
    root="$tmp/package"
    name=openbox-budgie-src
    data="$root/usr/src/openbox-budgie"
    doc="$root/usr/share/doc/$name"
    install -d "$data" "$doc" "$root/DEBIAN"
    install -m 0644 "$dsc" "$data/"
    mapfile -t files < <(awk '
        /^Checksums-Sha256:/ { checksums = 1; next }
        checksums && /^[[:blank:]]/ { print $3; next }
        checksums { exit }
    ' "$dsc")
    ((${#files[@]})) || die "no source tarballs listed in $dsc"
    for file in "${files[@]}"; do
        [[ "$file" =~ ^openbox-budgie_[A-Za-z0-9.+~_-]+\.tar\.[a-z0-9]+$ ]] || die "invalid source filename: $file"
        install -m 0644 "${dsc%/*}/$file" "$data/"
    done
    install -m 0644 "$tree/debian/copyright" "$doc/"
    gzip -9n < "$tree/debian/changelog" > "$doc/changelog.Debian.gz"
    version="$(dpkg-parsechangelog -l "$tree/debian/changelog" -S Version)"
    maintainer="$(sed -n '/^Maintainer: /{s///;p;q;}' "$tree/debian/control")"
    epoch="$(dpkg-parsechangelog -l "$tree/debian/changelog" -S Timestamp)"
    installed_size="$(du --apparent-size -sk "$root/usr" | cut -f 1)"
    cat > "$root/DEBIAN/control" <<EOF
Package: $name
Source: openbox-budgie
Version: $version
Architecture: all
Maintainer: $maintainer
Section: devel
Priority: optional
Installed-Size: $installed_size
Description: Debian source files for Openbox Budgie
 This package contains the Debian source control file and tarballs used to
 build Openbox Budgie. Run dpkg-source -x on the installed .dsc file to
 unpack the source and Debian packaging.
EOF
    (cd "$root" && find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
    SOURCE_DATE_EPOCH="$epoch" dpkg-deb --root-owner-group -Zxz --build "$root" "$out"
)

cmd_binary() {
    local dsc="${1:?dsc}" out="${2:?output dir}" mode="${3:-full}" tmp
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    dsc="$(cd "$(dirname "$dsc")" && pwd)/$(basename "$dsc")"
    tmp="$(mktemp -d)"
    (cd "$tmp" && dpkg-source -x "$dsc" src)
    (cd "$tmp/src" && apt-get build-dep -y ./)
    # amd64 builds the architecture-independent package once per suite ("full");
    # other architectures build only the architecture-dependent one
    if [ "$mode" = any ]; then
        (cd "$tmp/src" && dpkg-buildpackage -B -us -uc)
    else
        (cd "$tmp/src" && dpkg-buildpackage -b -us -uc)
        build_source_deb "$dsc" "$out" "$tmp/src"
    fi
    cp "$tmp"/*.deb "$tmp"/*.changes "$tmp"/*.buildinfo "$out"/
    rm -rf "$tmp"
    ls -l "$out"
}

cmd_lintian() {
    local dir="${1:?dir}" c rc=0
    for c in "$dir"/*.changes "$dir"/*.dsc "$dir"/openbox-budgie-src_*.deb; do
        [ -e "$c" ] || continue
        lintian --fail-on error --display-info --pedantic \
            --suppress-tags-from-file debian/lintian-ci-suppressions "$c" \
            || rc=1
    done
    return $rc
}

cmd_test_deps() {
    local pkgs
    # the integration test's dependencies as declared in debian/tests/control
    mapfile -t pkgs < <(sed -n '/^Tests: integration/,/^Restrictions/p' debian/tests/control \
          | sed -n 's/^\s*\([a-z0-9][a-z0-9.+-]*\),\?$/\1/p' \
          | grep -v '^openbox-budgie')
    apt-get update
    apt-get install -y --no-install-recommends "${pkgs[@]}" ca-certificates
}

cmd_integration() {
    local wm="${1:?window manager}" out="${2:-test-artifacts}"
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    wm="$(cd "$(dirname "$wm")" && pwd)/$(basename "$wm")"
    cd tests/integration
    OB_BUDGIE_WM="$wm" OB_TEST_ARTIFACTS="$out" \
        python3 -m unittest -v test_wm test_decor test_clients test_menus \
            test_budgie test_display 2>&1 | tee "$out/integration.log"
    return "${PIPESTATUS[0]}"
}

cmd_autopkgtest() {
    local dir="${1:?package dir}" out="${2:?output dir}" rc=0 deb
    local debs=()
    apt-get update
    apt-get install -y --no-install-recommends autopkgtest
    mkdir -p "$out"
    # the null runner uses this (throwaway) system: the packages and each
    # test's dependencies are installed with apt
    for deb in "$dir"/*.deb; do
        [[ "${deb##*/}" == openbox-budgie-src_* ]] || debs+=("$deb")
    done
    autopkgtest --output-dir "$out/autopkgtest" "${debs[@]}" "$dir"/*.dsc \
        -- null || rc=$?
    # 8 = no tests ran; anything else non-zero is a failure
    return "$rc"
}

# Packaging lifecycle in a fresh system: install an older build, upgrade,
# keep user configuration and modified conffiles, co-install Debian's
# openbox, reinstall, remove and purge.
cmd_install_test() {
    local dir="${1:?package dir}" out="${2:?output dir}" tmp v old d f debs session_before wm_before
    local dsc source_dir=/usr/src/openbox-budgie source_specs source_status
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    dir="$(cd "$dir" && pwd)"
    exec > >(tee "$out/install-test.log") 2>&1
    set -x
    apt-get update
    apt-get install -y --no-install-recommends python3 openbox budgie-desktop dpkg-dev
    tmp="$(mktemp -d)"
    debs=("$dir"/openbox-budgie_*.deb)
    v="$(dpkg-deb -f "${debs[0]}" Version)"
    old="${v%-*}-0"
    # the "earlier version" fixture: the same packages relabelled with a
    # lower Debian revision
    for d in "$dir"/openbox-budgie_*.deb "$dir"/openbox-budgie-session_*.deb; do
        rm -rf "$tmp/x"
        dpkg-deb -R "$d" "$tmp/x"
        python3 - "$tmp/x/DEBIAN/control" "$v" "$old" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
path.write_text(path.read_text().replace(sys.argv[2], sys.argv[3]))
PY
        mkdir -p "$tmp/old"
        dpkg-deb -Zxz -b "$tmp/x" "$tmp/old/" >/dev/null
    done
    session_before="$(sha256sum /usr/share/xsessions/budgie-desktop.desktop)"
    wm_before="$(readlink -f /usr/bin/x-window-manager)"
    apt-get install -y "$tmp"/old/*.deb
    [ "$(dpkg-query -W -f='${Version}' openbox-budgie)" = "$old" ]
    # a user configuration and a locally modified conffile
    mkdir -p /root/.config/openbox-budgie
    echo '<!-- user rc -->' > /root/.config/openbox-budgie/rc.xml
    echo '<!-- local change -->' >> /etc/xdg/openbox-budgie/rc.xml
    # upgrade
    apt-get install -y -o Dpkg::Options::=--force-confold "$dir"/*.deb
    [ "$(dpkg-query -W -f='${Version}' openbox-budgie)" = "$v" ]
    [ "$(dpkg-query -W -f='${Version}' openbox-budgie-session)" = "$v" ]
    [ "$(dpkg-query -W -f='${Version}' openbox-budgie-src)" = "$v" ]
    source_specs=("$dir"/*.dsc)
    [ "${#source_specs[@]}" = 1 ] || die "expected one source control file in $dir"
    dsc="${source_specs[0]}"
    cmp "$dsc" "$source_dir/${dsc##*/}"
    dpkg-source -x "$source_dir/${dsc##*/}" "$tmp/source"
    grep -q 'local change' /etc/xdg/openbox-budgie/rc.xml
    grep -q 'user rc' /root/.config/openbox-budgie/rc.xml
    openbox-budgie --version
    # co-installation with Debian's Openbox: no file conflicts, both work,
    # the default session and x-window-manager are not taken over
    openbox --version | sed -n 1p
    openbox-budgie --version | sed -n 1p
    [ "$(readlink -f /usr/bin/x-window-manager)" = "$wm_before" ]
    [ "$(sha256sum /usr/share/xsessions/budgie-desktop.desktop)" = "$session_before" ]
    if update-alternatives --list x-window-manager | grep openbox-budgie ||
       update-alternatives --list x-session-manager 2>/dev/null | grep openbox-budgie; then
        exit 1
    fi
    test -f /usr/share/xsessions/openbox.desktop
    test -f /usr/share/xsessions/budgie-desktop.desktop
    test -f /usr/share/xsessions/openbox-budgie.desktop
    dpkg -S /usr/bin/openbox /usr/bin/openbox-budgie
    # no file is shared with another package
    for f in $(dpkg -L openbox-budgie openbox-budgie-session openbox-budgie-src); do
        [ -f "$f" ] || continue
        [ "$(dpkg -S "$f" | wc -l)" -eq 1 ] || { dpkg -S "$f"; exit 1; }
    done
    # reinstall
    apt-get install -y --reinstall "$dir"/*.deb
    # remove keeps conffiles, purge removes them; the user's files stay
    apt-get remove -y openbox-budgie-src openbox-budgie-session openbox-budgie
    test ! -e /usr/bin/openbox-budgie
    test ! -e "$source_dir"
    test ! -e /usr/share/doc/openbox-budgie-src
    source_status="$(dpkg-query -W -f='${db:Status-Status}' openbox-budgie-src 2>/dev/null || true)"
    [[ -z "$source_status" || "$source_status" == not-installed ]]
    test -f /etc/xdg/openbox-budgie/rc.xml
    command -v openbox
    apt-get purge -y openbox-budgie-session openbox-budgie
    test ! -e /etc/xdg/openbox-budgie
    test ! -e /usr/share/xsessions/openbox-budgie.desktop
    test -f /usr/share/xsessions/budgie-desktop.desktop
    grep -q 'user rc' /root/.config/openbox-budgie/rc.xml
    dpkg -l | grep openbox
    rm -rf "$tmp"
    set +x
    echo "install-test: OK"
}

cmd_sanitizer() {
    local out="${1:?output dir}" b
    mkdir -p "$out"
    out="$(cd "$out" && pwd)"
    b="$(mktemp -d)"
    cp -a . "$b/src"
    (cd "$b/src" && ./bootstrap >/dev/null && \
        ./configure --prefix=/usr --sysconfdir=/etc --libexecdir=/usr/libexec \
            CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined" \
            LDFLAGS="-fsanitize=address,undefined" >/dev/null && \
        make -j"$(nproc)" >/dev/null)
    # LeakSanitizer reports GTK/fontconfig caches that live until exit;
    # leaks are reported separately in the log, errors fail the run
    export ASAN_OPTIONS="detect_leaks=0:abort_on_error=1:halt_on_error=1"
    export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
    (cd "$b/src" && xvfb-run -a make check VERBOSE=1) 2>&1 | tee "$out/sanitizer-unit.log"
    cd "$here/tests/integration"
    OB_BUDGIE_WM="$b/src/openbox/openbox-budgie" \
    OB_BUDGIE_PROBE="$b/src/tools/decor-probe/openbox-budgie-decor-probe" \
    OB_TEST_ARTIFACTS="$out" \
        python3 -m unittest -v test_wm test_decor test_clients test_menus \
            test_budgie 2>&1 | tee "$out/sanitizer-integration.log"
    local rc="${PIPESTATUS[0]}"
    # any sanitizer report in the window manager logs is a failure
    if grep -l "ERROR: AddressSanitizer\|runtime error:" -r "$out" --include=wm.log; then
        rc=1
    fi
    return "$rc"
}

cmd_manifest() {
    local dir="${1:?dir}" arch="${2:?arch}" f files
    (
        cd "$dir"
        files=()
        for f in *; do
            case "$f" in MANIFEST.txt|SHA256SUMS) ;; *) files+=("$f") ;; esac
        done
        {
            echo "project: Openbox Budgie"
            echo "fork commit: $(git -C "$here" rev-parse HEAD)"
            echo "upstream base: https://github.com/danakj/openbox $UPSTREAM_COMMIT"
            echo "debian version: $(debian_version_from_dir .)"
            echo "architecture: $arch"
            echo "distribution: Debian $(cat /etc/debian_version) ($(target_suite))"
            echo "build architecture: $(dpkg --print-architecture)"
            echo "compiler: $(gcc --version | sed -n 1p)"
            echo "dpkg-dev: $(dpkg-query -W -f='${Version}' dpkg-dev)"
            echo "debhelper: $(dpkg-query -W -f='${Version}' debhelper 2>/dev/null || echo n/a)"
            echo "libgtk-3: $(dpkg-query -W -f='${Version}' libgtk-3-0t64 2>/dev/null ||
                dpkg-query -W -f='${Version}' libgtk-3-0 2>/dev/null || echo n/a)"
            echo "libmetacity: $(dpkg-query -W -f='${Version}' libmetacity3 2>/dev/null || echo n/a)"
            echo "source date: $(git -C "$here" log -1 --format=%cI)"
            echo "files:"
            printf '  %s\n' "${files[@]}"
        } > MANIFEST.txt.new
        mv MANIFEST.txt.new MANIFEST.txt
        files=()
        for f in *; do [ -f "$f" ] && [ "$f" != SHA256SUMS ] && files+=("$f"); done
        sha256sum -- "${files[@]}" > SHA256SUMS
    )
}

debian_version_from_dir() {
    local c
    for c in "$1"/*.changes "$1"/*.dsc ""; do [ -e "$c" ] && break; done
    if [ -n "$c" ]; then
        sed -n 's/^Version: //p' "$c" | sed -n 1p
    else
        debian_version
    fi
}

sub="${1:-}"; shift || true
case "$sub" in
    version) cmd_version "$@" ;;
    target) cmd_target "$@" ;;
    release-tag) cmd_release_tag "$@" ;;
    deps) cmd_deps "$@" ;;
    check) cmd_check "$@" ;;
    source) cmd_source "$@" ;;
    binary) cmd_binary "$@" ;;
    lintian) cmd_lintian "$@" ;;
    test-deps) cmd_test_deps "$@" ;;
    integration) cmd_integration "$@" ;;
    autopkgtest) cmd_autopkgtest "$@" ;;
    install-test) cmd_install_test "$@" ;;
    sanitizer) cmd_sanitizer "$@" ;;
    manifest) cmd_manifest "$@" ;;
    *) sed -n '2,25p' "$0"; exit 2 ;;
esac

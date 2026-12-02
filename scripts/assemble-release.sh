#!/bin/bash
# Assemble files from the successful six-target CI matrix. Keep the exact
# Debian filenames inside the provenance bundles so .changes and .dsc files
# remain useful even when GitHub normalizes a displayed release asset name.
set -euo pipefail
shopt -s nullglob

input="${1:?downloaded artifact directory}"
output="${2:?output directory}"
mkdir -p "$output"/{bookworm,trixie,provenance}
for suite in bookworm trixie; do
    for arch in amd64 arm64 armhf; do
        artifact="$input/openbox-budgie-$suite-$arch"
        (cd "$artifact" && sha256sum --strict --check SHA256SUMS)
        for package in "$artifact"/*.deb; do
            name="$(basename "$package")"
            dest="$output/$suite/$name"
            if [ -f "$dest" ]; then
                cmp "$package" "$dest"
            else
                cp "$package" "$dest"
            fi
        done
        provenance=("$artifact"/*.changes "$artifact"/*.buildinfo \
            "$artifact"/MANIFEST.txt "$artifact"/source)
        tar --sort=name --mtime="@$(git log -1 --format=%ct)" \
            --owner=0 --group=0 --numeric-owner \
            -C "$artifact" -cJf "$output/provenance/openbox-budgie-$suite-$arch-build.tar.xz" \
            "${provenance[@]##*/}"
    done
done

supporting=()
for artifact in "$output"/provenance/*.tar.xz; do
    supporting+=(--asset "$artifact")
done
python3 scripts/debian_release.py stage \
    --repository "${GITHUB_REPOSITORY:?GitHub repository}" \
    --tag "$(scripts/ci.sh release-tag)" \
    --source-commit "$(git rev-parse HEAD)" \
    --suite-dir "bookworm=$output/bookworm" --suite-dir "trixie=$output/trixie" \
    --require-package openbox-budgie --require-package openbox-budgie-session \
    --require-package openbox-budgie-src \
    --marker embarcos-pkg.json \
    "${supporting[@]}" --output "$output/staged"

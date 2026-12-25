#!/usr/bin/env bash
# Builds flameshot-fast_<version>_amd64.deb (no root needed: dpkg-deb under fakeroot).
#   fast/packaging/build-deb.sh [--spawn-at PATH]
# Output: fast/out/dist/
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
SPAWN_AT="$HOME/.local/bin/spawn-at"
[ "${1:-}" = "--spawn-at" ] && SPAWN_AT="$2"

UPSTREAM="$(sed -n 's/^set(FLAMESHOT_VERSION \(.*\))/\1/p' CMakeLists.txt | head -1)"
FASTREV="${FASTREV:-2}"
VERSION="${UPSTREAM}+fast${FASTREV}"
ARCH="$(dpkg --print-architecture)"
OUT="$ROOT/fast/out/dist"
mkdir -p "$OUT"

SB="$(mktemp -d /tmp/w11c-sandbox.XXXXXX)"
cleanup() {
    if [[ "$SB" == /tmp/w11c-sandbox.* ]] && [ -d "$SB" ] && ! findmnt -M "$SB" >/dev/null 2>&1; then rm -rf "$SB"; fi
}
trap cleanup EXIT
STAGE="$SB/pkg"

BUILD="$ROOT/build-deb"
cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DUSE_WAYLAND_CLIPBOARD=OFF -DCMAKE_INSTALL_PREFIX=/usr >/dev/null
cmake --build "$BUILD" -j"$(nproc)"
DESTDIR="$STAGE" cmake --install "$BUILD" >/dev/null
strip --strip-unneeded "$STAGE/usr/bin/flameshot"
# development files of the bundled static libraries do not belong in the package
rm -rf "$STAGE/usr/include" "$STAGE/usr/lib/x86_64-linux-gnu"

install -Dm755 fast/packaging/flameshot-fast-launch "$STAGE/usr/bin/flameshot-fast-launch"
install -Dm755 fast/packaging/flameshot-fast-setup  "$STAGE/usr/bin/flameshot-fast-setup"
if [ -x "$SPAWN_AT" ]; then
    install -Dm755 "$SPAWN_AT" "$STAGE/usr/lib/flameshot-fast/spawn-at"
else
    echo "warning: spawn-at not found at $SPAWN_AT; package built without it" >&2
fi
install -Dm644 fast/docs/INSTALL.md "$STAGE/usr/share/doc/flameshot-fast/INSTALL.md"
install -Dm644 .github/README.md    "$STAGE/usr/share/doc/flameshot-fast/README.md"
install -Dm644 LICENSE              "$STAGE/usr/share/doc/flameshot-fast/copyright"

# shared library dependencies
mkdir -p "$SB/shl/debian"
printf 'Source: flameshot-fast\n\nPackage: flameshot-fast\nArchitecture: any\n' >"$SB/shl/debian/control"
SHLIBS="$(cd "$SB/shl" && dpkg-shlibdeps -O -e"$STAGE/usr/bin/flameshot" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')"
[ -n "$SHLIBS" ] || { echo "dpkg-shlibdeps found nothing" >&2; exit 1; }

SIZE="$(du -sk "$STAGE" | cut -f1)"
mkdir -p "$STAGE/DEBIAN"
cat >"$STAGE/DEBIAN/control" <<CTL
Package: flameshot-fast
Version: $VERSION
Architecture: $ARCH
Maintainer: Harsh Patel <harshp2008@users.noreply.github.com>
Installed-Size: $SIZE
Depends: $SHLIBS, xdg-desktop-portal
Recommends: tesseract-ocr, tesseract-ocr-eng, wl-clipboard, xdg-desktop-portal-gnome | xdg-desktop-portal-gtk, libnotify-bin
Conflicts: flameshot
Replaces: flameshot
Provides: flameshot
Section: graphics
Priority: optional
Homepage: https://github.com/harshp2008/flameshot-fast
Description: Flameshot with fast per-monitor capture and OCR (fork)
 Flameshot $UPSTREAM plus an optional ScreenCast-portal/PipeWire capture
 backend (a single monitor in ~0.2 s instead of seconds on multi-monitor
 Wayland), "flameshot ocr" (copy recognized text), and a setup tool that
 installs the GNOME shortcuts: run "flameshot-fast-setup" once as your user.
 Replaces the distribution's flameshot package.
CTL
cat >"$STAGE/DEBIAN/postinst" <<'POST'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
    echo "flameshot-fast installed. As your normal user, run once:  flameshot-fast-setup"
fi
exit 0
POST
chmod 755 "$STAGE/DEBIAN/postinst"
(cd "$STAGE" && find usr -type f -print0 | sort -z | xargs -0 md5sum >DEBIAN/md5sums)

DEB="$OUT/flameshot-fast_${VERSION}_${ARCH}.deb"
fakeroot dpkg-deb --root-owner-group --build "$STAGE" "$DEB" >/dev/null
echo "built: $DEB ($(du -h "$DEB" | cut -f1))"

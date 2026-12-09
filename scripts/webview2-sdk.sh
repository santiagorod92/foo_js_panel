#!/usr/bin/env bash
usage() {
  cat <<'USAGE'
Usage: scripts/webview2-sdk.sh [DIR]
Prints the folder of the pinned Microsoft WebView2 SDK (NuGet Microsoft.Web.WebView2, BSD-3-Clause),
fetching it first when missing: DIR/webview2-<version>/{include,x64,x86,arm64,LICENSE.txt}. DIR
defaults to SDK_ROOT (see scripts/toolchain.sh). Only the headers and WebView2LoaderStatic.lib
are kept; the package is checked against its SHA-256.
USAGE
}
case "${1:-}" in -h|--help) usage; exit 0 ;; esac

set -euo pipefail
. "$(dirname "$0")/toolchain.sh"
VERSION=1.0.4314.35
SHA256=90778deb1b77e36292828b4b5833c9255c27533f40e0ddd55891ae718944edc4
OUT="${1:-$SDK_ROOT}/webview2-$VERSION"
if [ ! -f "$OUT/x64/WebView2LoaderStatic.lib" ]; then
  work="$(mktemp -d)"
  trap 'rm -rf "$work"' EXIT
  curl -fsSL -o "$work/p.nupkg" "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$VERSION/microsoft.web.webview2.$VERSION.nupkg"
  got="$( (sha256sum "$work/p.nupkg" 2>/dev/null || shasum -a 256 "$work/p.nupkg") | cut -d' ' -f1)"
  [ "$got" = "$SHA256" ] || { echo "WebView2 SDK $VERSION: SHA-256 mismatch ($got)" >&2; exit 1; }
  unzip -q "$work/p.nupkg" 'build/native/*' LICENSE.txt -d "$work/x"
  mkdir -p "$work/out/include"
  cp "$work/x/build/native/include/WebView2.h" "$work/x/build/native/include/WebView2EnvironmentOptions.h" "$work/out/include/"
  for a in x64 x86 arm64; do mkdir -p "$work/out/$a"; cp "$work/x/build/native/$a/WebView2LoaderStatic.lib" "$work/out/$a/"; done
  cp "$work/x/LICENSE.txt" "$work/out/"
  mkdir -p "$(dirname "$OUT")"
  rm -rf "$OUT"
  mv "$work/out" "$OUT"
fi
echo "$OUT"

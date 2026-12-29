#!/bin/bash
# Installs or updates what Crate Seven's YouTube tab needs: yt-dlp and Deno.
# Both come from their official GitHub releases and are checked against the published checksums.
# YouTube changes often. If grabs stop working, run this again to update.
set -euo pipefail
HOME_DIR="$HOME/.crate-seven"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$HOME_DIR"
case "$(uname -m)" in arm64) CPU=aarch64 ;; *) CPU=x86_64 ;; esac
if [ "$(sysctl -in hw.optional.arm64 2>/dev/null || true)" = "1" ]; then CPU=aarch64; fi

check() { # file, expected sha256
  local got; got="$(shasum -a 256 "$1" | awk '{print $1}')"
  if [ -z "$2" ] || [ "$got" != "$2" ]; then echo "Checksum mismatch for $(basename "$1"). Nothing was changed."; exit 1; fi
}

echo "Downloading yt-dlp..."
Y="https://github.com/yt-dlp/yt-dlp/releases/latest/download"
curl -fL --progress-bar "$Y/yt-dlp_macos.zip" -o "$WORK/yt-dlp_macos.zip"
curl -fsSL "$Y/SHA2-256SUMS" -o "$WORK/sums"
check "$WORK/yt-dlp_macos.zip" "$(awk '$2 == "yt-dlp_macos.zip" {print $1}' "$WORK/sums")"

echo "Downloading Deno..."
D="https://github.com/denoland/deno/releases/latest/download/deno-$CPU-apple-darwin.zip"
curl -fL --progress-bar "$D" -o "$WORK/deno.zip"
curl -fsSL "$D.sha256sum" -o "$WORK/deno.sum"
check "$WORK/deno.zip" "$(grep -oE '[0-9a-fA-F]{64}' "$WORK/deno.sum" | head -1 | tr 'A-F' 'a-f')"

mkdir "$WORK/yt-dlp" "$WORK/deno"
unzip -q "$WORK/yt-dlp_macos.zip" -d "$WORK/yt-dlp"
unzip -q "$WORK/deno.zip" -d "$WORK/deno"
"$WORK/yt-dlp/yt-dlp_macos" --version >/dev/null
"$WORK/deno/deno" --version >/dev/null
rm -rf "$HOME_DIR/yt-dlp" "$HOME_DIR/deno"
mv "$WORK/yt-dlp" "$HOME_DIR/yt-dlp"
mv "$WORK/deno" "$HOME_DIR/deno"
echo "Ready: yt-dlp $("$HOME_DIR/yt-dlp/yt-dlp_macos" --version), $("$HOME_DIR/deno/deno" --version | head -1)"
echo "You can close this window and use the YouTube tab in Crate Seven."

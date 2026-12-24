#!/bin/sh
# Installs the latest yike release on macOS or Linux.
# YIKE_BIN_DIR changes where it goes; YIKE_VERSION (for example v0.1.0) picks a release.
set -eu
main() {
  repo=https://github.com/imleaver/yike-cli/releases
  dir=${YIKE_BIN_DIR:-$HOME/.local/bin}
  case "$(uname -s)/$(uname -m)" in
    Darwin/*) f=yike-macos-universal.tar.gz ;;
    Linux/x86_64|Linux/amd64) f=yike-linux-x86_64.tar.gz ;;
    Linux/aarch64|Linux/arm64) f=yike-linux-arm64.tar.gz ;;
    *) echo "No ready-made yike for $(uname -s) $(uname -m); build it from source instead." >&2; exit 1 ;;
  esac
  if [ -n "${YIKE_VERSION:-}" ]; then base=$repo/download/$YIKE_VERSION; else base=$repo/latest/download; fi
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  for n in "$f" SHA256SUMS; do
    if command -v curl >/dev/null 2>&1; then curl -fsSL "$base/$n" -o "$tmp/$n"; else wget -qO "$tmp/$n" "$base/$n"; fi
  done
  want=$(awk -v f="$f" '$2 == f {print $1}' "$tmp/SHA256SUMS")
  if command -v sha256sum >/dev/null 2>&1; then got=$(sha256sum "$tmp/$f"); else got=$(shasum -a 256 "$tmp/$f"); fi
  got=${got%% *}
  if [ -z "$want" ] || [ "$want" != "$got" ]; then echo "Checksum mismatch for $f; nothing was installed." >&2; exit 1; fi
  mkdir "$tmp/x"
  tar -xzf "$tmp/$f" -C "$tmp/x"
  mkdir -p "$dir"
  cp "$tmp/x/yike" "$dir/.yike.new"
  chmod 755 "$dir/.yike.new"
  mv -f "$dir/.yike.new" "$dir/yike"
  echo "Installed $("$dir/yike" --version) to $dir/yike"
  case ":$PATH:" in *":$dir:"*) ;; *) echo "Add $dir to your PATH to run it as: yike" ;; esac
  echo "Next: yike login"
}
main

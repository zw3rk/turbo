#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
#
# Non-invasive, user-local registration of the turbo:// URL scheme
# (TURBO_UI_ADAPTATIONS §7.2). This script only installs handler files
# into per-user locations; it never modifies system settings, never
# uses sudo, and can be undone by deleting the installed files.
#
# Usage:
#   ./install.sh            # install for the current user
#   ./install.sh --print    # print what would be installed, change nothing
#
# Linux:   ~/.local/share/applications/turbo.desktop (+ update-desktop-database)
# macOS:   ~/Applications/Turbo.app (tiny wrapper running `turbo --open-url`)
# Windows: prints the .reg import command (HKCU, no admin needed)
set -eu

print_only=0
[ "${1:-}" = "--print" ] && print_only=1

here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
case "$(uname -s 2>/dev/null || echo unknown)" in
Linux*)
  dest="${XDG_DATA_HOME:-$HOME/.local/share}/applications/turbo.desktop"
  echo "Linux: $here/nix/turbo.desktop -> $dest"
  if [ "$print_only" = 0 ]; then
    mkdir -p "$(dirname -- "$dest")"
    cp "$here/nix/turbo.desktop" "$dest"
    command -v update-desktop-database >/dev/null 2>&1 &&
      update-desktop-database "$(dirname -- "$dest")" || true
    echo "Registered the turbo:// scheme handler for this user."
  fi
  ;;
Darwin*)
  dest="$HOME/Applications/Turbo.app"
  echo "macOS: $here/nix/Info.plist -> $dest/Contents/Info.plist"
  if [ "$print_only" = 0 ]; then
    mkdir -p "$dest/Contents/MacOS"
    cp "$here/nix/Info.plist" "$dest/Contents/Info.plist"
    printf '%s\n' '#!/bin/sh' 'exec turbo --open-url "$1"' \
      > "$dest/Contents/MacOS/turbo-url-handler"
    chmod +x "$dest/Contents/MacOS/turbo-url-handler"
    /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister \
      -f "$dest" >/dev/null 2>&1 || true
    echo "Registered the turbo:// scheme handler for this user."
  fi
  ;;
*)
  echo "Windows: import $here/nix/turbo-url-handler.reg with reg import"
  echo "(HKCU only, no admin rights). Point the command at your turbo.exe first."
  ;;
esac

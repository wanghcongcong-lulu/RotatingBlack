#!/bin/zsh
set -eu
set -o pipefail
cd "$(dirname "$0")"
ROOT="$PWD"
CONFIG="${1:-Release}"
case "$CONFIG" in
  Debug|Release) ;;
  *) echo 'Usage: ./Build.command Debug | Release'; exit 2 ;;
esac
mkdir -p "$ROOT/Build" "$ROOT/Build/Workspace"
export CLANG_MODULE_CACHE_PATH="$ROOT/Build/Workspace/ModuleCache"
xcodebuild -project "Rotating Black.xcodeproj" -scheme "Rotating Black" \
  -derivedDataPath "$ROOT/Build/DerivedData" \
  -configuration "$CONFIG" -destination 'generic/platform=macOS' \
  -disableAutomaticPackageResolution build \
  | tee "$ROOT/Build/$CONFIG.log"
APP="$ROOT/Build/DerivedData/Build/Products/$CONFIG/Rotating Black.app"
# The Documents File Provider sometimes tags newly created app directories
# as packages. This purely cosmetic bit on our own build product makes strict
# bundle checks fail. Leave all other metadata and every input untouched.
codesign --verify --deep --verbose=1 "$APP"
CHECK="$ROOT/Build/$CONFIG-strict.log"
if /usr/bin/xattr -p com.apple.FinderInfo "$APP" >/dev/null 2>&1; then
  /usr/bin/xattr -d com.apple.FinderInfo "$APP"
fi
if codesign --verify --deep --strict --verbose=2 "$APP" > "$CHECK" 2>&1; then
  cat "$CHECK"
else
  # File Provider can put the cosmetic FinderInfo tag back before codesign
  # finishes. Never treat an unrelated signature error as a tag conflict.
  cat "$CHECK" >&2
  if ! /usr/bin/grep -q 'Disallowed xattr com.apple.FinderInfo found on $' "$CHECK" ||
     /usr/bin/grep -E 'Disallowed xattr' "$CHECK" | /usr/bin/grep -vq 'com.apple.FinderInfo found on $'; then
    exit 1
  fi
  # Copy just the signed Contents into a fresh, private verification wrapper.
  # Keep every signed byte; do not remove any quarantine or security attribute.
  VERIFY=$(/usr/bin/mktemp -d "$ROOT/Build/.Verify-$CONFIG-XXXXXXXX")
  COPY="$VERIFY/Rotating Black.app"
  mkdir -p "$COPY"
  /usr/bin/ditto "$APP/Contents" "$COPY/Contents"
  /usr/bin/diff -qr "$APP/Contents" "$COPY/Contents"
  echo "Strict validation of byte-identical Contents in a fresh wrapper (original had FinderInfo)." | tee -a "$CHECK"
  codesign --verify --deep --strict --verbose=2 "$COPY" 2>&1 | tee -a "$CHECK"
  /usr/bin/python3 -B -c 'from pathlib import Path;import sys,shutil;p=Path(sys.argv[1]);assert p.parent.name=="Build" and p.name.startswith(".Verify-") and not p.is_symlink();shutil.rmtree(p)' "$VERIFY"
fi
echo "$APP"

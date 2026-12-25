#!/bin/bash
# Makes the app as a disk image that runs on Macs without Qt: package_app.sh
#
# Needs VCPKG_ROOT and QT_ROOT as for building. The result is for this team only: it isn't notarized,
# so other Macs refuse to open it unless the user allows it in System Settings.
set -euo pipefail
cd "$(dirname "$0")/.."
build=build/app-release
out=build/package

cmake --preset app-release >/dev/null
cmake --build --preset app-release --target editor
name=$(/usr/libexec/PlistBuddy -c "Print CFBundleName" $build/editor.app/Contents/Info.plist)
app="$out/$name.app"
rm -rf "$out"
mkdir -p "$out"
cp -R $build/editor.app "$app"
# It complains at length about database drivers. Nothing here uses them, and they need libraries
# that other Macs don't have; the check below finds whatever else is missing.
"$QT_ROOT/bin/macdeployqt" "$app" -qmldir=src/app/qml -verbose=0 2>/dev/null
rm -rf "$app/Contents/PlugIns/sqldrivers"
mkdir -p "$app/Contents/Resources/licenses"
cp src/app/icons/LICENSE "$app/Contents/Resources/licenses/lucide.txt"
cp src/engine/drawing/fonts/DejaVu-LICENSE "$app/Contents/Resources/licenses/dejavu.txt"
for port in ffmpeg whisper-cpp reflectcpp yyjson ggml; do
  notice=$build/vcpkg_installed/arm64-osx-13/share/$port/copyright
  [ ! -f "$notice" ] || cp "$notice" "$app/Contents/Resources/licenses/$port.txt"
done

# --- what must not be in it ---
binary="$app/Contents/MacOS/editor"
fail() {
  echo "$1" >&2
  exit 1
}
if grep -q "$(cd .. && pwd)/.env" "$binary"; then
  fail "The app was built with EDITOR_DEV_ENV: it would read this Mac's .env."
fi
key=$(sed -n 's/^NRP_API_KEY=//p' ../.env 2>/dev/null | tr -d "\"'" || true)
if [ -n "$key" ] && grep -rqF -f <(printf '%s' "$key") "$app"; then
  fail "The app contains the API key."
fi
find "$app" -type f \( -perm +111 -o -name '*.dylib' \) -print0 |
  while IFS= read -r -d '' file; do
    if otool -L "$file" 2>/dev/null | tail -n +2 | grep -E '^\s+(/opt|/usr/local|/Users)'; then
      fail "$file needs a library that other Macs don't have."
    fi
  done

# --- signing, without a certificate: Apple Silicon runs nothing unsigned ---
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

image="$out/$name.dmg"
ln -s /Applications "$out/Applications"
# Written outside the folder it is made from: inside, it would have to hold itself.
hdiutil create -quiet -volname "$name" -srcfolder "$out" -ov -format UDZO "$out.dmg"
mv "$out.dmg" "$image"
rm "$out/Applications"
echo "$PWD/$image"

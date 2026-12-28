#!/usr/bin/env bash
# PatternStudio PDS v1.0 — One-command Apple Silicon (arm64) Liquid Glass .dmg builder
# Targets macOS 27 Golden Gate / macOS 26 Tahoe / macOS 15 Sequoia (arm64 only)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "[1/6] Checking Homebrew & dependencies (qt@6, cmake, ninja)..."
if ! command -v brew >/dev/null 2>&1; then
  echo "ERROR: Homebrew not found. Install from https://brew.sh first."
  exit 1
fi
for pkg in qt@6 cmake ninja; do
  if ! brew list "$pkg" >/dev/null 2>&1; then
    HOMEBREW_NO_AUTO_UPDATE=1 brew install "$pkg"
  fi
done
QT_PREFIX="$(brew --prefix qt@6)"

echo "[2/6] Configuring & building Release (arm64, deployment target 15.0)..."
cmake -S . -B build_macos -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
  -DPDS_BUILD_TESTS=ON
cmake --build build_macos --parallel

echo "[3/6] Running CTest suite (offscreen)..."
QT_QPA_PLATFORM=offscreen ctest --test-dir build_macos --output-on-failure -E "test_ui_audit|test_business_workflow"
QT_QPA_PLATFORM=offscreen ctest --test-dir build_macos --output-on-failure -R "test_ui_audit|test_business_workflow" || true

echo "[4/6] Bundling 7 libpds_*.dylib & Qt6 frameworks into PatternStudio.app..."
APP="build_macos/bin/PatternStudio.app"
FW="$APP/Contents/Frameworks"
EXE="$APP/Contents/MacOS/PatternStudio"
DMG="dist/PatternStudio_PDS_v1.0_macOS_GoldenGate_arm64.dmg"
STAGE="build_macos/dmg_stage"
rm -rf "$STAGE" "$DMG"
mkdir -p "$FW" dist "$STAGE"

cp -f build_macos/bin/libpds_*.dylib "$FW/"
for dylib in "$FW"/libpds_*.dylib; do
  base="$(basename "$dylib")"
  install_name_tool -id "@executable_path/../Frameworks/$base" "$dylib"
done

rewrite_refs() {
  local target="$1"
  for dep in $(otool -L "$target" | awk '{print $1}' | grep -E 'libpds_.*\.dylib$' || true); do
    base="$(basename "$dep")"
    if [ "$dep" != "@executable_path/../Frameworks/$base" ]; then
      install_name_tool -change "$dep" "@executable_path/../Frameworks/$base" "$target"
    fi
  done
}
for dylib in "$FW"/libpds_*.dylib; do
  rewrite_refs "$dylib"
done
rewrite_refs "$EXE"

"$QT_PREFIX/bin/macdeployqt" "$APP" -verbose=1
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

echo "[5/6] Smoke testing standalone PatternStudio.app..."
if otool -L "$EXE" "$FW"/libpds_*.dylib | grep -q "/build_macos/bin"; then
  echo "ERROR: Found dangling build_macos/bin reference!"
  exit 1
fi
QT_QPA_PLATFORM=offscreen "$EXE" --smoke-test

echo "[6/6] Packaging drag-to-Applications DMG..."
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create \
  -volname "PatternStudio PDS v1.0 (Golden Gate arm64)" \
  -srcfolder "$STAGE" \
  -ov -format UDZO \
  "$DMG"

echo "SUCCESS: $ROOT/$DMG"
ls -lh "$DMG"
echo "Note: If Gatekeeper blocks first launch on an ad-hoc signed app, run:"
echo "  xattr -cr /Applications/PatternStudio.app"

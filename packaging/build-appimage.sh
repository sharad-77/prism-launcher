#!/usr/bin/env bash
# Build Prism Launcher AppImage
# Usage: ./packaging/build-appimage.sh [--skip-build]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_DIR/build"
DIST_DIR="$PROJECT_DIR/dist"
APPDIR="$BUILD_DIR/AppDir"
APPIMAGETOOL="$PROJECT_DIR/build-tools/appimagetool-x86_64.AppImage"

QT_LIB_DIR="/usr/lib"
QT_PLUGIN_DIR="/usr/lib/qt6/plugins"
QT_QML_DIR="/usr/lib/qt6/qml"

echo "=== Prism Launcher AppImage Builder ==="

# Step 0: Build if not skipping
if [[ "${1:-}" != "--skip-build" ]]; then
    echo "→ Building project..."
    cmake -S "$PROJECT_DIR" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build "$BUILD_DIR" --parallel "$(nproc)"
fi

# Step 1: Clean & create AppDir structure
echo "→ Creating AppDir..."
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin"
mkdir -p "$APPDIR/usr/lib/qt6/plugins/platforms"
mkdir -p "$APPDIR/usr/lib/qt6/plugins/imageformats"
mkdir -p "$APPDIR/usr/lib/qt6/plugins/iconengines"
mkdir -p "$APPDIR/usr/lib/qt6/plugins/xcbglintegrations"
mkdir -p "$APPDIR/usr/share/applications"
mkdir -p "$APPDIR/usr/share/icons/hicolor/scalable/apps"

# Step 2: Copy binary
echo "→ Copying binary..."
cp "$BUILD_DIR/prism-launcher" "$APPDIR/usr/bin/"
strip "$APPDIR/usr/bin/prism-launcher"

# Step 3: Copy desktop file & icon
cp "$PROJECT_DIR/packaging/prism-launcher.desktop" "$APPDIR/usr/share/applications/"
cp "$PROJECT_DIR/resources/icons/prism-launcher.svg" "$APPDIR/usr/share/icons/hicolor/scalable/apps/"

# Symlinks required by AppImage spec
ln -sf usr/share/applications/prism-launcher.desktop "$APPDIR/prism-launcher.desktop"
ln -sf usr/share/icons/hicolor/scalable/apps/prism-launcher.svg "$APPDIR/prism-launcher.svg"
ln -sf usr/share/icons/hicolor/scalable/apps/prism-launcher.svg "$APPDIR/.DirIcon"

# Step 4: Copy Qt6 shared libraries
echo "→ Bundling Qt6 libraries..."

# Libraries to bundle (Qt6 and their deps that aren't in every distro)
BUNDLE_LIBS=(
    libQt6Core.so.6
    libQt6Gui.so.6
    libQt6Widgets.so.6
    libQt6Quick.so.6
    libQt6QuickControls2.so.6
    libQt6QuickTemplates2.so.6
    libQt6Qml.so.6
    libQt6QmlMeta.so.6
    libQt6QmlModels.so.6
    libQt6Network.so.6
    libQt6OpenGL.so.6
    libQt6Svg.so.6
    libQt6DBus.so.6
    libQt6QmlWorkerScript.so.6
    libQt6ShaderTools.so.6
    libQt6QmlLocalStorage.so.6
)

for lib in "${BUNDLE_LIBS[@]}"; do
    src="$QT_LIB_DIR/$lib"
    if [[ -f "$src" ]]; then
        cp -L "$src" "$APPDIR/usr/lib/"
    elif [[ -f "$QT_LIB_DIR/$lib" ]]; then
        cp -L "$QT_LIB_DIR/$lib" "$APPDIR/usr/lib/"
    fi
done

# Also copy libs found by ldd that are Qt-related or uncommon
ldd "$BUILD_DIR/prism-launcher" | grep -oP '/usr/lib/\S+' | while read -r lib; do
    base=$(basename "$lib")
    # Skip system-standard libs
    case "$base" in
        libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|ld-linux*) continue ;;
        libX11.so*|libxcb.so*|libXext.so*|libXau.so*|libXdmcp.so*|libXi.so*) continue ;;
        libGL.so*|libGLX.so*|libGLdispatch.so*|libEGL.so*) continue ;;
        libOpenGL.so*|libdrm.so*|libgbm.so*) continue ;;
        libstdc++.so*|libgcc_s.so*) continue ;;
        libfontconfig.so*|libfreetype.so*) continue ;;
        libnvidia*|libvdpau*) continue ;;
    esac
    # Copy if not already there
    if [[ ! -f "$APPDIR/usr/lib/$base" ]]; then
        cp -L "$lib" "$APPDIR/usr/lib/" 2>/dev/null || true
    fi
done

# Step 5: Copy Qt6 plugins
echo "→ Bundling Qt6 plugins..."
cp "$QT_PLUGIN_DIR/platforms/libqxcb.so" "$APPDIR/usr/lib/qt6/plugins/platforms/"

for img in libqsvg.so libqjpeg.so libqgif.so libqico.so; do
    [[ -f "$QT_PLUGIN_DIR/imageformats/$img" ]] && \
        cp "$QT_PLUGIN_DIR/imageformats/$img" "$APPDIR/usr/lib/qt6/plugins/imageformats/"
done

[[ -f "$QT_PLUGIN_DIR/iconengines/libqsvgicon.so" ]] && \
    cp "$QT_PLUGIN_DIR/iconengines/libqsvgicon.so" "$APPDIR/usr/lib/qt6/plugins/iconengines/"

# XCB GL integrations
for gl in "$QT_PLUGIN_DIR/xcbglintegrations/"*.so; do
    [[ -f "$gl" ]] && cp "$gl" "$APPDIR/usr/lib/qt6/plugins/xcbglintegrations/"
done

# Step 6: Copy Qt6 QML modules
echo "→ Bundling QML modules..."
QML_MODULES=(
    QtQuick
    QtQml
    Qt5Compat
)
for mod in "${QML_MODULES[@]}"; do
    if [[ -d "$QT_QML_DIR/$mod" ]]; then
        mkdir -p "$APPDIR/usr/lib/qt6/qml/"
        cp -a "$QT_QML_DIR/$mod" "$APPDIR/usr/lib/qt6/qml/"
    fi
done

# Step 7: Write AppRun
echo "→ Writing AppRun..."
cat > "$APPDIR/AppRun" << 'APPRUN'
#!/usr/bin/env bash
SELF_DIR="$(cd "$(dirname "$0")" && pwd)"

# Save original paths so child processes inherit the host environment
export PRISM_ORIG_LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-}"
export PRISM_ORIG_QT_PLUGIN_PATH="${QT_PLUGIN_PATH:-}"
export PRISM_ORIG_QML2_IMPORT_PATH="${QML2_IMPORT_PATH:-}"
export PRISM_ORIG_XDG_DATA_DIRS="${XDG_DATA_DIRS:-}"
export PRISM_ORIG_QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-}"

# Ensure bundled xcb plugin is used cleanly on X11 and XWayland hosts
if [[ "${QT_QPA_PLATFORM:-}" != "offscreen" ]]; then
    export QT_QPA_PLATFORM="xcb"
fi

export LD_LIBRARY_PATH="$SELF_DIR/usr/lib:${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$SELF_DIR/usr/lib/qt6/plugins"
export QML_IMPORT_PATH="$SELF_DIR/usr/lib/qt6/qml"
export QML2_IMPORT_PATH="$SELF_DIR/usr/lib/qt6/qml"
export XDG_DATA_DIRS="$SELF_DIR/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
export QT_QPA_PLATFORM_PLUGIN_PATH="$SELF_DIR/usr/lib/qt6/plugins/platforms"

exec "$SELF_DIR/usr/bin/prism-launcher" "$@"
APPRUN
chmod +x "$APPDIR/AppRun"

# Step 8: Build the AppImage
echo "→ Building AppImage..."
mkdir -p "$DIST_DIR"

# Use appimagetool
export ARCH=x86_64
"$APPIMAGETOOL" --appimage-extract-and-run "$APPDIR" "$DIST_DIR/Prism-x86_64.AppImage"

echo ""
echo "✅ AppImage created: $DIST_DIR/Prism-x86_64.AppImage"
echo "   Size: $(du -h "$DIST_DIR/Prism-x86_64.AppImage" | cut -f1)"
echo ""
echo "To run:"
echo "  chmod +x $DIST_DIR/Prism-x86_64.AppImage"
echo "  ./Prism-x86_64.AppImage"

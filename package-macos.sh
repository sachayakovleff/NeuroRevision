#!/usr/bin/env bash
# Build a standalone macOS .app and DMG (native architecture).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
qt_root=""
skip_smoke=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --qt-root)
            if [[ $# -lt 2 ]]; then echo "Missing Qt path" >&2; exit 1; fi
            qt_root="$2"; shift 2 ;;
        --skip-smoke-test) skip_smoke=1; shift ;;
        -h|--help)
            echo "Usage: bash package-macos.sh [--qt-root /path/to/qt] [--skip-smoke-test]"
            exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
done
die() { echo "Error: $*" >&2; exit 1; }
[[ "$(uname -s)" == Darwin ]] || die "Build this DMG on macOS, or use the manual GitHub workflow."
arch="$(uname -m)"
case "$arch" in arm64|x86_64) ;; *) die "Unsupported architecture: $arch";; esac
version="$(sed -nE 's/^project\(NeuroRevision VERSION ([0-9]+\.[0-9]+\.[0-9]+).*$/\1/p' "$root/CMakeLists.txt")"
[[ -n "$version" ]] || die "Could not read the CMake release version."
for cmd in cmake xcode-select xcrun codesign hdiutil ditto lipo shasum; do
    command -v "$cmd" >/dev/null || die "Missing $cmd. Install Xcode Command Line Tools and CMake."
done
xcode-select -p >/dev/null 2>&1 || die "Run xcode-select --install first."
xcrun --find clang++ >/dev/null || die "Clang compiler not available."

if [[ -z "$qt_root" ]]; then
    for candidate in "${QT_ROOT_DIR:-}" "${QTDIR:-}" "${QT_ROOT:-}"; do
        if [[ -n "$candidate" && -f "$candidate/lib/cmake/Qt6/Qt6Config.cmake" ]]; then
            qt_root="$candidate"; break
        fi
    done
fi
if [[ -z "$qt_root" ]] && command -v brew >/dev/null; then
    candidate="$(brew --prefix qt 2>/dev/null || true)"
    if [[ -n "$candidate" && -f "$candidate/lib/cmake/Qt6/Qt6Config.cmake" ]]; then qt_root="$candidate"; fi
fi
if [[ -z "$qt_root" ]]; then
    count=0
    found=""
    for candidate in "$HOME"/Qt/6.*/macos; do
        if [[ -f "$candidate/lib/cmake/Qt6/Qt6Config.cmake" ]]; then found="$candidate"; count=$((count + 1)); fi
    done
    if [[ "$count" -eq 1 ]]; then qt_root="$found"; fi
fi
[[ -n "$qt_root" ]] || die "Qt 6 not found. Use brew install qt or --qt-root ~/Qt/6.x.x/macos."
[[ -d "$qt_root" ]] || die "Qt directory not found: $qt_root"
qt_root="$(cd "$qt_root" && pwd)"
[[ -f "$qt_root/lib/cmake/Qt6/Qt6Config.cmake" ]] || die "Invalid Qt 6 SDK: $qt_root"
deploy=""
for candidate in "$qt_root/bin/macdeployqt" "$qt_root/libexec/macdeployqt" "$qt_root/share/qt/libexec/macdeployqt"; do
    if [[ -x "$candidate" ]]; then deploy="$candidate"; break; fi
done
[[ -n "$deploy" ]] || die "macdeployqt is missing from this Qt kit."

build="$root/build-dist/macos-$arch"
dist="$root/dist"
mkdir -p "$dist"
work="$(mktemp -d "$dist/.package-mac.XXXXXX")"
trap 'rm -rf -- "$work"' EXIT
stage="$work/volume"
mkdir -p "$stage"
app="$stage/NeuroRevision.app"

echo "Building NeuroRevision $version for macOS $arch with $qt_root"
cmake --fresh -S "$root" -B "$build" \
    "-DCMAKE_PREFIX_PATH=$qt_root" \
    "-DNEUROREVISION_UPDATE_REPOSITORY=${NEUROREVISION_UPDATE_REPOSITORY:-}" \
    "-DCMAKE_OSX_ARCHITECTURES=$arch" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --config Release --parallel
built_app="$build/NeuroRevision.app"
if [[ ! -d "$built_app" ]]; then built_app="$build/Release/NeuroRevision.app"; fi
[[ -d "$built_app" ]] || die "NeuroRevision.app not found after build."
ditto "$built_app" "$app"
# macdeployqt may emit dependency errors even when it exits successfully.
deploy_log="$work/macdeployqt.log"
# CMake must see every plugin in the SDK while configuring and building.
# Only now hide the optional SQL drivers during macdeployqt. Keep the
# backup outside the staging directory and restore it even after failure.
(
    sql_dir="$qt_root/plugins/sqldrivers"
    [[ -f "$sql_dir/libqsqlite.dylib" ]] || die "SQLite driver missing from Qt SDK."
    backup="$(mktemp -d "${TMPDIR:-/tmp}/neurorevision-sql.XXXXXX")"
    restore_plugins() {
        local status=$?
        local failed=0
        local plugin
        trap - EXIT
        for plugin in "$backup"/*.dylib; do
            [[ -e "$plugin" || -L "$plugin" ]] || continue
            if ! mv "$plugin" "$sql_dir/"; then failed=1; fi
        done
        if [[ "$failed" -ne 0 ]]; then
            echo "Could not restore some SDK plugins. Backup preserved at $backup" >&2
            exit 1
        fi
        rmdir "$backup" || true
        exit "$status"
    }
    trap restore_plugins EXIT
    for plugin in "$sql_dir"/*.dylib; do
        [[ "${plugin##*/}" == libqsqlite.dylib ]] && continue
        echo "Excluding unused SQL plugin from deployment: ${plugin##*/}"
        mv "$plugin" "$backup/"
    done
    "$deploy" "$app" -verbose=1 2>&1 | tee "$deploy_log"
)
if grep -q 'ERROR:' "$deploy_log"; then
    die "macdeployqt reported unresolved dependencies; no DMG was created."
fi

# Verify the core frameworks and required plugins were copied.
for file in \
    Contents/MacOS/NeuroRevision \
    Contents/Frameworks/QtCore.framework/Versions/A/QtCore \
    Contents/Frameworks/QtGui.framework/Versions/A/QtGui \
    Contents/Frameworks/QtWidgets.framework/Versions/A/QtWidgets \
    Contents/Frameworks/QtSql.framework/Versions/A/QtSql \
    Contents/Frameworks/QtNetwork.framework/Versions/A/QtNetwork \
    Contents/PlugIns/platforms/libqcocoa.dylib \
    Contents/PlugIns/sqldrivers/libqsqlite.dylib \
    Contents/PlugIns/imageformats/libqjpeg.dylib; do
    [[ -f "$app/$file" ]] || die "Missing deployed file: $file"
    lipo "$app/$file" -verify_arch "$arch" || die "Wrong architecture: $file"
done
resources="$app/Contents/Resources"
mkdir -p "$resources"
cp "$root/packaging/THIRD_PARTY_NOTICES.txt" "$resources/"
if [[ -d "$qt_root/LICENSES" ]]; then ditto "$qt_root/LICENSES" "$resources/Qt-LICENSES"; fi

# Ad hoc signing ensures bundle integrity, NOT Developer ID/Gatekeeper approval.
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
if [[ "$skip_smoke" -eq 0 ]]; then
    echo "Checking the deployed app without development environment variables..."
    (
        cd "$stage"
        env -i HOME="$HOME" TMPDIR="${TMPDIR:-/tmp}" PATH=/usr/bin:/bin:/usr/sbin:/sbin \
            "$app/Contents/MacOS/NeuroRevision" --check-installation
    )
else
    echo "Warning: smoke test skipped. Test on a clean Mac before sharing." >&2
fi

ln -s /Applications "$stage/Applications"
name="NeuroRevision-$version-macos-$arch.dmg"
hdiutil create -volname NeuroRevision -srcfolder "$stage" -format UDZO -ov "$work/$name"
hdiutil verify "$work/$name"
mv -f "$work/$name" "$dist/$name"
(
    cd "$dist"
    shasum -a 256 "$name" > "$name.sha256"
)
echo "Standalone DMG: $dist/$name"

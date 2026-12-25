#!/bin/bash
# Runs outside the application bundle after user consent.
set -euo pipefail
pid="$1"
app="$2"
package="$3"
version="$4"
expected="$5"
work="$6"
parent="$(dirname "$app")"
mount="$work/mount"
swap=""
old=""
mounted=0
committed=0
moved_old=0
moved_new=0

# Only this temporary updater's log is touched; the user's app data is not.
exec >>"$work/update.log" 2>&1
cleanup() {
    local status=$?
    trap - EXIT
    set +e
    if [[ "$mounted" -eq 1 ]]; then /usr/bin/hdiutil detach "$mount" -quiet; fi
    if [[ "$committed" -eq 0 ]]; then
        if [[ "$moved_new" -eq 1 && -d "$app" && -n "$swap" ]]; then
            /bin/mv "$app" "$swap/Failed.app"
        fi
        if [[ "$moved_old" -eq 1 && -d "$old" && ! -e "$app" ]]; then
            /bin/mv "$old" "$app"
        fi
        if [[ -d "$app" ]]; then /usr/bin/open -n "$app" --args --skip-update --update-failed; fi
        # Preserve rollback backup if restoration failed.
        if [[ -n "$swap" && -d "$swap" && ! -d "$old" ]]; then /bin/rm -rf "$swap"; fi
        exit 1
    fi
    if [[ -n "$swap" && -d "$swap" ]]; then /bin/rm -rf "$swap"; fi
    if [[ "$mounted" -eq 0 ]]; then /bin/rm -rf "$work"; fi
    exit "$status"
}
trap cleanup EXIT

[[ "$app" == /*.app && -d "$app" && -w "$parent" && ! -L "$app" ]]
[[ "$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$app/Contents/Info.plist")" == local.neurorevision.app ]]
hash="$(/usr/bin/shasum -a 256 "$package")"
[[ "${hash%% *}" == "$expected" ]]

# Wait for the process to finish and release the SQLite connection.
for ((i=0; i<45; i++)); do
    if ! kill -0 "$pid" 2>/dev/null; then break; fi
    sleep 1
done
if kill -0 "$pid" 2>/dev/null; then echo "Application did not close."; exit 1; fi

mkdir "$mount"
/usr/bin/hdiutil attach "$package" -nobrowse -readonly -mountpoint "$mount" -quiet
mounted=1
incoming="$mount/NeuroRevision.app"
[[ -d "$incoming" && ! -L "$incoming" ]]
[[ "$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$incoming/Contents/Info.plist")" == local.neurorevision.app ]]
[[ "$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$incoming/Contents/Info.plist")" == "$version" ]]
/usr/bin/lipo "$incoming/Contents/MacOS/NeuroRevision" -verify_arch "$(uname -m)"
/usr/bin/codesign --verify --deep --strict "$incoming"

# Copy and verify before replacing anything; use a sibling directory so the
# final renames stay on the same filesystem. No sudo or security bypass.
swap="$(mktemp -d "$parent/.neurorevision-update.XXXXXX")"
old="$swap/Previous.app"
/usr/bin/ditto "$incoming" "$swap/New.app"
/usr/bin/codesign --verify --deep --strict "$swap/New.app"
/usr/bin/hdiutil detach "$mount" -quiet
mounted=0
/bin/mv "$app" "$old"
moved_old=1
/bin/mv "$swap/New.app" "$app"
moved_new=1
/usr/bin/open -n "$app" --args --skip-update
committed=1

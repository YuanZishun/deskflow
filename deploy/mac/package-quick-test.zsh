#!/bin/zsh
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

# Only stage an installed and signed test app. Never copy a previous TestProfile.
set -euo pipefail
umask 077
root="${0:A:h}"
if (( $# != 2 )); then
  echo "Usage: $0 /path/to/installed/Deskflow.app new-archive.zip" >&2
  exit 2
fi
app="${1:A}"
archive="${2:A}"
fail() { print -u2 -- "DeskLink: $*"; exit 1; }
[[ -x "$app/Contents/MacOS/Deskflow" && -x "$app/Contents/MacOS/deskflow-core" ]]
[[ -f "$app/Contents/Resources/qml/QtQuick/Controls/Basic/qmldir" ]]
[[ ! -e "$archive" ]] || { echo "Already exists: $archive" >&2; exit 1; }
private_files="$(find "$app" \( -iname '*.pem' -o -iname '*.key' -o -iname '*.p12' -o -iname paired.json \
  -o -iname trusted-servers -o -iname trusted-clients -o -iname TestProfile -o -iname quick.ini \) -print)"
[[ -z "$private_files" ]] || fail "Refusing to package profile or certificate files: $private_files"
/usr/bin/codesign --verify --deep --strict "$app"
stage="$(mktemp -d "${TMPDIR:-/private/tmp}/deskflow-check.XXXXXXXX")"
package="$stage/DeskLink"
mkdir -p "$package"
/usr/bin/ditto "$app" "$package/DeskLink.app"
if [[ -z "${DESKLINK_RELEASE_VERSION:-}" ]]; then
  # Keep the test fixtures out of the installer distributed to users.
  mkdir -p "$package/投送样本/子目录" "$package/投送样本/空文件夹"
  cp "$root/../../docs/dev/QtQuick-Two-Macs.md" "$package/双机验收.md"
  printf 'DeskLink · A → B\n中文路径 · 12345\n' > "$package/投送样本/子目录/校验.txt"
  for i in {1..320}; do
    printf '%03d  DeskLink  ·  翻页与定向按键测试  ·  ABC 123\n' "$i"
  done > "$package/投送样本/翻页测试.txt"
  : > "$package/投送样本/空文件.txt"
fi
# Preserve the bundle's signed files, but keep resource-fork sidecars and
# build-host attributes out of the public ZIP and its executable directory.
/usr/bin/ditto -c -k --norsrc --noextattr --noacl --keepParent "$package" "$stage/package.zip"
/usr/bin/ditto -x -k "$stage/package.zip" "$stage/check"
unpacked="$stage/check/DeskLink"
contents="$unpacked/DeskLink.app/Contents"
/usr/bin/codesign --verify --deep --strict "$unpacked/DeskLink.app"
[[ -x "$contents/MacOS/Deskflow" && ! -e "$unpacked/TestProfile" ]]
plist="$contents/Info.plist"
check_plist() {
  [[ "$(/usr/bin/plutil -extract "$1" raw -o - "$plist")" == "$2" ]] || fail "Unexpected bundle property: $1"
}
check_plist CFBundleName DeskLink
check_plist CFBundleDisplayName DeskLink
check_plist CFBundleIdentifier org.deskflow.quick
check_plist CFBundleExecutable Deskflow
check_plist CFBundleIconFile DeskLink.icns
if [[ -n "${DESKLINK_RELEASE_VERSION:-}" ]]; then
  check_plist CFBundleShortVersionString "$DESKLINK_RELEASE_VERSION"
  check_plist CFBundleVersion "$DESKLINK_RELEASE_VERSION"
  check_plist CFBundleLongVersionString "$DESKLINK_RELEASE_VERSION"
fi
check_plist NSBonjourServices.0 _deskflow-q._tcp
[[ -n "$(/usr/bin/plutil -extract NSLocalNetworkUsageDescription raw -o - "$plist")" ]] || fail "Missing network usage description."
/usr/bin/cmp "$root/../../src/apps/res/DeskLink.icns" "$contents/Resources/DeskLink.icns"
if [[ -z "${DESKLINK_RELEASE_VERSION:-}" ]]; then
  /usr/bin/cmp "$root/../../docs/dev/QtQuick-Two-Macs.md" "$unpacked/双机验收.md"
  /usr/bin/diff -r "$package/投送样本" "$unpacked/投送样本"
else
  [[ ! -e "$unpacked/双机验收.md" && ! -e "$unpacked/投送样本" ]] || fail "Unexpected QA fixtures."
fi
if [[ "${DESKFLOW_QUICK_SMOKE_TEST:-0}" == 1 ]]; then
  for file in Resources/{LICENSE,LICENSE_EXCEPTION,LICENSE_MBEDTLS,qt.conf} \
      PlugIns/{platforms/libqcocoa,imageformats/libqsvg}.dylib \
      Resources/qml/{QtQml/Models,QtQuick,QtQuick/Controls/Basic,QtQuick/Dialogs,QtQuick/Layouts}/qmldir \
      Resources/translations/{qt,deskflow}_{en,zh_CN,ja,ko,ru,es,it}.qm; do
    [[ -s "$contents/$file" ]] || fail "Missing package resource: $file"
  done
  for exe in "$contents"/MacOS/{Deskflow,deskflow-core}; do
    /usr/bin/codesign --verify --strict "$exe"
    [[ "$(/usr/bin/lipo -archs "$exe")" == arm64 ]] || fail "Expected an arm64 executable: $exe"
    minos="$(/usr/bin/otool -l "$exe" | awk '$1 == "minos" { print $2 }')"
    [[ "$minos" == 15.0 ]] || fail "Unexpected deployment target $minos: $exe"
  done
  # Reject dependencies on developer SDKs or optional external database drivers.
  /usr/bin/otool -arch arm64 -L "$contents"/{MacOS/*,Frameworks/*.framework/Versions/A/*,PlugIns/**/*.dylib}(.) \
    > "$stage/dependencies.txt"
  awk '/^[[:space:]]/ && $1 !~ /^(\/System\/|\/usr\/lib\/|@loader_path\/|@executable_path\/|@rpath\/)/ {
    print "External library:", $1; bad = 1
  } END { exit bad }' "$stage/dependencies.txt" || fail "Bundle depends on external libraries."
  # Launch the installed executables with no SDK plugin, import or library paths.
  # The GUI probe loads the nine pages without a visible window or a keyboard service.
  export XDG_CONFIG_HOME="$stage/profile/config" XDG_STATE_HOME="$stage/profile/state" XDG_CACHE_HOME="$stage/profile/cache"
  mkdir -p "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME"
  export PATH=/usr/bin:/bin:/usr/sbin:/sbin QT_QPA_PLATFORM=cocoa QT_QUICK_BACKEND=software
  unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH
  "$contents/MacOS/Deskflow" --version | tee "$stage/gui-version.txt"
  "$contents/MacOS/deskflow-core" --version | tee "$stage/core-version.txt"
  if [[ -n "${DESKLINK_RELEASE_VERSION:-}" ]]; then
    grep -Fxq "DeskLink: $DESKLINK_RELEASE_VERSION" "$stage/gui-version.txt" || fail "Wrong DeskLink version."
    grep -Fq "deskflow-core v$DESKLINK_RELEASE_VERSION, protocol v" "$stage/core-version.txt" || fail "Wrong core version."
  fi
  "$contents/MacOS/Deskflow" --help > "$stage/help.txt"
  grep -Fq -- '--widgets' "$stage/help.txt" || fail "Missing classic interface option."
  grep -Fq 'default: Qt Quick' "$stage/help.txt" || fail "Unexpected default interface."
  "$contents/MacOS/Deskflow" --quick-smoke-test 2>&1 | tee "$stage/smoke.log"
  grep -Fq 'Deskflow Quick ready' "$stage/smoke.log" || fail "Missing QA smoke test marker."
fi
# Publish only after the archived copy passes the checks.
/bin/mv "$stage/package.zip" "$archive"
/usr/bin/shasum -a 256 "$archive"
echo "Checked copy: $unpacked"

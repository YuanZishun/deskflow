#!/bin/zsh
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
#
# Apple Silicon DMG build. Use an arm64 macOS 15+ host with Xcode / CLT,
# CMake 3.24+ (tested 3.31), Ninja, OpenSSL 3 static libraries and a Qt
# desktop SDK (tested 6.10.3, qtbase, qtdeclarative, qtshadertools, qtsvg,
# qttools and qttranslations). QT_ROOT_DIR must contain bin/macdeployqt.
#
# python3 -m pip install --require-hashes -r deploy/mac/requirements-dmg.txt
# QT_ROOT_DIR="$HOME/Qt/6.10.3/macos" OPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" \
#   zsh deploy/mac/build-quick-test.zsh dist
#
# Offline: set FETCHCONTENT_SOURCE_DIR_MBEDTLS to the extracted, verified
# 3.6.8 release tree. Otherwise Pairing.cmake fetches the pinned archive.
# DESKFLOW_QUICK_BUILD may name a dedicated build directory on the system disk.

set -euo pipefail
umask 077

fail() { print -u2 -- "DeskLink: $*"; exit 1; }
(( $# <= 1 )) || fail "Usage: $0 [output-directory]"
[[ "$(uname -sm)" == 'Darwin arm64' ]] || fail "Use native Apple Silicon macOS."
root="${0:A:h:h:h}"
qt="${QT_ROOT_DIR:-${QTDIR:-}}"
[[ -n "$qt" ]] || fail "Set QT_ROOT_DIR to the Qt macOS SDK prefix."
qt="${qt:A}"
ssl="${OPENSSL_ROOT_DIR:-/opt/homebrew/opt/openssl@3}"
out="${1:-$root/dist}"
out="${out:A}"
for tool in cmake ctest ninja swift hdiutil python3; do
  command -v "$tool" >/dev/null || fail "Missing $tool in PATH."
done
python3 -B -m dmgbuild --version || fail "Install deploy/mac/requirements-dmg.txt in your Python 3.11+ build environment."
for tool in lrelease qmllint macdeployqt; do
  [[ -x "$qt/bin/$tool" ]] || fail "Missing $qt/bin/$tool."
done
[[ -f "$qt/lib/cmake/Qt6/Qt6Config.cmake" && -x "$qt/libexec/qmlimportscanner" ]] || fail "Incomplete Qt SDK."
for file in include/openssl/ssl.h lib/libssl.a lib/libcrypto.a; do
  [[ -f "$ssl/$file" ]] || fail "Missing $ssl/$file. Set OPENSSL_ROOT_DIR to OpenSSL 3."
done

build="${DESKFLOW_QUICK_BUILD:-$(mktemp -d "${RUNNER_TEMP:-/private/tmp}/deskflow-quick-build.XXXXXXXX")}"
build="${build:A}"
[[ "$build" != /Volumes/* && "$build" != "$root" ]] || fail "Use an out-of-source build on the system disk."
mkdir -p "$build" "$out"
run="$(mktemp -d "$build/qa.XXXXXXXX")"
base=DeskLink-macOS-arm64
if [[ -e "$out/$base.dmg" || -e "$out/$base.dmg.sha256" || -e "$out/tests.log" ]]; then
  out="$(mktemp -d "$out/run.XXXXXXXX")"
fi
print -- "Build: $build"
print -- "Output: $out"

export PATH="$qt/bin:$PATH"
export CFFIXED_USER_HOME="$run/home"
export XDG_CONFIG_HOME="$run/config" XDG_STATE_HOME="$run/state" XDG_CACHE_HOME="$run/cache"
mkdir -p "$CFFIXED_USER_HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME"
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
unset DESKFLOW_TEST_NATIVE_KEYS DESKFLOW_TEST_IMAGES QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
unset QML_IMPORT_PATH QML2_IMPORT_PATH DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH

# macdeployqt follows Qt's plugin directory. SDK 6.10.3 can contain a
# Mimer SQL driver requiring /usr/local/lib/libmimerapi.dylib. Use a private
# plugin directory containing only SQLite among SQL drivers, never move SDK files.
deploy="$run/deploy"
mkdir -p "$deploy/bin" "$deploy/plugins/sqldrivers"
cp "$qt/bin/macdeployqt" "$deploy/bin/"
ln -s "$qt/lib" "$deploy/lib"
/usr/bin/rsync -a --exclude=/sqldrivers/ "$qt/plugins/" "$deploy/plugins/"
cp "$qt/plugins/sqldrivers/libqsqlite.dylib" "$deploy/plugins/sqldrivers/"
printf '[Paths]\nPrefix = %s\nPlugins = %s\n' "$qt" "$deploy/plugins" > "$deploy/bin/qt.conf"

opts=()
if [[ -n "${FETCHCONTENT_SOURCE_DIR_MBEDTLS:-}" ]]; then
  [[ -f "$FETCHCONTENT_SOURCE_DIR_MBEDTLS/CMakeLists.txt" ]] || fail "Missing Mbed TLS source tree."
  opts+=("-DFETCHCONTENT_SOURCE_DIR_MBEDTLS=${FETCHCONTENT_SOURCE_DIR_MBEDTLS:A}")
fi
cmake -G Ninja -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DBUILD_QUICK_UI=ON -DBUILD_OSX_BUNDLE=ON -DBUILD_INSTALLER=ON \
  -DDESKLINK_RELEASE_VERSION:STRING="${DESKLINK_RELEASE_VERSION:-}" \
  -DBUILD_TESTS=ON -DSKIP_BUILD_TESTS=ON -DAPPLE_CODESIGN_DEV= \
  -DCMAKE_PREFIX_PATH="$qt" -DOPENSSL_ROOT_DIR="$ssl" \
  -DDEPLOYQT:FILEPATH="$deploy/bin/macdeployqt" "${opts[@]}"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-6}" \
  --target Deskflow deskflow-core src/unittests/all

# The default app_translations target invokes lupdate on tracked TS files.
# Only compile the existing catalogs for this package and I18N tests.
translations="$build/bin/Deskflow.app/Contents/Resources/translations"
mkdir -p "$translations" "$build/translations"
for lang in en zh_CN ja ko ru es it; do
  qm="deskflow_$lang.qm"
  "$qt/bin/lrelease" -silent "$root/translations/deskflow_$lang.ts" -qm "$build/translations/$qm"
  cp "$build/translations/$qm" "$translations/"
  cp "$qt/translations/qtbase_$lang.qm" "$translations/qt_$lang.qm"
done

"$qt/bin/qmllint" "$root"/src/lib/gui/quick/qml/*.qml
ctest --test-dir "$build/src/unittests" --no-tests=error --output-on-failure --timeout 90 -j 1 \
  --output-log "$out/tests.log"
cmake --install "$build" --prefix "$run/install" 2>&1 | tee "$run/install.log"
if grep -q '^ERROR:' "$run/install.log"; then
  fail "macdeployqt reported errors. See $run/install.log."
fi

export TMPDIR="$run/"
# Deskflow is the CMake target and internal executable. Only the shipped
# application directory is renamed, after macdeployqt has finished signing.
DESKFLOW_QUICK_SMOKE_TEST=1 /bin/zsh "$root/deploy/mac/package-quick-test.zsh" \
  "$run/install/Deskflow.app" "$out/$base.dmg"
(
  cd "$out"
  /usr/bin/shasum -a 256 "$base.dmg" > "$base.dmg.sha256"
  /usr/bin/shasum -a 256 -c "$base.dmg.sha256"
)
python3 -B "$root/deploy/quick/release.py" "$out" --platform macos --check
print -- "Verified DeskLink installer: $out/$base.dmg"

#!/usr/bin/env bash
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

# Host: bash deploy/linux/build-quick-rpm.sh container 44 amd64
# This builds once on Fedora 44 and tests the identical RPM on 44 and 45.
# Fedora: sudo bash deploy/linux/build-quick-rpm.sh deps
#         bash deploy/linux/build-quick-rpm.sh all
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd -P)
root=$(cd "$here/../.." && pwd -P)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/df-rpm.XXXXXXXX")
builder= smoker=
engine=${CONTAINER_ENGINE:-docker}
cleanup() {
  if [[ -n $builder ]]; then "$engine" rm -f "$builder" >/dev/null || true; fi
  if [[ -n $smoker ]]; then "$engine" rm -f "$smoker" >/dev/null || true; fi
  rm -rf -- "$tmp"
}
trap cleanup EXIT

die() { echo "$*" >&2; exit 1; }

target() {
  release=$1
  case $release in 43|44|45) ;; *) die "Expected Fedora 43, 44 or 45" ;; esac
  case $2 in
    amd64|x86_64) arch=x86_64; platform=amd64 ;;
    arm64|aarch64) arch=aarch64; platform=arm64 ;;
    *) die "Expected amd64 or arm64" ;;
  esac
  tag="fedora-$release-$arch"
  out="$root/dist/$tag"
  build="$root/build/$tag"
}

# Copy only tracked build inputs, including local changes. Do not mount the
# checkout or include .git, profiles, SDKs or packages from previous runs.
snapshot() {
  git -C "$root" ls-files --cached -z -- CMakeLists.txt LICENSE LICENSES cmake docs deploy src translations > "$tmp/files"
  COPYFILE_DISABLE=1 tar -C "$root" -cf "$tmp/source.tar" --no-recursion --null -T "$tmp/files"
}

fedora() {
  [[ $(uname -s) == Linux && -e /etc/fedora-release ]] || die "Use the container command outside Fedora"
  grep -Eq '^ID="?fedora"?$' /etc/os-release || die "Expected Fedora in /etc/os-release"
  target "$(sed -n 's/^VERSION_ID="*\([0-9]*\)"*$/\1/p' /etc/os-release)" "$(uname -m)"
  if [[ -n ${DESKLINK_EXPECT_TARGET:-} && $tag != "$DESKLINK_EXPECT_TARGET" ]]; then
    die "Wrong container: expected $DESKLINK_EXPECT_TARGET, found $tag"
  fi
}

sha256() {
  if command -v sha256sum >/dev/null; then
    sha256sum "$1" | awk '{print $1}'
  else
    shasum -a 256 "$1" | awk '{print $1}'
  fi
}

dnf_install() {
  (( EUID == 0 )) || die "Run this command as root inside Fedora"
  dnf -y --repo=fedora --repo=updates --setopt=install_weak_deps=False install "$@"
}

deps() {
  dnf_install cmake ninja-build make gcc-c++ rpm-build redhat-rpm-config pkgconf-pkg-config \
    openssl-devel avahi-compat-libdns_sd-devel libXtst-devel libxkbfile-devel libXinerama-devel libXrandr-devel \
    libX11-devel libXext-devel libXi-devel libSM-devel libICE-devel \
    libxkbcommon-x11-devel libxkbcommon-devel 'pkgconfig(xkbregistry)' libei-devel libportal-devel \
    qt6-qtbase-devel qt6-qttools-devel qt6-linguist qt6-qtdeclarative-devel qt6-qtsvg-devel \
    desktop-file-utils google-noto-sans-cjk-vf-fonts python3 tar bzip2 ca-certificates
}

isolate() {
  export HOME="$tmp/home" TMPDIR="$tmp"
  export XDG_CONFIG_HOME="$HOME/config" XDG_CACHE_HOME="$HOME/cache" XDG_STATE_HOME="$HOME/state"
  export XDG_DATA_HOME="$HOME/data" XDG_RUNTIME_DIR="$HOME/runtime"
  mkdir -p -m 700 "$HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME" "$XDG_RUNTIME_DIR"
  unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS QT_PLUGIN_PATH QML2_IMPORT_PATH QML_IMPORT_PATH
  export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
}

compile() {
  local source="$root" archive=${DESKFLOW_MBEDTLS_ARCHIVE:-} digest
  local -a extra=()
  mkdir -p "$build"
  if [[ -e "$root/.git" ]]; then
    # lupdate writes translation sources. Keep the native checkout unchanged.
    snapshot
    source="$build/source"
    mkdir -p "$source"
    tar -xf "$tmp/source.tar" -C "$source"
  fi
  if [[ -n $archive ]]; then
    digest=$(sed -n 's/.*URL_HASH SHA256=\([0-9a-f]*\).*/\1/p' "$source/src/lib/gui/quick/Pairing.cmake")
    [[ ${#digest} == 64 && -f $archive ]] || die "Cannot verify Mbed TLS source archive"
    printf '%s  %s\n' "$digest" "$archive" | sha256sum -c -
    mkdir -p "$build/mbedtls-$digest"
    tar -xjf "$archive" --strip-components=1 -C "$build/mbedtls-$digest"
    extra+=("-DFETCHCONTENT_SOURCE_DIR_MBEDTLS=$build/mbedtls-$digest")
  fi
  desktop-file-validate "$source/deploy/linux/org.deskflow.quick.desktop"
  cmake -S "$source" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_INSTALLER=ON -DBUILD_TESTS=ON -DSKIP_BUILD_TESTS=ON \
    -DBUILD_QUICK_UI=ON -DDESKFLOW_QUICK_RPM=ON -DCMAKE_INSTALL_PREFIX=/usr \
    -DDESKLINK_RELEASE_VERSION:STRING="${DESKLINK_RELEASE_VERSION:-}" \
    -DDESKFLOW_RPM_RELEASE="${DESKFLOW_RPM_RELEASE:-1}" \
    -DCMAKE_INSTALL_BINDIR=libexec/deskflow-quick -DCMAKE_INSTALL_DATADIR=share/deskflow-quick \
    -DCMAKE_INSTALL_MANDIR=share/deskflow-quick/man -DCMAKE_INSTALL_DOCDIR=share/doc/deskflow-quick \
    -DHELP2MAN=OFF "${extra[@]}"
  cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
}

test_build() {
  ctest --test-dir "$build/src/unittests" --output-on-failure --no-tests=error --timeout 120
}

package() {
  mkdir -p "$out"
  cpack -G RPM --config "$build/CPackConfig.cmake" -B "$tmp/package"
  local rpms=("$tmp/package"/deskflow-quick-*.rpm)
  [[ ${#rpms[@]} == 1 && -f ${rpms[0]} ]] || die "Expected one Quick RPM"
  local rpm=${rpms[0]} name=${rpms[0]##*/}
  [[ $(rpm -qp --qf '%{NAME}:%{ARCH}' "$rpm") == "deskflow-quick:$arch" ]] || die "Unexpected package or architecture"
  if [[ -n ${DESKLINK_RELEASE_VERSION:-} ]]; then
    [[ $(rpm -qp --qf '%{VERSION}-%{RELEASE}' "$rpm") == "$DESKLINK_RELEASE_VERSION.0-${DESKFLOW_RPM_RELEASE:-1}.fc$release" ]] \
      || die "Unexpected RPM version or release"
  fi
  rpm -qpl "$rpm" > "$tmp/contents"
  for path in /usr/bin/deskflow-quick /usr/libexec/deskflow-quick/{deskflow,deskflow-core} \
    /usr/share/applications/org.deskflow.quick.desktop /usr/share/icons/hicolor/scalable/apps/org.deskflow.quick.svg; do
    grep -Fxq "$path" "$tmp/contents" || die "Missing $path"
  done
  if grep -Eq '^/usr/bin/deskflow(-core)?$|^/usr/(include|share/deskflow/)|/org\.deskflow\.deskflow\.|\.(pem|a|conf)$|/paired\.json$' "$tmp/contents"; then
    die "Conflicting files, private data or build dependencies in package"
  fi
  install -m 644 "$rpm" "$out/$name"
  (cd "$out" && sha256sum "$name" > "$name.sha256" && sha256sum -c "$name.sha256")
  echo "$out/$name"
}

smoke() {
  local rpm=$1 digest version package_id installed libs
  [[ -f $rpm && $(rpm -qp --qf '%{NAME}:%{ARCH}' "$rpm") == "deskflow-quick:$arch" ]] || die "Unexpected RPM"
  digest=$(sha256 "$rpm")
  version=$(rpm -qp --qf '%{VERSION}' "$rpm")
  package_id=$(rpm -qp --qf '%{NAME}-%{VERSION}-%{RELEASE}.%{ARCH}' "$rpm")
  if [[ -n ${DESKLINK_EXPECT_TARGET:-} ]]; then
    [[ $digest == "${DESKLINK_SMOKE_DIGEST:?Missing builder checksum}" ]] || die "Checksum mismatch on $tag"
    [[ $package_id == "deskflow-quick-$version-${DESKFLOW_RPM_RELEASE:-1}.fc44.$arch" ]] || die "Unexpected build for $tag"
    if rpm -q deskflow-quick >/dev/null 2>&1; then
      die "Smoke container already has deskflow-quick installed"
    fi
  fi
  [[ -z ${DESKLINK_RELEASE_VERSION:-} || $version == "$DESKLINK_RELEASE_VERSION.0" ]] || die "Unexpected RPM version"
  dnf_install "$(realpath "$rpm")"
  installed=$(rpm -q --qf '%{NAME}-%{VERSION}-%{RELEASE}.%{ARCH}' deskflow-quick)
  [[ $installed == "$package_id" ]] || die "Installed a different package on $tag"
  isolate
  grep -Fxq 'Exec=/usr/bin/deskflow-quick' /usr/share/applications/org.deskflow.quick.desktop
  grep -Fxq 'Name=DeskLink' /usr/share/applications/org.deskflow.quick.desktop
  grep -Fxq 'Icon=org.deskflow.quick' /usr/share/applications/org.deskflow.quick.desktop
  [[ -s /usr/share/icons/hicolor/scalable/apps/org.deskflow.quick.svg ]]
  [[ -d /usr/libexec/deskflow-quick/translations ]]
  /usr/libexec/deskflow-quick/deskflow-core --version | tee "$tmp/core-version.txt"
  /usr/bin/deskflow-quick --version | tee "$tmp/gui-version.txt"
  /usr/bin/deskflow-quick --widgets --version | tee "$tmp/widgets-version.txt"
  local display=${version%.0}
  grep -Fxq "DeskLink: $display" "$tmp/gui-version.txt" || die "Wrong DeskLink version"
  grep -Fxq "Deskflow: $display" "$tmp/widgets-version.txt" || die "Wrong classic version"
  grep -Fq "deskflow-core v$display, protocol v" "$tmp/core-version.txt" || die "Wrong core version"
  timeout 30s /usr/bin/deskflow-quick --quick-smoke-test | tee "$tmp/quick-smoke.txt"
  grep -Fxq 'Deskflow Quick ready' "$tmp/quick-smoke.txt" || die "QML smoke check incomplete"
  # Ask RPM for the actual providers, including any compatibility runtime
  # selected by dnf for the Fedora 44 executable on Fedora 45.
  libs=$(rpm -q --whatprovides qt6-qtbase-gui qt6-qtdeclarative qt6-qtsvg qt6-qtwayland avahi \
    'libdns_sd.so.1()(64bit)' 'libssl.so.3()(64bit)' 'libcrypto.so.3()(64bit)' | sort -u | paste -sd ' ' -)
  echo "DeskLink smoke PASS $tag sha256=$digest"
  echo "Installed on $tag: $installed $libs"
}

smoke_container() {
  local distro=$1 image=$2 name=$3 digest=$4
  local expected="fedora-$distro-$arch"
  smoker=$("$engine" create --platform "linux/$platform" \
    -e "DESKLINK_EXPECT_TARGET=$expected" -e "DESKLINK_SMOKE_DIGEST=$digest" \
    -e "DESKLINK_RELEASE_VERSION=${DESKLINK_RELEASE_VERSION:-}" -e "DESKFLOW_RPM_RELEASE=${DESKFLOW_RPM_RELEASE:-1}" \
    "$image" bash /tmp/build-quick-rpm.sh smoke "/tmp/$name")
  "$engine" cp "$here/build-quick-rpm.sh" "$smoker:/tmp/build-quick-rpm.sh"
  "$engine" cp "$tmp/result/$name" "$smoker:/tmp/$name"
  "$engine" start -a "$smoker" | tee "$tmp/$expected.log"
  [[ $("$engine" inspect --format '{{.State.ExitCode}}' "$smoker") == 0 ]] || die "Clean installation failed on $expected"
  grep -Fxq "DeskLink smoke PASS $expected sha256=$digest" "$tmp/$expected.log" || die "Missing proof for $expected"
  "$engine" rm -f "$smoker" >/dev/null
  smoker=
}

container_run() {
  target "$1" "$2"
  [[ $release == 44 ]] || die "Build the shared Fedora 44/45 RPM with container 44 $arch"
  # Legacy FEDORA_IMAGE is the build image only. Never reuse it for the 45 check.
  local image44=${FEDORA_IMAGE_44:-${FEDORA_IMAGE:-registry.fedoraproject.org/fedora:44}}
  local image45=${FEDORA_IMAGE_45:-registry.fedoraproject.org/fedora:45}
  [[ $image44 != "$image45" ]] || die "Fedora 44 and 45 require distinct images"
  if ! command -v "$engine" >/dev/null; then engine=podman; fi
  command -v "$engine" >/dev/null || die "Install Docker or Podman"
  snapshot
  builder=$("$engine" create --platform "linux/$platform" -e "DESKLINK_EXPECT_TARGET=$tag" \
    -e "DESKLINK_RELEASE_VERSION=${DESKLINK_RELEASE_VERSION:-}" -e "CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-4}" \
    -e "DESKFLOW_RPM_RELEASE=${DESKFLOW_RPM_RELEASE:-1}" \
    "$image44" bash -euc '
      dnf -y --repo=fedora --repo=updates --setopt=install_weak_deps=False install tar
      mkdir /work && cd /work
      tar -xf /tmp/source.tar
      if [[ -f /tmp/mbedtls.tar.bz2 ]]; then export DESKFLOW_MBEDTLS_ARCHIVE=/tmp/mbedtls.tar.bz2; fi
      bash deploy/linux/build-quick-rpm.sh deps
      bash deploy/linux/build-quick-rpm.sh all
    ')
  "$engine" cp "$tmp/source.tar" "$builder:/tmp/source.tar"
  if [[ -n ${DESKFLOW_MBEDTLS_ARCHIVE:-} ]]; then
    "$engine" cp "$DESKFLOW_MBEDTLS_ARCHIVE" "$builder:/tmp/mbedtls.tar.bz2"
  fi
  "$engine" start -a "$builder"
  [[ $("$engine" inspect --format '{{.State.ExitCode}}' "$builder") == 0 ]] || die "Fedora build failed"
  mkdir "$tmp/result"
  "$engine" cp "$builder:/work/dist/$tag/." "$tmp/result/"
  local rpms=("$tmp/result"/deskflow-quick-*.rpm)
  [[ ${#rpms[@]} == 1 && -f ${rpms[0]} ]] || die "Expected one Quick RPM"
  local name=${rpms[0]##*/} digest
  [[ $name == deskflow-quick-*.fc44."$arch".rpm ]] || die "Unexpected Fedora 44 package name"
  digest=$(sha256 "$tmp/result/$name")
  [[ $digest =~ ^[0-9a-f]{64}$ && $(cat "$tmp/result/$name.sha256") == "$digest  $name" ]] || die "Bad builder checksum"
  smoke_container 44 "$image44" "$name" "$digest"
  smoke_container 45 "$image45" "$name" "$digest"
  mkdir -p "$out"
  install -m 644 "$tmp/result/$name" "$tmp/result/$name.sha256" "$out/"
  # Optional QA helper, deliberately separate from the application RPM. Do
  # not package a build tree, test profile, log, key or certificate.
  if [[ ${DESKFLOW_PAIRING_TEST_ARTIFACT:-0} == 1 ]]; then
    local helper
    for helper in QuickSessionTests DiscoveryTests; do
      "$engine" cp "$builder:/work/build/$tag/src/unittests/gui/$helper" "$tmp/result/$helper"
    done
    tar -C "$tmp/result" -czf "$out/quick-pairing-check-$tag.tar.gz" QuickSessionTests DiscoveryTests
  fi
  echo "$out/$name"
}

case "${1:-}" in
  container) container_run "${2:-44}" "${3:-amd64}" ;;
  deps) fedora; deps ;;
  build) fedora; isolate; compile ;;
  test) fedora; isolate; test_build ;;
  package) fedora; isolate; package ;;
  all) fedora; isolate; compile; test_build; package ;;
  smoke) fedora; smoke "${2:?Supply the path to a Quick RPM}" ;;
  *) echo "Usage: $0 container [44] [amd64|arm64] | deps | build | test | package | all | smoke RPM" >&2; exit 2 ;;
esac

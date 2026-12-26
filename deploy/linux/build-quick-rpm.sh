#!/usr/bin/env bash
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

# Host: bash deploy/linux/build-quick-rpm.sh container 45 amd64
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
  target "$(sed -n 's/^VERSION_ID="*\([0-9]*\)"*$/\1/p' /etc/os-release)" "$(uname -m)"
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
  local rpm=$1
  [[ -f $rpm && $(rpm -qp --qf '%{NAME}:%{ARCH}' "$rpm") == "deskflow-quick:$arch" ]] || die "Unexpected RPM"
  dnf_install "$(realpath "$rpm")"
  isolate
  grep -Fxq 'Exec=/usr/bin/deskflow-quick' /usr/share/applications/org.deskflow.quick.desktop
  grep -Fxq 'Name=DeskLink' /usr/share/applications/org.deskflow.quick.desktop
  grep -Fxq 'Icon=org.deskflow.quick' /usr/share/applications/org.deskflow.quick.desktop
  [[ -s /usr/share/icons/hicolor/scalable/apps/org.deskflow.quick.svg ]]
  [[ -d /usr/libexec/deskflow-quick/translations ]]
  /usr/libexec/deskflow-quick/deskflow-core --version | tee "$tmp/core-version.txt"
  /usr/bin/deskflow-quick --version | tee "$tmp/gui-version.txt"
  /usr/bin/deskflow-quick --widgets --version
  if [[ -n ${DESKLINK_RELEASE_VERSION:-} ]]; then
    grep -Fxq "DeskLink: $DESKLINK_RELEASE_VERSION" "$tmp/gui-version.txt" || die "Wrong DeskLink version"
    grep -Fq "deskflow-core v$DESKLINK_RELEASE_VERSION, protocol v" "$tmp/core-version.txt" || die "Wrong core version"
  fi
  timeout 30s /usr/bin/deskflow-quick --quick-smoke-test
  echo "Installed DeskLink RPM verified in $tag"
}

container_run() {
  target "$1" "$2"
  local image=${FEDORA_IMAGE:-registry.fedoraproject.org/fedora:$release}
  local -a run=(create --platform "linux/$platform" -e "DESKLINK_RELEASE_VERSION=${DESKLINK_RELEASE_VERSION:-}")
  if ! command -v "$engine" >/dev/null; then engine=podman; fi
  command -v "$engine" >/dev/null || die "Install Docker or Podman"
  snapshot
  builder=$("$engine" "${run[@]}" -e "CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-4}" \
    -e "DESKFLOW_RPM_RELEASE=${DESKFLOW_RPM_RELEASE:-1}" \
    "$image" bash -euc '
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
  local name=${rpms[0]##*/}
  smoker=$("$engine" "${run[@]}" "$image" bash -euc '
    cd /tmp
    sha256sum -c deskflow-quick-*.rpm.sha256
    bash /tmp/build-quick-rpm.sh smoke /tmp/deskflow-quick-*.rpm
  ')
  "$engine" cp "$here/build-quick-rpm.sh" "$smoker:/tmp/build-quick-rpm.sh"
  "$engine" cp "$tmp/result/$name" "$smoker:/tmp/$name"
  "$engine" cp "$tmp/result/$name.sha256" "$smoker:/tmp/$name.sha256"
  "$engine" start -a "$smoker"
  [[ $("$engine" inspect --format '{{.State.ExitCode}}' "$smoker") == 0 ]] || die "Clean installation failed"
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
  container) container_run "${2:-45}" "${3:-amd64}" ;;
  deps) fedora; deps ;;
  build) fedora; isolate; compile ;;
  test) fedora; isolate; test_build ;;
  package) fedora; isolate; package ;;
  all) fedora; isolate; compile; test_build; package ;;
  smoke) fedora; smoke "${2:?Supply the path to a Quick RPM}" ;;
  *) echo "Usage: $0 container [45|44|43] [amd64|arm64] | deps | build | test | package | all | smoke RPM" >&2; exit 2 ;;
esac

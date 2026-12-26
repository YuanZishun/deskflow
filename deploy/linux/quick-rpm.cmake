# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

if(NOT BUILD_QUICK_UI OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "DESKFLOW_QUICK_RPM requires Linux and BUILD_QUICK_UI=ON")
endif()

# Require private paths even if the caller configures the build by hand.
if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr" OR
   NOT CMAKE_INSTALL_BINDIR STREQUAL "libexec/deskflow-quick" OR
   NOT CMAKE_INSTALL_DATADIR STREQUAL "share/deskflow-quick" OR
   NOT CMAKE_INSTALL_MANDIR STREQUAL "share/deskflow-quick/man" OR
   NOT CMAKE_INSTALL_DOCDIR STREQUAL "share/doc/deskflow-quick")
  message(FATAL_ERROR "Use deploy/linux/build-quick-rpm.sh for a conflict-free installation layout")
endif()

cmake_host_system_information(RESULT fedora_id QUERY DISTRIB_ID)
cmake_host_system_information(RESULT fedora_version QUERY DISTRIB_VERSION_ID)
if(NOT fedora_id STREQUAL "fedora" OR NOT fedora_version MATCHES "^(43|44|45)$")
  message(FATAL_ERROR "The Quick RPM must be built inside the target Fedora release")
endif()

install(PROGRAMS "${MY_DIR}/deskflow-quick" DESTINATION bin)
install(FILES "${MY_DIR}/org.deskflow.quick.desktop" DESTINATION share/applications)
install(FILES "${CMAKE_SOURCE_DIR}/src/apps/res/DeskLink.svg"
        DESTINATION share/icons/hicolor/scalable/apps RENAME org.deskflow.quick.svg)
install(CODE [[
  file(CREATE_LINK "../../share/deskflow-quick/deskflow/translations"
       "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/libexec/deskflow-quick/translations" SYMBOLIC)
]])

set(CPACK_GENERATOR RPM)
set(CPACK_PACKAGE_NAME "deskflow-quick")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_RPM_PACKAGE_NAME "${CPACK_PACKAGE_NAME}")
set(CPACK_RPM_FILE_NAME "RPM-DEFAULT")
set(CPACK_RPM_PACKAGE_LICENSE "GPL-2.0-only WITH LicenseRef-OpenSSL-Exception AND (Apache-2.0 OR GPL-2.0-or-later)")
set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
set(CPACK_RPM_PACKAGE_SUMMARY "DeskLink, an unofficial Deskflow interface with an isolated profile and classic UI fallback")
# The source snapshot does not include .git. Give each Actions build a newer
# release even when the upstream project version has not changed.
set(DESKFLOW_RPM_RELEASE "1" CACHE STRING "Numeric build and optional attempt number")
if(NOT DESKFLOW_RPM_RELEASE MATCHES "^[1-9][0-9]*([.][1-9][0-9]*)?$")
  message(FATAL_ERROR "Expected a numeric RPM release such as 1 or 2.1")
endif()
set(CPACK_RPM_PACKAGE_RELEASE "${DESKFLOW_RPM_RELEASE}.fc${fedora_version}")
# QML import plugins and the SVG image loader are resolved at runtime.
set(CPACK_RPM_PACKAGE_REQUIRES "avahi, qt6-qtbase-gui, qt6-qtdeclarative, qt6-qtsvg, qt6-qtwayland, google-noto-sans-cjk-vf-fonts, procps-ng")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/libexec /usr/share/applications /usr/share/doc /usr/share/icons
    /usr/share/icons/hicolor /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps)
set(OS_STRING "fedora-${fedora_version}-${BUILD_ARCHITECTURE}")

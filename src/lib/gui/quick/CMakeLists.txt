# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

add_library(quick_ui STATIC
  QuickWindow.cpp QuickWindow.h
  FirewallCheck.cpp FirewallCheck.h KeyboardCheck.cpp KeyboardCheck.h
  FirewallCheck.cpp FirewallCheck.h KeyboardCheck.cpp KeyboardCheck.h
  DebugLog.cpp DebugLog.h InputLink.cpp InputLink.h
  QuickController.cpp QuickController.h
  Discovery.cpp Discovery.h LocalServices.cpp LocalServices.h
  ScreenLayoutModel.cpp ScreenLayoutModel.h
  Workspaces.cpp Workspaces.h
  Pairing.cpp Pairing.h SecureChannel.cpp SecureChannel.h
  Shortcuts.cpp Shortcuts.h ClipboardPolicy.cpp ClipboardPolicy.h
  Transfers.cpp Transfers.h
)
target_link_libraries(quick_ui PUBLIC gui Qt6::Quick Qt6::QuickControls2 Qt6::Svg)

# Bonjour is provided by macOS. Linux distributions can use Avahi's
# compatible interface. Keep the original multicast backend on other builds.
if(APPLE)
  target_compile_definitions(quick_ui PRIVATE DESKLINK_DNSSD)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_path(DNSSD_INCLUDE_DIR dns_sd.h PATH_SUFFIXES avahi-compat-libdns_sd)
  find_library(DNSSD_LIBRARY dns_sd)
  if(DNSSD_INCLUDE_DIR AND DNSSD_LIBRARY)
    target_include_directories(quick_ui PRIVATE "${DNSSD_INCLUDE_DIR}")
    target_link_libraries(quick_ui PRIVATE "${DNSSD_LIBRARY}")
    target_compile_definitions(quick_ui PRIVATE DESKLINK_DNSSD)
  elseif(DESKFLOW_QUICK_RPM)
    message(FATAL_ERROR "DeskLink RPM requires avahi-compat-libdns_sd-devel")
  endif()
endif()

set(desklink_icon "${CMAKE_SOURCE_DIR}/src/apps/res/DeskLink.svg")
set_source_files_properties("${desklink_icon}" PROPERTIES QT_RESOURCE_ALIAS "qml/icons/desklink.svg")
file(GLOB_RECURSE quick_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml"
  "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.svg"
)
qt_add_resources(quick_ui quick_resources
  PREFIX "/deskflow"
  FILES qml/qmldir ${quick_files} "${desklink_icon}"
)

include(Pairing.cmake)

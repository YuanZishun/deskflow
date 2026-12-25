# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

add_library(quick_ui STATIC
  QuickWindow.cpp QuickWindow.h
  QuickController.cpp QuickController.h
  Discovery.cpp Discovery.h
  ScreenLayoutModel.cpp ScreenLayoutModel.h
  Workspaces.cpp Workspaces.h
  Pairing.cpp Pairing.h SecureChannel.cpp SecureChannel.h
  Shortcuts.cpp Shortcuts.h ClipboardPolicy.cpp ClipboardPolicy.h
  Transfers.cpp Transfers.h
)
target_link_libraries(quick_ui PUBLIC gui Qt6::Quick Qt6::QuickControls2 Qt6::Svg)

file(GLOB_RECURSE quick_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml"
  "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.svg"
)
qt_add_resources(quick_ui quick_resources
  PREFIX "/deskflow"
  FILES qml/qmldir ${quick_files}
)

include(Pairing.cmake)

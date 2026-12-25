# SPDX-FileCopyrightText: (C) 2024 Chris Rizzitello <sithlord48@gmail.com>
# SPDX-License-Identifier: MIT

# HACK This is set when the files is included so its the real path
# calling CMAKE_CURRENT_LIST_DIR after include would return the wrong scope var
set(MY_DIR ${CMAKE_CURRENT_LIST_DIR})
set(OSX_BUNDLE ${BUILD_OSX_BUNDLE})

set(OS_STRING "macos-${BUILD_ARCHITECTURE}")

if (OSX_BUNDLE)
  set(_codesign_identity "-")
  set(_signing_options "-hardened-runtime -timestamp")
  if (APPLE_CODESIGN_DEV)
    set(_codesign_identity "${APPLE_CODESIGN_DEV}")
  elseif(BUILD_QUICK_UI)
    # Local ad-hoc builds lack a Team ID for validating embedded Qt frameworks.
    # Preserve the existing hardened signing path for named identities.
    set(_signing_options "")
  endif()
  if(BUILD_QUICK_UI)
    # Exclude Qt's unrelated ODBC/PostgreSQL plugins (external database drivers).
    set(_deploy_qml "-appstore-compliant -no-strip \"-qmldir=${PROJECT_SOURCE_DIR}/src/lib/gui/quick/qml\" \"-executable=\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/deskflow-core\"")
  endif()
  install(CODE "execute_process(COMMAND
    \"${DEPLOYQT}\"
    \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_PROJECT_PROPER_NAME}.app\"
    ${_deploy_qml}
    ${_signing_options} \"-codesign=${_codesign_identity}\"
    COMMAND_ERROR_IS_FATAL ANY
  )")
  set(CPACK_PACKAGE_ICON "${MY_DIR}/dmg-volume.icns")
  set(CPACK_DMG_BACKGROUND_IMAGE "${MY_DIR}/dmg-background.tiff")
  set(CPACK_DMG_DS_STORE_SETUP_SCRIPT "${MY_DIR}/generate_ds_store.applescript")
  set(CPACK_DMG_VOLUME_NAME "${CMAKE_PROJECT_PROPER_NAME}")
  set(CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE ON)
  set(CPACK_GENERATOR "DragNDrop")
endif()

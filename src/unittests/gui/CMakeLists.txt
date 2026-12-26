# SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
# SPDX-License-Identifier: MIT

add_subdirectory(config)
add_subdirectory(core)

create_test(
  NAME LoggerTests
  DEPENDS gui
  SOURCE LoggerTests.cpp
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/src/lib/gui"
)

if(BUILD_QUICK_UI)
  foreach(test FirewallCheckTests KeyboardCheckTests InputLinkTests SecureStreamTests DebugLogTests QuickDebugUiTests
               QuickControllerTests QuickCoreTests QuickSessionTests DiscoveryTests WorkspacesTests
               QuickPairingUiTests
               PairingTests TransfersTests ClipboardPolicyTests ScreenLayoutTests ShortcutsTests)
    set(extra_libs)
    set(source "${test}.cpp")
    if(test STREQUAL "ScreenLayoutTests")
      set(source "config/${test}.cpp")
    endif()
    if(test MATCHES "^(Shortcuts|ScreenLayout|ClipboardPolicy)Tests$")
      set(extra_libs server base arch io mt net platform app)
    endif()
    create_test(
      NAME ${test}
      DEPENDS quick_ui
      LIBS ${extra_libs}
      SOURCE ${source}
      WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
    set_tests_properties(${test} PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  endforeach()
endif()

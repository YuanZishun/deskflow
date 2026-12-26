# SPDX-FileCopyrightText: (C) 2024 Deskflow Developers
# SPDX-FileCopyrightText: (C) 2012 - 2024 Symless Ltd
# SPDX-FileCopyrightText: (C) 2009 - 2012 Nick Bolton
# SPDX-License-Identifier: MIT

# Match the installed Quick desktop entry for Qt window grouping and XDG
# portal registration. Keep the existing application, IPC and settings keys.
if(BUILD_QUICK_UI AND DESKFLOW_QUICK_RPM AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(CMAKE_PROJECT_REV_FQDN "org.deskflow.quick")
endif()

add_subdirectory(lib)
add_subdirectory(apps)

option(BUILD_TESTS "Build tests" ON)
if(BUILD_TESTS)
  add_subdirectory(unittests)
endif()


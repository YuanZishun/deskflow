# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

include(FetchContent)
function(configure_pairing)
  # Supply FETCHCONTENT_SOURCE_DIR_MBEDTLS for a verified offline source tree.
  FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  set(CMAKE_AUTOMOC OFF)
  set(CMAKE_AUTOUIC OFF)
  set(CMAKE_AUTORCC OFF)
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(ENABLE_PROGRAMS OFF)
  set(ENABLE_TESTING OFF)
  set(MBEDTLS_FATAL_WARNINGS OFF)
  set(MBEDTLS_USER_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/PairingTlsConfig.h" CACHE FILEPATH "Deskflow pairing TLS configuration")
  FetchContent_MakeAvailable(mbedtls)
  set_property(DIRECTORY "${mbedtls_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
  target_link_libraries(quick_ui PRIVATE MbedTLS::mbedtls)
  install(FILES "${mbedtls_SOURCE_DIR}/LICENSE" DESTINATION ${CMAKE_INSTALL_LICENSE_DIR} RENAME LICENSE_MBEDTLS)
endfunction()

configure_pairing()

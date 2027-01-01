cmake_minimum_required(VERSION 3.21)

# Single source of truth for the version: bump ONLY the VERSION here.
# configure_file() turns it into generated/version.hpp (window title, --version).
# The top-level VERSION file must match; scripts/check-version.sh enforces it.
project(zfeed VERSION 0.1.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(ZFEED_BUILD_TESTS "Build the Qt Test suite" ON)
option(ZFEED_WERROR "Treat compiler warnings in zfeed's own targets as errors" OFF)

# AddressSanitizer + UndefinedBehaviorSanitizer for zfeed's own code.
option(ZFEED_SANITIZE "Build with -fsanitize=address,undefined" OFF)
if(ZFEED_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network Sql Xml)

include(cmake/CompilerWarnings.cmake)

set(ZFEED_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The public key is committed as packaging/minisign.pub so every build embeds
# the same key that verifies published releases. With no key, the updater
# refuses to install a download.
set(ZFEED_UPDATE_PUBLIC_KEY "" CACHE STRING
    "Override for the minisign public key; empty uses packaging/minisign.pub when present")
set(ZFEED_EMBEDDED_UPDATE_PUBLIC_KEY "${ZFEED_UPDATE_PUBLIC_KEY}")
set(ZFEED_PUBLIC_KEY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/minisign.pub")
if(EXISTS "${ZFEED_PUBLIC_KEY_FILE}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZFEED_PUBLIC_KEY_FILE}")
  file(STRINGS "${ZFEED_PUBLIC_KEY_FILE}" ZFEED_PUBLIC_KEY_LINES)
  set(ZFEED_REPO_UPDATE_PUBLIC_KEY "")
  foreach(line IN LISTS ZFEED_PUBLIC_KEY_LINES)
    string(STRIP "${line}" line)
    if(NOT line STREQUAL "" AND NOT line MATCHES "^untrusted comment:")
      set(ZFEED_REPO_UPDATE_PUBLIC_KEY "${line}")
      break()
    endif()
  endforeach()
  if(NOT ZFEED_REPO_UPDATE_PUBLIC_KEY MATCHES "^[A-Za-z0-9+/]+=*$")
    message(FATAL_ERROR "packaging/minisign.pub does not contain a minisign public key")
  endif()
  if(ZFEED_EMBEDDED_UPDATE_PUBLIC_KEY STREQUAL "")
    set(ZFEED_EMBEDDED_UPDATE_PUBLIC_KEY "${ZFEED_REPO_UPDATE_PUBLIC_KEY}")
  endif()
endif()
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/update_signing_key.hpp.in"
  "${ZFEED_GENERATED_DIR}/update_signing_key.hpp"
  @ONLY)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp.in"
  "${ZFEED_GENERATED_DIR}/version.hpp"
  @ONLY)

add_subdirectory(core)
add_subdirectory(app)

if(ZFEED_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

include(cmake/Packaging.cmake)

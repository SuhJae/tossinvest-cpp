cmake_minimum_required(VERSION 3.21)
project(tossinvest VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug)
endif()

option(TOSSINVEST_BUILD_TESTS    "Build unit tests" ${PROJECT_IS_TOP_LEVEL})
option(TOSSINVEST_BUILD_EXAMPLES "Build live examples" OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Layered libraries (one-directional deps): state -> client -> model.
add_subdirectory(libs/model)
add_subdirectory(libs/client)
add_subdirectory(libs/state)

if(TOSSINVEST_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(TOSSINVEST_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---- install / export ------------------------------------------------------

set(TOSSINVEST_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/tossinvest)

install(EXPORT tossinvestTargets
  FILE        tossinvestTargets.cmake
  NAMESPACE   toss::
  DESTINATION ${TOSSINVEST_INSTALL_CMAKEDIR})

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/tossinvestConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/tossinvestConfig.cmake
  INSTALL_DESTINATION ${TOSSINVEST_INSTALL_CMAKEDIR})

write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/tossinvestConfigVersion.cmake
  VERSION       ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)

install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/tossinvestConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/tossinvestConfigVersion.cmake
  DESTINATION ${TOSSINVEST_INSTALL_CMAKEDIR})

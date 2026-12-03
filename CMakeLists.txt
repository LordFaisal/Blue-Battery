# Blue Battery - Copyright (C) 2026 LordFaisal
# SPDX-License-Identifier: GPL-3.0-only
# Additional attribution term (GPL section 7(b)): see NOTICE.
cmake_minimum_required(VERSION 3.16)
project(BlueBattery VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()

set(CORE src/core/model.cpp src/core/ui.cpp)

if(WIN32)
  enable_language(RC)
  add_executable(BlueBattery WIN32 ${CORE} src/win/main_win.cpp src/win/devices_win.cpp src/win/app.rc)
  target_compile_definitions(BlueBattery PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000006)
  target_link_libraries(BlueBattery PRIVATE gdiplus comctl32 gdi32 user32 shell32 advapi32 setupapi hid bluetoothapis bthprops)
  if(MINGW)
    target_compile_options(BlueBattery PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unknown-pragmas
                           -ffunction-sections -fdata-sections -fno-rtti)
    target_link_options(BlueBattery PRIVATE -municode -static -s -Wl,--gc-sections)
  endif()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET x11 cairo cairo-xlib dbus-1)
  add_executable(blue-battery ${CORE} src/linux/main_linux.cpp src/linux/devices_linux.cpp)
  target_compile_options(blue-battery PRIVATE -Wall -Wextra -Wno-missing-field-initializers
                         -ffunction-sections -fdata-sections -fno-rtti)
  target_link_options(blue-battery PRIVATE -Wl,--gc-sections -s)
  target_link_libraries(blue-battery PRIVATE PkgConfig::DEPS)
  install(TARGETS blue-battery RUNTIME DESTINATION bin)
  install(FILES packaging/blue-battery.desktop DESTINATION share/applications)
  install(FILES LICENSE NOTICE README.md DESTINATION share/doc/blue-battery)

  # "cpack -G DEB" inside the build directory makes the Debian/Ubuntu package.
  set(CPACK_PACKAGE_NAME blue-battery)
  set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Battery levels of connected Bluetooth devices")
  set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/LordFaisal/Blue-Battery")
  set(CPACK_PACKAGE_FILE_NAME "blue-battery-linux-x86_64")
  set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "LordFaisal <38085403+LordFaisal@users.noreply.github.com>")
  set(CPACK_DEBIAN_PACKAGE_SECTION utils)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "bluez")
  include(CPack)
endif()

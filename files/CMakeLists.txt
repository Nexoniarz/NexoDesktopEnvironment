# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# The work with files, without windows, for the unit tests.
add_library(nexo_files_core STATIC src/listing.cpp src/work.cpp src/addresses.cpp
  src/actions.cpp src/options.cpp src/discovery.cpp src/details.cpp)
target_include_directories(nexo_files_core PUBLIC src)
target_link_libraries(nexo_files_core PUBLIC nde_programs Threads::Threads)

# When a file was made: POSIX has no way to ask.
include(CheckCXXSymbolExists)
include(CheckStructHasMember)
check_cxx_symbol_exists(statx "sys/stat.h" NDE_HAS_STATX)
check_struct_has_member("struct stat" st_birthtime "sys/stat.h" NDE_HAS_BIRTHTIME LANGUAGE CXX)
foreach(way NDE_HAS_STATX NDE_HAS_BIRTHTIME)
  if(${way})
    target_compile_definitions(nexo_files_core PRIVATE ${way})
  endif()
endforeach()

# How files are shown; for nexo-viewer as well.
add_library(nexo_files_view STATIC src/file_view.cpp src/path_bar.cpp src/places.cpp)
target_link_libraries(nexo_files_view PUBLIC nexo_files_core nde_ui nde_system)
target_compile_definitions(nexo_files_view PRIVATE NDE_TEXT_DOMAIN="nexo-files")

add_executable(nexo-files src/main.cpp src/shared.cpp src/window.cpp src/window_files.cpp src/window_choose.cpp src/choose_bar.cpp
  src/properties.cpp src/clipboard.cpp src/jobs.cpp
  src/connection.cpp src/network_dialogs.cpp src/preferences.cpp src/service.cpp)
target_link_libraries(nexo-files PRIVATE nexo_files_view nexo_pictures nde_devices)
target_compile_definitions(nexo-files PRIVATE
  NDE_TEXT_DOMAIN="nexo-files" NEXO_FILES_VERSION="${NDE_VERSION}" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-files)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Files.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std nexo_files_core)

nde_precompile(toolkit nexo_files_view nexo-files)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nexo-files
  src/main.cpp src/window.cpp src/file_view.cpp src/path_bar.cpp src/places.cpp src/properties.cpp src/network_dialogs.cpp
  src/window_files.cpp src/window_choose.cpp src/choose_bar.cpp src/preferences.cpp src/actions.cpp)

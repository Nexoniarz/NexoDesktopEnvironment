# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# To add a language: a line in LINGUAS and a file <language>.po.
file(STRINGS LINGUAS languages REGEX "^[a-zA-Z]")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS LINGUAS)
find_program(MSGFMT msgfmt REQUIRED)
foreach(language IN LISTS languages)
  set(folder ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES)
  add_custom_command(OUTPUT ${folder}/nexo-files.mo
    COMMAND ${CMAKE_COMMAND} -E make_directory ${folder}
    COMMAND ${MSGFMT} --check -o ${folder}/nexo-files.mo ${CMAKE_CURRENT_SOURCE_DIR}/${language}.po
    DEPENDS ${language}.po VERBATIM)
  list(APPEND mo_files ${folder}/nexo-files.mo)
endforeach()
add_custom_target(translations ALL DEPENDS ${mo_files})
install(DIRECTORY ${CMAKE_BINARY_DIR}/locale/ DESTINATION ${CMAKE_INSTALL_LOCALEDIR})

# "cmake --build build/default --target update-translations" after changing texts
find_program(XGETTEXT xgettext)
find_program(MSGMERGE msgmerge)
if(XGETTEXT AND MSGMERGE)
  set(merge_commands)
  foreach(language IN LISTS languages)
    list(APPEND merge_commands
      COMMAND ${MSGMERGE} --quiet --update --backup=none po/${language}.po po/nexo-files.pot)
  endforeach()
  add_custom_target(update-translations
    COMMAND ${XGETTEXT} --c++ --keyword=_ --keyword=N_ --keyword=ngettext:1,2 --add-comments=TRANSLATORS --from-code=UTF-8
      --package-name=nexo-files --copyright-holder=Nexoniarz -o po/nexo-files.pot
      src/main.cpp src/window.cpp src/file_view.cpp src/path_bar.cpp src/properties.cpp
      src/network_dialogs.cpp src/window_files.cpp src/preferences.cpp src/actions.cpp
    ${merge_commands}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
endif()

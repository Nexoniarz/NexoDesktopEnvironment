# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# To add a language: a line in LINGUAS and a file <language>.po.
file(STRINGS LINGUAS languages REGEX "^[a-zA-Z]")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS LINGUAS)
find_program(MSGFMT msgfmt REQUIRED)
foreach(language IN LISTS languages)
  set(folder ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES)
  add_custom_command(OUTPUT ${folder}/nexo-login.mo
    COMMAND ${CMAKE_COMMAND} -E make_directory ${folder}
    COMMAND ${MSGFMT} --check -o ${folder}/nexo-login.mo ${CMAKE_CURRENT_SOURCE_DIR}/${language}.po
    DEPENDS ${language}.po VERBATIM)
  list(APPEND mo_files ${folder}/nexo-login.mo)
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
      COMMAND ${MSGMERGE} --quiet --update --backup=none po/${language}.po po/nexo-login.pot)
  endforeach()
  add_custom_target(update-translations
    COMMAND ${XGETTEXT} --c++ --keyword=_ --keyword=N_ --keyword=ngettext:1,2 --add-comments=TRANSLATORS --from-code=UTF-8
      --package-name=nexo-login --copyright-holder=Nexoniarz -o po/nexo-login.pot
      src/daemon/main.cpp src/greeter/main.cpp src/lock/main.cpp src/lock/lock_window.cpp
      src/view/login_view.cpp src/view/computer_power.cpp
    ${merge_commands}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
endif()

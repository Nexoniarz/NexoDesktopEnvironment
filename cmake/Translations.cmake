# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# nde_translations(DOMAIN SOURCES...): the texts of one program, from the folder po
# next to it. To add a language: a line in po/LINGUAS and a file po/<language>.po.
# "cmake --build build/default --target update-translations" after changing texts.
find_program(MSGFMT msgfmt REQUIRED)
find_program(XGETTEXT xgettext)
find_program(MSGMERGE msgmerge)
add_custom_target(update-translations)
install(DIRECTORY ${CMAKE_BINARY_DIR}/locale/ DESTINATION ${CMAKE_INSTALL_LOCALEDIR})

function(nde_translations domain)
  # One that has gone would stop the update, and nobody would notice until then.
  foreach(source IN LISTS ARGN)
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${source})
      message(FATAL_ERROR "nde_translations(${domain}): there is no ${source}")
    endif()
  endforeach()
  set(po ${CMAKE_CURRENT_SOURCE_DIR}/po)
  file(STRINGS ${po}/LINGUAS languages REGEX "^[a-zA-Z]")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${po}/LINGUAS)
  set(mo_files)
  set(merge_commands)
  foreach(language IN LISTS languages)
    set(folder ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES)
    add_custom_command(OUTPUT ${folder}/${domain}.mo
      COMMAND ${CMAKE_COMMAND} -E make_directory ${folder}
      COMMAND ${MSGFMT} --check -o ${folder}/${domain}.mo ${po}/${language}.po
      DEPENDS ${po}/${language}.po VERBATIM)
    list(APPEND mo_files ${folder}/${domain}.mo)
    list(APPEND merge_commands COMMAND ${MSGMERGE} --quiet --update --backup=none po/${language}.po po/${domain}.pot)
  endforeach()
  add_custom_target(translations-${domain} ALL DEPENDS ${mo_files})
  if(XGETTEXT AND MSGMERGE)
    add_custom_target(update-translations-${domain}
      COMMAND ${XGETTEXT} --c++ --keyword=_ --keyword=N_ --keyword=ngettext:1,2 --add-comments=TRANSLATORS
        --from-code=UTF-8 --package-name=${domain} --copyright-holder=Nexoniarz -o po/${domain}.pot ${ARGN}
      ${merge_commands}
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} VERBATIM)
    add_dependencies(update-translations update-translations-${domain})
  endif()
endfunction()

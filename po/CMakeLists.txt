# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# To add a language: a line in LINGUAS and a file <language>.po.
file(STRINGS LINGUAS languages REGEX "^[a-zA-Z]")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS LINGUAS)
find_program(MSGFMT msgfmt REQUIRED)
foreach(language IN LISTS languages)
  set(folder ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES)
  add_custom_command(OUTPUT ${folder}/nde.mo
    COMMAND ${CMAKE_COMMAND} -E make_directory ${folder}
    COMMAND ${MSGFMT} --check -o ${folder}/nde.mo ${CMAKE_CURRENT_SOURCE_DIR}/${language}.po
    DEPENDS ${language}.po VERBATIM)
  list(APPEND mo_files ${folder}/nde.mo)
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
      COMMAND ${MSGMERGE} --quiet --update --backup=none po/${language}.po po/nde.pot)
  endforeach()
  add_custom_target(update-translations
    COMMAND ${XGETTEXT} --c++ --keyword=_ --add-comments=TRANSLATORS --from-code=UTF-8
      --package-name=nde --copyright-holder=Nexoniarz -o po/nde.pot
      notifications/src/main.cpp notifications/src/popup.cpp
      settingsd/src/main.cpp desktop/src/main.cpp desktop/src/screen.cpp session/src/main.cpp
      taskbar/src/main.cpp taskbar/src/bar.cpp taskbar/src/bar_buttons.cpp common/menus.cpp
      taskbar/src/weather_view.cpp common/weather.cpp
      taskbar/src/start_screen.cpp common/style_picker.cpp common/picture_chooser.cpp common/theme_import.cpp screenshot/src/main.cpp screenshot/src/area.cpp common/device_lists.cpp
      taskbar/src/power.cpp common/run_app.cpp
      taskbar/src/quick_panel.cpp taskbar/src/tray.cpp taskbar/src/media_keys.cpp taskbar/src/battery_alert.cpp common/batteries.cpp
      common/tabs.cpp common/options_window.cpp common/form.cpp
    ${merge_commands}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
endif()

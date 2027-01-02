# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# nde_program_test(NAME FILE [TIMEOUT]): tests in Python that start the programs, with
# an X server and a bus of their own; the session in use isn't touched.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(nde_test_environment
  "NDE_TESTS=${CMAKE_SOURCE_DIR}/tests"
  "PYTHONDONTWRITEBYTECODE=1")
foreach(program IN ITEMS nexowm nexo-compositor nexo-notify nexo-desktop nexo-screenshot nexo-session
    nexo-settingsd nexo-clipboard nexo-polkit-agent nexo-portal nexo-taskbar nexo-settings nexo-terminal nexo-files nexo-viewer nexo-monitor nexo-calculator nexo-screensaver nexo-pads nexo-rescue)
  string(TOUPPER ${program} variable)
  string(REPLACE "-" "_" variable ${variable})
  list(APPEND nde_test_environment "${variable}=$<TARGET_FILE:${program}>")
endforeach()
# AddressSanitizer stands between libGLX and dlopen(), so the place of the drivers
# that NixOS wrote into libGLX isn't looked at.
if(NDE_SANITIZE AND EXISTS /run/opengl-driver/lib)
  list(APPEND nde_test_environment "LD_LIBRARY_PATH=/run/opengl-driver/lib")
endif()

function(nde_program_test name file)
  set(limit 180)
  if(ARGC GREATER 2)
    set(limit ${ARGV2})
  endif()
  set(jobs 3)
  add_test(NAME ${name} COMMAND ${Python3_EXECUTABLE} -m pytest -q -rsfE --tb=short -n ${jobs} -p no:cacheprovider
    ${CMAKE_CURRENT_SOURCE_DIR}/${file})
  set_tests_properties(${name} PROPERTIES TIMEOUT ${limit} PROCESSORS ${jobs} ENVIRONMENT "${nde_test_environment}")
endfunction()

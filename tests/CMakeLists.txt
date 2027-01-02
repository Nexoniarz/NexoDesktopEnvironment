# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

foreach(name popups taskbar taskbar_place weather settings quick desktop session clipboard polkit portal screenshot screensaver small_screen toolkits viewer monitor calculator displays logos clean_path changes headphones music finding pads overlay)
  nde_program_test(${name} test_${name}.py)
endforeach()

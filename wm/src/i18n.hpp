// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Text people see goes through _(); log messages stay in English.
#pragma once

#include <libintl.h>

#define _(text) gettext(text)

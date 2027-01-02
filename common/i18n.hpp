// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Text people see goes through _(); log messages stay in English.
#pragma once

#include <libintl.h>

// Programs outside of this repository have a domain of their own for theirs.
#ifndef NDE_TEXT_DOMAIN
#define NDE_TEXT_DOMAIN "nde"
#endif
#define _(text) dgettext(NDE_TEXT_DOMAIN, text)
// The library's own looks only into the domain of textdomain(), which we don't set.
#undef ngettext
#define ngettext(one, many, count) dngettext(NDE_TEXT_DOMAIN, one, many, count)

// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "cursors.hpp"

#include <NTK/platform.H>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include <memory>

#include "resources.hpp"

namespace nde {

namespace {

struct FreeX {
  void operator()(unsigned char *data) const noexcept { XFree(data); }
};

}  // namespace

std::string read_resources() {
  Atom type = None;
  int format = 0;
  unsigned long count = 0, left = 0;
  unsigned char *data = nullptr;
  constexpr long kMost = 1L << 18;  // units of four bytes
  if (XGetWindowProperty(n_display, RootWindow(n_display, 0), XA_RESOURCE_MANAGER, 0, kMost, False, XA_STRING, &type, &format,
                         &count, &left, &data) != Success)
    return {};
  const std::unique_ptr<unsigned char, FreeX> owner(data);
  return data && format == 8 ? std::string(reinterpret_cast<const char *>(data), count) : std::string();
}

void Cursors::set(const std::string &theme, std::uint32_t size) {
  // Read each time: xrdb may have changed the others.
  const std::string text = read_resources();
  std::string out = text;
  const auto show = [&](Line &line, const std::optional<std::string> &wanted) {
    if (wanted == line.ours) return;
    if (!line.ours) line.before = resource(out, line.name);
    out = with_resource(out, line.name, wanted ? wanted : line.before);
    line.ours = wanted;
  };
  show(theme_, theme.empty() ? std::nullopt : std::optional(theme));
  show(size_, size == 0 ? std::nullopt : std::optional(std::to_string(size)));
  if (out == text) return;
  XChangeProperty(n_display, RootWindow(n_display, 0), XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                  reinterpret_cast<const unsigned char *>(out.data()), static_cast<int>(out.size()));
  XFlush(n_display);
}

}  // namespace nde

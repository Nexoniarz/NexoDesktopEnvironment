// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A thin layer over xcb: ownership of replies and of the connection, atoms,
// and property access that is safe against whatever clients store.
#pragma once

#include <xcb/xcb.h>
#include <xcb/xinput.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace nexowm {

struct FreeDeleter {
  void operator()(void *p) const noexcept { std::free(p); }
};
// xcb allocates replies and events with malloc; the caller frees them.
template <typename T>
using Reply = std::unique_ptr<T, FreeDeleter>;
using Event = Reply<xcb_generic_event_t>;

#define NEXOWM_ATOMS(X) \
  X(UTF8_STRING) X(MANAGER) \
  X(WM_PROTOCOLS) X(WM_DELETE_WINDOW) X(WM_TAKE_FOCUS) X(WM_STATE) X(WM_CHANGE_STATE) \
  X(_NET_WM_PING) X(_NET_WM_SYNC_REQUEST) X(_NET_WM_SYNC_REQUEST_COUNTER) \
  X(_MOTIF_WM_HINTS) X(_GTK_FRAME_EXTENTS) X(_GTK_SHOW_WINDOW_MENU) \
  X(_NET_SUPPORTED) X(_NET_SUPPORTING_WM_CHECK) X(_NET_CLIENT_LIST) \
  X(_NET_CLIENT_LIST_STACKING) X(_NET_NUMBER_OF_DESKTOPS) X(_NET_DESKTOP_GEOMETRY) \
  X(_NET_DESKTOP_VIEWPORT) X(_NET_CURRENT_DESKTOP) X(_NET_DESKTOP_NAMES) \
  X(_NET_ACTIVE_WINDOW) X(_NET_WORKAREA) X(_NET_SHOWING_DESKTOP) X(_NET_CLOSE_WINDOW) \
  X(_NET_MOVERESIZE_WINDOW) X(_NET_WM_MOVERESIZE) X(_NET_REQUEST_FRAME_EXTENTS) \
  X(_NET_FRAME_EXTENTS) X(_NET_WM_NAME) X(_NET_WM_ICON) X(_NET_WM_DESKTOP) X(_NET_WM_USER_TIME) \
  X(_NET_WM_USER_TIME_WINDOW) X(_NET_WM_STRUT) X(_NET_WM_STRUT_PARTIAL) \
  X(_NET_WM_ALLOWED_ACTIONS) X(_NET_WM_ACTION_MOVE) X(_NET_WM_ACTION_RESIZE) \
  X(_NET_WM_ACTION_MINIMIZE) X(_NET_WM_ACTION_MAXIMIZE_HORZ) \
  X(_NET_WM_ACTION_MAXIMIZE_VERT) X(_NET_WM_ACTION_FULLSCREEN) \
  X(_NET_WM_ACTION_CHANGE_DESKTOP) X(_NET_WM_ACTION_CLOSE) \
  X(_NET_WM_STATE) X(_NET_WM_STATE_MODAL) X(_NET_WM_STATE_STICKY) \
  X(_NET_WM_STATE_MAXIMIZED_VERT) X(_NET_WM_STATE_MAXIMIZED_HORZ) \
  X(_NET_WM_STATE_SKIP_TASKBAR) X(_NET_WM_STATE_SKIP_PAGER) X(_NET_WM_STATE_HIDDEN) \
  X(_NET_WM_STATE_FULLSCREEN) X(_NET_WM_STATE_ABOVE) X(_NET_WM_STATE_BELOW) \
  X(_NET_WM_STATE_DEMANDS_ATTENTION) X(_NET_WM_STATE_FOCUSED) \
  X(_NET_WM_WINDOW_TYPE) X(_NET_WM_WINDOW_TYPE_DESKTOP) X(_NET_WM_WINDOW_TYPE_DOCK) \
  X(_NET_WM_WINDOW_TYPE_TOOLBAR) X(_NET_WM_WINDOW_TYPE_MENU) \
  X(_NET_WM_WINDOW_TYPE_UTILITY) X(_NET_WM_WINDOW_TYPE_SPLASH) \
  X(_NET_WM_WINDOW_TYPE_DIALOG) X(_NET_WM_WINDOW_TYPE_NOTIFICATION) \
  X(_NET_WM_WINDOW_TYPE_NORMAL) \
  X(_NEXOWM_SERVER) X(_NEXOWM_SANDBOX) X(_NEXOWM_TIMESTAMP) X(_NEXO_START) \
  X(_NEXO_LOOK) X(_NEXO_THEME) X(_NEXO_SOUND) X(_NEXO_RELOAD) X(_NEXOWM_KEY_PASSED) X(_NEXO_IN_FRONT) X(_NET_WM_WINDOW_OPACITY)

struct Atoms {
#define NEXOWM_DECLARE(name) xcb_atom_t name = XCB_ATOM_NONE;
  NEXOWM_ATOMS(NEXOWM_DECLARE)
#undef NEXOWM_DECLARE
};

// Which X server we talk to. NDE supports all three, but recommends the
// first two.
enum class ServerKind { XPrism, XLibre, XOrg, Other };

class X11 {
 public:
  // Throws std::runtime_error when the display can't be opened.
  explicit X11(const char *display);
  ~X11();
  X11(const X11 &) = delete;
  X11 &operator=(const X11 &) = delete;

  operator xcb_connection_t *() const { return conn_; }
  xcb_screen_t *screen() const { return screen_; }
  xcb_window_t root() const { return screen_->root; }
  int screen_number() const { return screen_number_; }
  const Atoms &atoms() const { return atoms_; }

  std::string vendor() const;
  ServerKind server_kind() const;

  // The visual of a depth, or nullptr.
  xcb_visualtype_t *find_visual(xcb_visualid_t id) const;

  xcb_atom_t intern(const std::string &name) const;
  bool has_extension(xcb_extension_t *ext) const;

  // Properties. Missing ones, and ones of a wrong type or format, read as empty.
  std::vector<std::uint32_t> cardinals(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                       std::uint32_t max_count) const;
  std::vector<std::uint32_t> cardinals_at(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                          std::uint32_t from, std::uint32_t max_count) const;
  // The picture in _NET_WM_ICON that suits `side` pixels best: the smallest that is
  // large enough, or else the largest. Empty if there is none that can be used.
  struct IconPixels {
    int w = 0, h = 0;
    std::vector<std::uint32_t> argb;  // not premultiplied
  };
  IconPixels icon(xcb_window_t w, int side) const;
  std::string text(xcb_window_t w, xcb_atom_t property) const;  // valid UTF-8

  void set_cardinals(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                     const std::vector<std::uint32_t> &values) const;
  void set_utf8(xcb_window_t w, xcb_atom_t property, std::string_view value) const;

  // The namespace XPrism (or XLibre's Xnamespace) put the owner of a window
  // in; empty for the root namespace and on servers without X-NAMESPACE.
  std::string sandbox_of(xcb_window_t w) const;

 private:
  xcb_connection_t *conn_ = nullptr;
  xcb_screen_t *screen_ = nullptr;
  int screen_number_ = 0;
  std::uint8_t namespace_opcode_ = 0;  // 0: no X-NAMESPACE
  Atoms atoms_;
};

}  // namespace nexowm

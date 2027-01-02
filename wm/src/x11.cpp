// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "x11.hpp"

#include <glib.h>
#include <sys/uio.h>
#include <xcb/xcbext.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace nexowm {

namespace {

constexpr std::string_view kNamespaceExtension = "X-NAMESPACE";
constexpr std::string_view kRootNamespace = "root";
constexpr std::uint8_t kGetClientNamespace = 9;  // Xnamespace-protocol.md, 6.9

// Longest text property we look at, in bytes. Titles are shown on one line.
constexpr std::uint32_t kMaxText = 4096;

// Wire layout of GetClientNamespace, in the client's byte order. libxcb has no
// binding for X-NAMESPACE.
struct GetClientNamespaceRequest {
  std::uint8_t major_opcode;  // filled in by xcb
  std::uint8_t minor_opcode;
  std::uint16_t length;
  std::uint32_t client_resource;
};
static_assert(sizeof(GetClientNamespaceRequest) == 8);

struct GetClientNamespaceReply {
  std::uint8_t response_type;
  std::uint8_t is_server;
  std::uint16_t sequence;
  std::uint32_t length;
  std::uint16_t name_length;
  std::uint16_t pad0;
  std::uint32_t pad[5];
};
static_assert(sizeof(GetClientNamespaceReply) == 32);

struct CharDeleter {
  void operator()(char *p) const noexcept { g_free(p); }
};

std::string make_utf8(const char *data, std::size_t size) {
  const std::unique_ptr<char, CharDeleter> valid(
      g_utf8_make_valid(data, static_cast<gssize>(size)));
  return valid ? std::string(valid.get()) : std::string();
}

std::string latin1_to_utf8(const std::uint8_t *data, std::size_t size) {
  std::string out;
  for (std::size_t i = 0; i < size && data[i] != 0; ++i) {
    if (data[i] < 0x80) {
      out += static_cast<char>(data[i]);
    } else {
      out += static_cast<char>(0xC0 | (data[i] >> 6));
      out += static_cast<char>(0x80 | (data[i] & 0x3F));
    }
  }
  return out;
}

}  // namespace

X11::X11(const char *display) : conn_(xcb_connect(display, &screen_number_)) {
  if (xcb_connection_has_error(conn_)) {
    xcb_disconnect(conn_);  // also frees the error connection
    throw std::runtime_error("cannot open the X display");
  }
  auto it = xcb_setup_roots_iterator(xcb_get_setup(conn_));
  for (int i = 0; i < screen_number_ && it.rem > 1; ++i) xcb_screen_next(&it);
  screen_ = it.data;

  struct Slot {
    std::string_view name;
    xcb_atom_t *atom;
  };
  const Slot slots[] = {
#define NEXOWM_SLOT(name) {#name, &atoms_.name},
      NEXOWM_ATOMS(NEXOWM_SLOT)
#undef NEXOWM_SLOT
  };
  std::vector<xcb_intern_atom_cookie_t> cookies;
  for (const Slot &s : slots)
    cookies.push_back(
        xcb_intern_atom(conn_, 0, static_cast<std::uint16_t>(s.name.size()), s.name.data()));
  bool complete = true;
  for (std::size_t i = 0; i < cookies.size(); ++i) {
    const Reply<xcb_intern_atom_reply_t> reply(
        xcb_intern_atom_reply(conn_, cookies[i], nullptr));
    if (reply) *slots[i].atom = reply->atom;
    else complete = false;
  }
  if (!complete) {
    xcb_disconnect(conn_);
    throw std::runtime_error("the X server refused to create atoms");
  }

  const Reply<xcb_query_extension_reply_t> ext(xcb_query_extension_reply(
      conn_,
      xcb_query_extension(conn_, static_cast<std::uint16_t>(kNamespaceExtension.size()),
                          kNamespaceExtension.data()),
      nullptr));
  if (ext && ext->present) namespace_opcode_ = ext->major_opcode;
}

X11::~X11() { xcb_disconnect(conn_); }

std::string X11::vendor() const {
  const xcb_setup_t *setup = xcb_get_setup(conn_);
  return make_utf8(xcb_setup_vendor(setup),
                   static_cast<std::size_t>(xcb_setup_vendor_length(setup)));
}

ServerKind X11::server_kind() const {
  // By name on purpose: the question is who maintains the server, which no
  // extension tells. Unknown names get no warning.
  const std::string name = vendor();
  if (name == "XPrism") return ServerKind::XPrism;
  if (name == "XLibre") return ServerKind::XLibre;
  if (name.find("X.Org") != std::string::npos) return ServerKind::XOrg;
  return ServerKind::Other;
}

xcb_visualtype_t *X11::find_visual(xcb_visualid_t id) const {
  for (auto d = xcb_screen_allowed_depths_iterator(screen_); d.rem; xcb_depth_next(&d))
    for (auto v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v))
      if (v.data->visual_id == id) return v.data;
  return nullptr;
}

xcb_atom_t X11::intern(const std::string &name) const {
  const Reply<xcb_intern_atom_reply_t> reply(xcb_intern_atom_reply(
      conn_, xcb_intern_atom(conn_, 0, static_cast<std::uint16_t>(name.size()), name.data()),
      nullptr));
  return reply ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
}

bool X11::has_extension(xcb_extension_t *ext) const {
  const xcb_query_extension_reply_t *data = xcb_get_extension_data(conn_, ext);
  return data && data->present;
}

std::vector<std::uint32_t> X11::cardinals(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                          std::uint32_t max_count) const {
  return cardinals_at(w, property, type, 0, max_count);
}

std::vector<std::uint32_t> X11::cardinals_at(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                             std::uint32_t from, std::uint32_t max_count) const {
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      conn_, xcb_get_property(conn_, 0, w, property, type, from, max_count), nullptr));
  if (!reply || reply->format != 32 || reply->type == XCB_ATOM_NONE) return {};
  const auto bytes = static_cast<std::size_t>(xcb_get_property_value_length(reply.get()));
  std::vector<std::uint32_t> values(bytes / sizeof(std::uint32_t));
  if (!values.empty())
    std::memcpy(values.data(), xcb_get_property_value(reply.get()),
                values.size() * sizeof(std::uint32_t));
  return values;
}

X11::IconPixels X11::icon(xcb_window_t w, int side) const {
  // Each picture is its width, its height and its pixels. Only the one that is
  // wanted is fetched whole, as some programs have megabytes of them.
  constexpr std::uint32_t kMostSide = 1024;
  constexpr int kMostPictures = 32;
  const auto wanted = static_cast<std::uint32_t>(std::max(side, 1));
  std::uint32_t at = 0, best_at = 0, best_w = 0, best_h = 0;
  for (int i = 0; i < kMostPictures; ++i) {
    const auto size = cardinals_at(w, atoms_._NET_WM_ICON, XCB_ATOM_CARDINAL, at, 2);
    if (size.size() < 2 || size[0] == 0 || size[1] == 0 || size[0] > kMostSide || size[1] > kMostSide) break;
    const std::uint32_t now = std::max(size[0], size[1]), best = std::max(best_w, best_h);
    if (best == 0 || (best < wanted ? now > best : now >= wanted && now < best)) {
      best_at = at + 2;
      best_w = size[0];
      best_h = size[1];
    }
    at += 2 + size[0] * size[1];
  }
  if (best_w == 0) return {};
  IconPixels out{static_cast<int>(best_w), static_cast<int>(best_h),
                 cardinals_at(w, atoms_._NET_WM_ICON, XCB_ATOM_CARDINAL, best_at, best_w * best_h)};
  // It says that there is more of it than there is, or it has changed meanwhile.
  if (out.argb.size() != std::size_t{best_w} * best_h) return {};
  return out;
}

std::string X11::text(xcb_window_t w, xcb_atom_t property) const {
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      conn_, xcb_get_property(conn_, 0, w, property, XCB_GET_PROPERTY_TYPE_ANY, 0, kMaxText / 4),
      nullptr));
  if (!reply || reply->format != 8) return {};
  const auto size = static_cast<std::size_t>(xcb_get_property_value_length(reply.get()));
  const void *data = xcb_get_property_value(reply.get());
  if (size == 0) return {};
  if (reply->type == XCB_ATOM_STRING)
    return latin1_to_utf8(static_cast<const std::uint8_t *>(data), size);
  const char *chars = static_cast<const char *>(data);
  return make_utf8(chars, strnlen(chars, size));
}

void X11::set_cardinals(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                        const std::vector<std::uint32_t> &values) const {
  xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, w, property, type, 32,
                      static_cast<std::uint32_t>(values.size()), values.data());
}

void X11::set_utf8(xcb_window_t w, xcb_atom_t property, std::string_view value) const {
  xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, w, property, atoms_.UTF8_STRING, 8,
                      static_cast<std::uint32_t>(value.size()), value.data());
}

std::string X11::sandbox_of(xcb_window_t w) const {
  if (namespace_opcode_ == 0) return {};

  // The opcode is known already, so the request goes out as a core one with
  // the major opcode set by hand (XCB_REQUEST_CHECKED keeps errors away from
  // the event queue).
  GetClientNamespaceRequest request{};
  request.client_resource = w;
  xcb_protocol_request_t protocol{};
  protocol.count = 1;
  protocol.opcode = namespace_opcode_;
  request.minor_opcode = kGetClientNamespace;
  protocol.ext = nullptr;
  protocol.isvoid = 0;
  // xcb uses the two entries before the vector it is given.
  std::array<iovec, 3> parts{};
  parts[2].iov_base = &request;
  parts[2].iov_len = sizeof(request);
  const unsigned int sequence =
      xcb_send_request(conn_, XCB_REQUEST_CHECKED, parts.data() + 2, &protocol);
  xcb_generic_error_t *raw_error = nullptr;
  const Reply<GetClientNamespaceReply> reply(static_cast<GetClientNamespaceReply *>(
      xcb_wait_for_reply(conn_, sequence, &raw_error)));
  const Reply<xcb_generic_error_t> error(raw_error);
  if (!reply || reply->is_server) return {};
  const std::size_t available = std::size_t{reply->length} * 4;
  const std::size_t size = std::min<std::size_t>(reply->name_length, available);
  const std::string name = make_utf8(reinterpret_cast<const char *>(reply.get() + 1), size);
  return name == kRootNamespace ? std::string() : name;
}

}  // namespace nexowm

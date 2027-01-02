// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "clipboard.hpp"

#include <NTK/Ntk.H>

#include <array>
#include <utility>

#include "file_work.hpp"

namespace nexo {

namespace {

constexpr std::uint8_t kBytes = 8, kLongs = 32;  // the formats of X11's properties
constexpr std::uint32_t kMostWords = 4 * 1024 * 1024;  // to read: 16 MiB of addresses

}  // namespace

FileClipboard::FileClipboard()
    : clipboard_(x_.atom("CLIPBOARD")),
      targets_(x_.atom("TARGETS")),
      files_target_(x_.atom("x-special/gnome-copied-files")),     // with "copy" or "cut"
      list_target_(x_.atom("text/uri-list")),
      cut_target_(x_.atom("application/x-kde-cutselection")),  // "1": the list was cut
      text_target_(x_.atom("UTF8_STRING")),
      property_(x_.atom("_NEXO_FILES")) {
  if (!x_.ok()) return;
  window_ = xcb_generate_id(x_.conn());
  xcb_create_window(x_.conn(), XCB_COPY_FROM_PARENT, window_, x_.root(), 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, 0, nullptr);
  xcb_flush(x_.conn());
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_readable, this);
}

FileClipboard::~FileClipboard() {
  if (window_ != XCB_WINDOW_NONE) Ntk::remove_fd(xcb_get_file_descriptor(x_.conn()));
}

void FileClipboard::put(Files files, bool cut) {
  if (!x_.ok() || files.empty()) return;
  ours_files_ = std::move(files);
  cut_ = cut;
  ours_ = true;
  xcb_set_selection_owner(x_.conn(), window_, clipboard_, XCB_CURRENT_TIME);
  xcb_flush(x_.conn());
  read_events();
}

void FileClipboard::clear() {
  if (!std::exchange(ours_, false)) return;
  ours_files_.clear();
  xcb_set_selection_owner(x_.conn(), XCB_WINDOW_NONE, clipboard_, XCB_CURRENT_TIME);
  xcb_flush(x_.conn());
}

void FileClipboard::take(std::function<void(const Files &, bool)> done) {
  if (!x_.ok()) return;
  read_events();  // somebody else may have it by now
  if (ours_) return done(Files(ours_files_), cut_);
  done_ = std::move(done);
  got_.clear();
  ask(files_target_);
}

void FileClipboard::ask(xcb_atom_t target) {
  xcb_convert_selection(x_.conn(), window_, clipboard_, target, property_, XCB_CURRENT_TIME);
  xcb_flush(x_.conn());
  read_events();
}

void FileClipboard::on_readable(int fd, void *data) {
  auto *self = static_cast<FileClipboard *>(data);
  self->read_events();
  if (!self->x_.ok()) Ntk::remove_fd(fd);  // the server has gone, or it would wake us forever
}

void FileClipboard::read_events() {
  while (const nde::Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) {
    constexpr std::uint8_t kType = 0x7f;  // without the mark of sent events
    // SAFETY of the casts: the type says which event the 32 bytes are.
    switch (event->response_type & kType) {
      case XCB_SELECTION_CLEAR: ours_ = false; break;
      case XCB_SELECTION_REQUEST:
        answer(*reinterpret_cast<const xcb_selection_request_event_t *>(event.get()));
        break;
      case XCB_SELECTION_NOTIFY:
        received(*reinterpret_cast<const xcb_selection_notify_event_t *>(event.get()));
        break;
      default: break;
    }
  }
}

std::string FileClipboard::text_of(xcb_atom_t target) const {
  if (target == cut_target_) return cut_ ? "1" : "0";
  std::string out = target == files_target_ ? (cut_ ? "cut" : "copy") : "";
  for (const auto &file : ours_files_) {
    if (target == list_target_) out += nde::file_address(file) + "\r\n";
    else if (target == files_target_) out += "\n" + nde::file_address(file);
    else out += (out.empty() ? "" : "\n") + file.string();
  }
  return out;
}

void FileClipboard::answer(const xcb_selection_request_event_t &request) {
  xcb_selection_notify_event_t reply{};
  reply.response_type = XCB_SELECTION_NOTIFY;
  reply.requestor = request.requestor;
  reply.selection = request.selection;
  reply.target = request.target;
  reply.time = request.time;
  reply.property = XCB_ATOM_NONE;  // refused
  const xcb_atom_t to = request.property != XCB_ATOM_NONE ? request.property : request.target;  // old programs
  const std::array<xcb_atom_t, 5> known{targets_, files_target_, list_target_, cut_target_, text_target_};
  if (ours_ && request.target == targets_) {
    xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, to, XCB_ATOM_ATOM, kLongs,
                        static_cast<std::uint32_t>(known.size()), known.data());
    reply.property = to;
  } else if (ours_ && (request.target == files_target_ || request.target == list_target_ ||
                       request.target == cut_target_ || request.target == text_target_)) {
    const std::string text = text_of(request.target);
    constexpr std::size_t kHeader = 64;  // of the request, generously
    const std::size_t most = std::size_t{xcb_get_maximum_request_length(x_.conn())} * 4;
    if (text.size() + kHeader < most) {  // tens of thousands of files; more would need INCR
      xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, to, request.target, kBytes,
                          static_cast<std::uint32_t>(text.size()), text.data());
      reply.property = to;
    }
  }
  xcb_send_event(x_.conn(), 0, request.requestor, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&reply));
  xcb_flush(x_.conn());
}

void FileClipboard::received(const xcb_selection_notify_event_t &event) {
  if (!done_) return;
  std::string text;
  if (event.property != XCB_ATOM_NONE) {
    const nde::Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
        x_.conn(), xcb_get_property(x_.conn(), 1, window_, property_, XCB_ATOM_ANY, 0, kMostWords), nullptr));
    if (reply && reply->format == kBytes)
      text.assign(static_cast<const char *>(xcb_get_property_value(reply.get())),
                  static_cast<std::size_t>(xcb_get_property_value_length(reply.get())));
  }
  if (event.target == files_target_) {
    got_ = nde::files_from_addresses(text);
    if (got_.empty()) return ask(list_target_);
    return std::exchange(done_, nullptr)(got_, text.starts_with("cut"));
  }
  if (event.target == list_target_) {
    got_ = nde::files_from_addresses(text);
    if (!got_.empty()) return ask(cut_target_);
  }
  std::exchange(done_, nullptr)(got_, event.target == cut_target_ && text.starts_with('1'));
}

}  // namespace nexo

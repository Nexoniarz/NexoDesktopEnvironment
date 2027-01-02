// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "keeper.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace nde {

namespace {

constexpr std::uint8_t kLongs = 32;  // the format of X11's properties
constexpr std::size_t kMost = std::size_t{64} * 1024 * 1024;  // bytes, of all kinds together
constexpr std::uint32_t kMostTargets = 256;
constexpr auto kPatience = std::chrono::seconds(3);  // for each part
constexpr std::size_t kMostSending = 32, kMostWaiting = 32;

// Taken from every program: what people copy between programs. More would make some of them work
// a lot for each copy, such as an office program that draws a table as a picture.
constexpr std::array<const char *, 8> kTexts{"UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "text/html",
                                             "text/uri-list", "x-special/gnome-copied-files",
                                             "application/x-kde-cutselection", "STRING"};
constexpr const char *kPicture = "image/png";  // only if there is no text

}  // namespace

Keeper::Keeper()
    : clipboard_(x_.atom("CLIPBOARD")),
      manager_selection_(x_.atom("CLIPBOARD_MANAGER")),
      targets_(x_.atom("TARGETS")),
      multiple_(x_.atom("MULTIPLE")),
      timestamp_(x_.atom("TIMESTAMP")),
      save_targets_(x_.atom("SAVE_TARGETS")),
      incr_(x_.atom("INCR")),
      null_(x_.atom("NULL")),
      secret_(x_.atom("x-kde-passwordManagerHint")) {
  if (!x_.ok()) return;
  const Reply<xcb_get_selection_owner_reply_t> other(xcb_get_selection_owner_reply(
      x_.conn(), xcb_get_selection_owner(x_.conn(), manager_selection_), nullptr));
  if (!other || other->owner != XCB_WINDOW_NONE) return;
  const xcb_query_extension_reply_t *fixes = xcb_get_extension_data(x_.conn(), &xcb_xfixes_id);
  if (!fixes || !fixes->present) return;
  const Reply<xcb_xfixes_query_version_reply_t> version(xcb_xfixes_query_version_reply(
      x_.conn(), xcb_xfixes_query_version(x_.conn(), XCB_XFIXES_MAJOR_VERSION, XCB_XFIXES_MINOR_VERSION), nullptr));
  if (!version) return;
  fixes_event_ = fixes->first_event;
  window_ = xcb_generate_id(x_.conn());
  const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_create_window(x_.conn(), XCB_COPY_FROM_PARENT, window_, x_.root(), -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
  xcb_xfixes_select_selection_input(x_.conn(), window_, clipboard_,
                                    XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE);
  xcb_set_selection_owner(x_.conn(), window_, manager_selection_, XCB_CURRENT_TIME);
  const Reply<xcb_get_selection_owner_reply_t> owner(xcb_get_selection_owner_reply(
      x_.conn(), xcb_get_selection_owner(x_.conn(), manager_selection_), nullptr));
  manager_ = owner && owner->owner == window_;
  copy(XCB_CURRENT_TIME, false);  // of what was copied before we came
}

void Keeper::work() {
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) handle(*event);
  const auto now = Clock::now();
  if (copying_ && copying_->give_up <= now) ask_next();
  std::erase_if(sending_, [now](const Sending &s) { return s.give_up <= now; });
  xcb_flush(x_.conn());
}

int Keeper::time_to_wait() const {
  std::optional<Clock::time_point> next;
  if (copying_) next = copying_->give_up;
  for (const Sending &s : sending_)
    if (!next || s.give_up < *next) next = s.give_up;
  if (!next) return -1;
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(*next - Clock::now());
  return static_cast<int>(std::max<std::chrono::milliseconds::rep>(left.count(), 0));
}

void Keeper::handle(const xcb_generic_event_t &event) {
  constexpr std::uint8_t kType = 0x7f;  // without the mark of sent events
  const std::uint8_t type = event.response_type & kType;
  // SAFETY of the casts: the type says which event the 32 bytes are.
  if (type == fixes_event_ + XCB_XFIXES_SELECTION_NOTIFY)
    return on_owner(reinterpret_cast<const xcb_xfixes_selection_notify_event_t &>(event));
  switch (type) {
    case XCB_SELECTION_REQUEST: return on_request(reinterpret_cast<const xcb_selection_request_event_t &>(event));
    case XCB_SELECTION_NOTIFY: return on_part(reinterpret_cast<const xcb_selection_notify_event_t &>(event));
    case XCB_PROPERTY_NOTIFY: return on_property(reinterpret_cast<const xcb_property_notify_event_t &>(event));
    case XCB_SELECTION_CLEAR: {
      const auto &e = reinterpret_cast<const xcb_selection_clear_event_t &>(event);
      if (e.selection == clipboard_) ours_ = false;
      if (e.selection == manager_selection_) manager_ = false;
      return;
    }
    default: return;
  }
}

void Keeper::on_owner(const xcb_xfixes_selection_notify_event_t &event) {
  if (event.selection != clipboard_ || event.owner == window_) return;
  if (event.owner != XCB_WINDOW_NONE) return copy(event.selection_timestamp, false);
  copying_.reset();
  // Emptied on purpose, as password managers do: then it is to be gone.
  if (event.subtype == XCB_XFIXES_SELECTION_EVENT_SET_SELECTION_OWNER) {
    if (on_emptied_) on_emptied_(kept_);
    kept_.clear();
  }
  if (!kept_.empty()) {
    since_ = event.timestamp;
    xcb_set_selection_owner(x_.conn(), window_, clipboard_, since_);
    ours_ = true;
  }
}

bool Keeper::offer(const Items &items, xcb_timestamp_t time) {
  if (items.empty()) return false;
  xcb_set_selection_owner(x_.conn(), window_, clipboard_, time);
  const Reply<xcb_get_selection_owner_reply_t> owner(
      xcb_get_selection_owner_reply(x_.conn(), xcb_get_selection_owner(x_.conn(), clipboard_), nullptr));
  if (!owner || owner->owner != window_) return false;  // something newer is there
  copying_.reset();
  secret_now_ = false;
  kept_ = items;
  since_ = time;
  ours_ = true;
  return true;
}

Targets Keeper::targets() const {
  return {.texts = {x_.atom("UTF8_STRING"), x_.atom("text/plain;charset=utf-8"), x_.atom("text/plain")},
          .files = x_.atom("text/uri-list"),
          .picture = x_.atom(kPicture)};
}

// --- taking a copy ------------------------------------------------------------------

void Keeper::copy(xcb_timestamp_t time, bool everything) {
  kept_.clear();
  secret_now_ = false;
  copying_ = Copying{};
  copying_->time = time;
  copying_->everything = everything;
  copying_->left.push_back(targets_);
  ask_next();
}

void Keeper::ask_next() {
  Copying &c = *copying_;
  if (c.left.empty()) return copied();
  c.now = Item{.target = c.left.front(), .type = XCB_ATOM_NONE, .format = 8, .bytes = {}};
  c.left.pop_front();
  c.in_pieces = false;
  // Another one each time: a late answer to an earlier question doesn't get mixed up with this one.
  constexpr unsigned kNames = 64;
  number_ = (number_ + 1) % kNames;
  c.property = x_.atom(("_NEXO_COPY_" + std::to_string(number_)).c_str());
  c.give_up = Clock::now() + kPatience;
  xcb_delete_property(x_.conn(), window_, c.property);
  xcb_convert_selection(x_.conn(), window_, clipboard_, c.now.target, c.property, c.time);
}

void Keeper::on_part(const xcb_selection_notify_event_t &event) {
  if (!copying_ || copying_->in_pieces || event.selection != clipboard_ || event.target != copying_->now.target) return;
  if (event.property == XCB_ATOM_NONE) return ask_next();  // refused
  if (event.property != copying_->property) return;
  bool pieces = false;
  const bool good = read_property(pieces);
  if (pieces) {
    copying_->in_pieces = true;
    return;
  }
  if (good && copying_->now.target == targets_) choose_targets();
  else if (good) kept_.push_back(std::make_shared<const Item>(std::move(copying_->now)));
  ask_next();
}

bool Keeper::read_property(bool &pieces) {
  Copying &c = *copying_;
  constexpr std::uint32_t kWord = 4;
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      x_.conn(), xcb_get_property(x_.conn(), 1, window_, c.property, XCB_ATOM_ANY, 0, kMost / kWord), nullptr));
  if (!reply || reply->type == XCB_ATOM_NONE || reply->bytes_after != 0) return false;
  pieces = !c.in_pieces && reply->type == incr_;
  if (pieces) return true;
  const auto *data = static_cast<const std::uint8_t *>(xcb_get_property_value(reply.get()));
  const auto length = static_cast<std::size_t>(xcb_get_property_value_length(reply.get()));
  if (size() + c.now.bytes.size() + length > kMost) return false;
  c.now.type = reply->type;
  c.now.format = reply->format;
  c.now.bytes.insert(c.now.bytes.end(), data, data + length);
  return true;
}

void Keeper::on_property(const xcb_property_notify_event_t &event) {
  if (event.window == window_) {
    if (!copying_ || !copying_->in_pieces || event.atom != copying_->property || event.state != XCB_PROPERTY_NEW_VALUE) return;
    const std::size_t before = copying_->now.bytes.size();
    bool pieces = false;
    if (!read_property(pieces)) return ask_next();
    copying_->give_up = Clock::now() + kPatience;
    if (copying_->now.bytes.size() != before) return;
    kept_.push_back(std::make_shared<const Item>(std::move(copying_->now)));  // an empty piece is the end
    return ask_next();
  }
  if (event.state != XCB_PROPERTY_DELETE) return;
  const auto it = std::ranges::find_if(sending_, [&event](const Sending &s) { return s.to == event.window && s.property == event.atom; });
  if (it == sending_.end()) return;
  const bool last = it->sent == it->item->bytes.size();
  send_piece(*it);
  if (last) sending_.erase(it);
}

// From the list of what there is, which has just come.
void Keeper::choose_targets() {
  Copying &c = *copying_;
  std::vector<xcb_atom_t> there;
  if (c.now.format != kLongs) return;
  for (std::size_t i = 0; i + sizeof(xcb_atom_t) <= c.now.bytes.size() && there.size() < kMostTargets; i += sizeof(xcb_atom_t)) {
    xcb_atom_t atom = XCB_ATOM_NONE;
    std::copy_n(c.now.bytes.begin() + static_cast<std::ptrdiff_t>(i), sizeof atom, reinterpret_cast<std::uint8_t *>(&atom));
    there.push_back(atom);
  }
  const auto has = [&there](xcb_atom_t atom) { return std::ranges::find(there, atom) != there.end(); };
  secret_now_ = has(secret_);
  if (secret_now_) return;
  if (c.everything) {
    const xcb_atom_t remove = x_.atom("DELETE");
    for (const xcb_atom_t atom : there)
      if (atom != XCB_ATOM_NONE && atom != targets_ && atom != multiple_ && atom != timestamp_ && atom != save_targets_ && atom != remove)
        c.left.push_back(atom);
    return;
  }
  for (const char *name : kTexts)
    if (const xcb_atom_t atom = x_.atom(name); has(atom)) c.left.push_back(atom);
  if (const xcb_atom_t picture = x_.atom(kPicture); c.left.empty() && has(picture)) c.left.push_back(picture);
}

void Keeper::copied() {
  copying_.reset();
  if (on_copied_ && !kept_.empty()) on_copied_(kept_);
  for (const auto &request : std::exchange(waiting_, {})) {
    if (kept_.empty()) {
      answer(request, XCB_ATOM_NONE);
      continue;
    }
    xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, request.property, null_, kLongs, 0, nullptr);
    answer(request, request.property);
  }
}

std::size_t Keeper::size() const {
  std::size_t sum = 0;
  for (const auto &item : kept_) sum += item->bytes.size();
  return sum;
}

// --- handing it out -------------------------------------------------------------------

void Keeper::on_request(const xcb_selection_request_event_t &request) {
  const xcb_atom_t property = request.property != XCB_ATOM_NONE ? request.property : request.target;  // old programs
  if (request.selection == manager_selection_) {
    if (request.target == save_targets_ && request.property != XCB_ATOM_NONE && !secret_now_ && !ours_ &&
        waiting_.size() < kMostWaiting) {
      waiting_.push_back(request);  // it wants to end, and waits until we have everything
      return copy(XCB_CURRENT_TIME, true);
    }
    if (request.target == targets_) {
      const std::array<xcb_atom_t, 2> known{targets_, save_targets_};
      xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_ATOM, kLongs, known.size(), known.data());
      return answer(request, property);
    }
    return answer(request, XCB_ATOM_NONE);
  }
  answer(request, ours_ && request.selection == clipboard_ && hand_out(request, property) ? property : static_cast<xcb_atom_t>(XCB_ATOM_NONE));
}

bool Keeper::hand_out(const xcb_selection_request_event_t &request, xcb_atom_t property) {
  if (request.target == targets_) {
    std::vector<xcb_atom_t> known{targets_, timestamp_};
    for (const auto &item : kept_) known.push_back(item->target);
    xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_ATOM, kLongs,
                        static_cast<std::uint32_t>(known.size()), known.data());
    return true;
  }
  if (request.target == timestamp_) {
    xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, property, XCB_ATOM_INTEGER, kLongs, 1, &since_);
    return true;
  }
  const auto it = std::ranges::find(kept_, request.target, &Item::target);
  if (it == kept_.end()) return false;
  const Item &item = **it;
  if (item.bytes.size() <= largest_piece()) {
    xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, property, item.type, item.format,
                        static_cast<std::uint32_t>(item.bytes.size() / (item.format / 8U)), item.bytes.data());
    return true;
  }
  if (sending_.size() >= kMostSending) return false;
  const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;  // it takes each piece away when it has read it
  xcb_change_window_attributes(x_.conn(), request.requestor, XCB_CW_EVENT_MASK, &events);
  const auto size = static_cast<std::uint32_t>(item.bytes.size());
  xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, request.requestor, property, incr_, kLongs, 1, &size);
  sending_.push_back({.to = request.requestor, .property = property, .item = *it, .sent = 0, .give_up = Clock::now() + kPatience});
  return true;
}

void Keeper::send_piece(Sending &sending) {
  const Item &item = *sending.item;
  const std::size_t length = std::min(item.bytes.size() - sending.sent, largest_piece());
  xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, sending.to, sending.property, item.type, item.format,
                      static_cast<std::uint32_t>(length / (item.format / 8U)), item.bytes.data() + sending.sent);
  sending.sent += length;
  sending.give_up = Clock::now() + kPatience;
}

std::size_t Keeper::largest_piece() const {
  constexpr std::size_t kUsual = 256 * 1024;  // others wait while one request is read
  constexpr std::size_t kHeader = 64, kWord = 4;
  return std::min(kUsual, std::size_t{xcb_get_maximum_request_length(x_.conn())} * kWord - kHeader);
}

void Keeper::answer(const xcb_selection_request_event_t &request, xcb_atom_t property) const {
  xcb_selection_notify_event_t reply{};
  reply.response_type = XCB_SELECTION_NOTIFY;
  reply.requestor = request.requestor;
  reply.selection = request.selection;
  reply.target = request.target;
  reply.time = request.time;
  reply.property = property;
  xcb_send_event(x_.conn(), 0, request.requestor, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&reply));
}

}  // namespace nde

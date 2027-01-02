// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "tray_items.hpp"

#include <NTK/N_Icon.H>
#include <unistd.h>

#include <algorithm>
#include <array>

namespace nde {

namespace {

constexpr const char *kWatcher = "org.kde.StatusNotifierWatcher";
constexpr const char *kWatcherPath = "/StatusNotifierWatcher";
constexpr const char *kItem = "org.kde.StatusNotifierItem";
constexpr const char *kItemPath = "/StatusNotifierItem";
constexpr const char *kMenu = "com.canonical.dbusmenu";
constexpr const char *kProperties = "org.freedesktop.DBus.Properties";

constexpr std::size_t kMaxItems = 64;
constexpr int kMaxSide = 512;
constexpr int kWantedSide = 32;
constexpr int kMaxMenuDepth = 6;
constexpr std::size_t kMaxMenuEntries = 500;

// a(iiay): width, height, ARGB in network byte order, for each size.
IconPixels read_pixmaps(DBusMessageIter *value) {
  if (dbus_message_iter_get_arg_type(value) != DBUS_TYPE_ARRAY) return {};
  IconPixels best;
  DBusMessageIter list;
  for (dbus_message_iter_recurse(value, &list);
       dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&list)) {
    DBusMessageIter it, bytes;
    dbus_message_iter_recurse(&list, &it);
    const int width = read_basic<dbus_int32_t>(&it, DBUS_TYPE_INT32).value_or(0);
    dbus_message_iter_next(&it);
    const int height = read_basic<dbus_int32_t>(&it, DBUS_TYPE_INT32).value_or(0);
    dbus_message_iter_next(&it);
    if (width < 1 || height < 1 || width > kMaxSide || height > kMaxSide ||
        dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY ||
        dbus_message_iter_get_element_type(&it) != DBUS_TYPE_BYTE)
      continue;
    dbus_message_iter_recurse(&it, &bytes);
    const unsigned char *data = nullptr;
    int size = 0;
    dbus_message_iter_get_fixed_array(&bytes, &data, &size);
    if (!data || size < width * height * 4) continue;
    // The smallest that is large enough, else the largest.
    const bool better = best.width == 0 || (best.width < kWantedSide ? width > best.width
                                                                     : width >= kWantedSide &&
                                                                           width < best.width);
    if (!better) continue;
    best = {width, height, {}};
    best.pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int i = 0; i < width * height; ++i, data += 4)
      best.pixels.insert(best.pixels.end(), {data[1], data[2], data[3], data[0]});
  }
  return best;
}

// (sa(iiay)ss): icon, pictures, title, text.
std::string read_tooltip(DBusMessageIter *value) {
  if (dbus_message_iter_get_arg_type(value) != DBUS_TYPE_STRUCT) return {};
  DBusMessageIter it;
  dbus_message_iter_recurse(value, &it);
  dbus_message_iter_next(&it);
  dbus_message_iter_next(&it);
  return read_string(&it);
}

// "_File" marks a key for menus with a keyboard; "__" is one underscore.
std::string without_marks(const std::string &label) {
  std::string out;
  for (std::size_t i = 0; i < label.size(); ++i) {
    if (label[i] == '_' && (++i == label.size())) break;
    if (label[i] != '\n') out += label[i];
  }
  return out;
}

// (ia{sv}av): ID, properties, children.
TrayMenuEntry read_entry(DBusMessageIter *value, int depth, std::size_t &count) {
  TrayMenuEntry entry;
  if (dbus_message_iter_get_arg_type(value) != DBUS_TYPE_STRUCT) return entry;
  DBusMessageIter it, list;
  dbus_message_iter_recurse(value, &it);
  entry.id = read_basic<dbus_int32_t>(&it, DBUS_TYPE_INT32).value_or(0);
  dbus_message_iter_next(&it);
  bool visible = true;
  read_dict(&it, [&](const std::string &key, DBusMessageIter *v) {
    if (key == "label") entry.label = without_marks(read_string(v));
    else if (key == "icon-name") entry.icon = read_string(v);
    else if (key == "type") entry.separator = read_string(v) == "separator";
    else if (key == "enabled") entry.enabled = read_basic<dbus_bool_t>(v, DBUS_TYPE_BOOLEAN).value_or(1);
    else if (key == "visible") visible = read_basic<dbus_bool_t>(v, DBUS_TYPE_BOOLEAN).value_or(1);
    else if (key == "toggle-type") entry.can_check = !read_string(v).empty();
    else if (key == "toggle-state")
      entry.checked = read_basic<dbus_int32_t>(v, DBUS_TYPE_INT32).value_or(0) == 1;
  });
  if (!visible) entry.id = -1;
  dbus_message_iter_next(&it);
  if (depth >= kMaxMenuDepth || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY)
    return entry;
  for (dbus_message_iter_recurse(&it, &list);
       dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_VARIANT && ++count < kMaxMenuEntries;
       dbus_message_iter_next(&list)) {
    DBusMessageIter child;
    dbus_message_iter_recurse(&list, &child);
    TrayMenuEntry read = read_entry(&child, depth + 1, count);
    if (read.id >= 0) entry.children.push_back(std::move(read));
  }
  return entry;
}

}  // namespace

TrayItems::TrayItems(std::function<void()> changed)
    : changed_(std::move(changed)),
      bus_(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); }) {
  bus_.listen(std::string("type='signal',interface='") + kItem + "'");
  bus_.listen(std::string("type='signal',interface='") + kWatcher + "'");
  bus_.listen("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
              "member='NameOwnerChanged'");
  // Queued: should another desktop's watcher end, we take its place.
  watcher_ = bus_.request_name(kWatcher, 0) == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER;
  const std::string host = "org.kde.StatusNotifierHost-" + std::to_string(getpid());
  bus_.request_name(host.c_str(), 0);
  if (watcher_) {
    emit("StatusNotifierHostRegistered", "");
  } else {
    Message m = method_call(kWatcher, kWatcherPath, kWatcher, "RegisterStatusNotifierHost");
    const char *name = host.c_str();
    if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &name, DBUS_TYPE_INVALID);
    bus_.call(std::move(m), [](DBusMessage *) {});
    read_watcher();
  }
  bus_.dispatch();
}

void TrayItems::read_watcher() {
  Message m = method_call(kWatcher, kWatcherPath, kProperties, "Get");
  const char *interface = kWatcher, *property = "RegisteredStatusNotifierItems";
  if (m)
    dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_STRING, &property,
                             DBUS_TYPE_INVALID);
  bus_.call(std::move(m), [this](DBusMessage *answer) {
    DBusMessageIter it, value, list;
    if (!answer || !dbus_message_iter_init(answer, &it) ||
        dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_VARIANT)
      return;
    dbus_message_iter_recurse(&it, &value);
    if (dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_ARRAY) return;
    for (dbus_message_iter_recurse(&value, &list);
         dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING; dbus_message_iter_next(&list))
      add(read_string(&list));
  });
}

bool TrayItems::handle(DBusMessage *m) {
  if (dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) {
    DBusMessageIter it;
    if (!dbus_message_iter_init(m, &it)) return false;
    const std::string name = read_string(&it);
    dbus_message_iter_next(&it);
    dbus_message_iter_next(&it);
    if (read_string(&it).empty()) remove_service(name);
    return false;
  }
  if (dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameAcquired")) {
    DBusMessageIter it;
    if (!watcher_ && dbus_message_iter_init(m, &it) && read_string(&it) == kWatcher) {
      watcher_ = true;
      emit("StatusNotifierHostRegistered", "");  // programs register again
    }
    return false;
  }
  if (!watcher_ && dbus_message_is_signal(m, kWatcher, "StatusNotifierItemRegistered")) {
    DBusMessageIter it;
    if (dbus_message_iter_init(m, &it)) add(read_string(&it));
    return true;
  }
  const char *sender = dbus_message_get_sender(m), *path = dbus_message_get_path(m);
  if (dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_SIGNAL && dbus_message_has_interface(m, kItem) &&
      sender && path) {
    for (const Item &item : items_)
      // A name such as "org.kde.x" says nothing about who the sender is.
      if (item->path == path && (item->service == sender || item->service[0] != ':'))
        refresh(item);
    return true;
  }
  return dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_CALL &&
         dbus_message_has_path(m, kWatcherPath) && handle_watcher(m);
}

bool TrayItems::handle_watcher(DBusMessage *m) {
  const auto answer = [&](const std::function<void(DBusMessageIter *)> &fill) {
    Message reply(dbus_message_new_method_return(m));
    if (!reply) return;
    DBusMessageIter it;
    dbus_message_iter_init_append(reply.get(), &it);
    fill(&it);
    bus_.send(std::move(reply));
  };
  const auto nothing = [](DBusMessageIter *) {};
  if (dbus_message_is_method_call(m, kWatcher, "RegisterStatusNotifierItem")) {
    DBusMessageIter it;
    // Either the name of the program, or the path of the item.
    const char *sender = dbus_message_get_sender(m);
    if (dbus_message_iter_init(m, &it) && sender) {
      const std::string name = read_string(&it);
      const std::string whole = sender + (name.starts_with('/') ? name : std::string(kItemPath));
      add(whole);
      emit("StatusNotifierItemRegistered", whole);
    }
    answer(nothing);
    return true;
  }
  if (dbus_message_is_method_call(m, kWatcher, "RegisterStatusNotifierHost")) {
    answer(nothing);
    return true;
  }

  const auto append = [this](DBusMessageIter *it, const std::string &name) {
    DBusMessageIter variant, list;
    if (name == "RegisteredStatusNotifierItems") {
      dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "as", &variant);
      dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "s", &list);
      for (const Item &item : items_) {
        const std::string whole = item->service + item->path;
        const char *text = whole.c_str();
        dbus_message_iter_append_basic(&list, DBUS_TYPE_STRING, &text);
      }
      dbus_message_iter_close_container(&variant, &list);
    } else if (name == "IsStatusNotifierHostRegistered") {
      const dbus_bool_t yes = TRUE;
      dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "b", &variant);
      dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &yes);
    } else {
      const dbus_int32_t version = 0;
      dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "i", &variant);
      dbus_message_iter_append_basic(&variant, DBUS_TYPE_INT32, &version);
    }
    dbus_message_iter_close_container(it, &variant);
  };
  if (dbus_message_is_method_call(m, kProperties, "Get")) {
    DBusMessageIter it;
    std::string name;
    if (dbus_message_iter_init(m, &it) && dbus_message_iter_next(&it)) name = read_string(&it);
    answer([&](DBusMessageIter *out) { append(out, name); });
    return true;
  }
  if (dbus_message_is_method_call(m, kProperties, "GetAll")) {
    answer([&](DBusMessageIter *out) {
      DBusMessageIter dict, entry;
      dbus_message_iter_open_container(out, DBUS_TYPE_ARRAY, "{sv}", &dict);
      for (const char *name :
           {"RegisteredStatusNotifierItems", "IsStatusNotifierHostRegistered", "ProtocolVersion"}) {
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
        append(&entry, name);
        dbus_message_iter_close_container(&dict, &entry);
      }
      dbus_message_iter_close_container(out, &dict);
    });
    return true;
  }
  return false;
}

void TrayItems::emit(const char *signal, const std::string &name) {
  Message m(dbus_message_new_signal(kWatcherPath, kWatcher, signal));
  const char *text = name.c_str();
  if (m && !name.empty())
    dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
  bus_.send(std::move(m));
}

void TrayItems::add(const std::string &name) {
  const auto slash = name.find('/');
  auto item = std::make_shared<TrayItem>();
  item->service = name.substr(0, slash);
  item->path = slash == std::string::npos ? kItemPath : name.substr(slash);
  if (items_.size() >= kMaxItems || !valid_target(item->service, item->path)) return;
  if (std::ranges::any_of(items_, [&](const Item &i) {
        return i->service == item->service && i->path == item->path;
      }))
    return;
  items_.push_back(item);
  refresh(item);
}

void TrayItems::remove_service(const std::string &service) {
  std::vector<std::string> gone;
  for (const Item &item : items_)
    if (item->service == service) gone.push_back(item->service + item->path);
  if (gone.empty()) return;
  std::erase_if(items_, [&](const Item &item) { return item->service == service; });
  if (watcher_)
    for (const std::string &name : gone) emit("StatusNotifierItemUnregistered", name);
  changed_();
}

void TrayItems::refresh(const Item &item) {
  Message m = method_call(item->service, item->path, kProperties, "GetAll");
  const char *interface = kItem;
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID);
  bus_.call(std::move(m), [this, weak = std::weak_ptr(item)](DBusMessage *answer) {
    const Item now = weak.lock();
    if (!now || !answer) return;
    read(*now, answer);
    changed_();
  });
}

void TrayItems::read(TrayItem &item, DBusMessage *answer) {
  DBusMessageIter it;
  if (!dbus_message_iter_init(answer, &it)) return;
  TrayItem n;
  n.service = item.service;
  n.path = item.path;
  n.ready = true;
  std::string attention_icon, folder;
  IconPixels attention_pixels;
  read_dict(&it, [&](const std::string &key, DBusMessageIter *v) {
    if (key == "Title") n.title = read_string(v);
    else if (key == "ToolTip") n.tooltip = read_tooltip(v);
    else if (key == "IconName") n.icon = read_string(v);
    else if (key == "IconPixmap") n.pixels = read_pixmaps(v);
    else if (key == "AttentionIconName") attention_icon = read_string(v);
    else if (key == "AttentionIconPixmap") attention_pixels = read_pixmaps(v);
    else if (key == "IconThemePath") folder = read_string(v);
    else if (key == "Menu") n.menu = read_string(v);
    else if (key == "ItemIsMenu")
      n.only_menu = read_basic<dbus_bool_t>(v, DBUS_TYPE_BOOLEAN).value_or(0) != 0;
    else if (key == "Status") {
      const std::string status = read_string(v);
      n.passive = status == "Passive";
      n.attention = status == "NeedsAttention";
    }
  });
  if (n.attention && (!attention_icon.empty() || !attention_pixels.pixels.empty())) {
    n.icon = attention_icon;
    n.pixels = std::move(attention_pixels);
  }
  if (n.menu == "/NO_DBUSMENU") n.menu.clear();  // how KDE's library says it has none
  if (folder.starts_with('/')) {
    static std::set<std::string> known;
    if (known.insert(folder).second) N_Icon::add_folder(folder.c_str());
  }
  item = std::move(n);
}

void TrayItems::click(const Item &item, Click click, int x, int y,
                      std::function<void()> open_menu) {
  if (click == Click::Left && item->only_menu && !item->menu.empty()) return open_menu();
  Message m = method_call(item->service, item->path, kItem,
                          click == Click::Left ? "Activate" : "SecondaryActivate");
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_INT32, &x, DBUS_TYPE_INT32, &y, DBUS_TYPE_INVALID);
  bus_.call(std::move(m), [weak = std::weak_ptr(item), click, open_menu](DBusMessage *answer) {
    const Item now = weak.lock();
    // libappindicator has no Activate, only a menu.
    if (!answer && now && click == Click::Left && !now->menu.empty()) open_menu();
  });
}

void TrayItems::scroll(const Item &item, int steps, bool horizontal) {
  Message m = method_call(item->service, item->path, kItem, "Scroll");
  const char *direction = horizontal ? "horizontal" : "vertical";
  if (m)
    dbus_message_append_args(m.get(), DBUS_TYPE_INT32, &steps, DBUS_TYPE_STRING, &direction,
                             DBUS_TYPE_INVALID);
  bus_.call(std::move(m), [](DBusMessage *) {});
}

void TrayItems::ask_for_menu(const Item &item, int x, int y) {
  Message m = method_call(item->service, item->path, kItem, "ContextMenu");
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_INT32, &x, DBUS_TYPE_INT32, &y, DBUS_TYPE_INVALID);
  bus_.call(std::move(m), [](DBusMessage *) {});
}

void TrayItems::load_menu(const Item &item,
                          std::function<void(std::vector<TrayMenuEntry>)> done) {
  // Many programs fill their menu only now.
  Message about = method_call(item->service, item->menu, kMenu, "AboutToShow");
  const dbus_int32_t root = 0;
  if (about) dbus_message_append_args(about.get(), DBUS_TYPE_INT32, &root, DBUS_TYPE_INVALID);
  bus_.call(std::move(about), [this, weak = std::weak_ptr(item), done](DBusMessage *) {
    const Item now = weak.lock();
    if (!now) return;
    Message m = method_call(now->service, now->menu, kMenu, "GetLayout");
    const dbus_int32_t parent = 0, whole = -1;
    if (m) {
      DBusMessageIter it, names;
      dbus_message_iter_init_append(m.get(), &it);
      dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &parent);
      dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &whole);
      dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &names);  // all properties
      dbus_message_iter_close_container(&it, &names);
    }
    bus_.call(std::move(m), [this, weak, done](DBusMessage *answer) {
      const Item still = weak.lock();
      DBusMessageIter it;
      if (!still || !answer || !dbus_message_iter_init(answer, &it) ||
          !dbus_message_iter_next(&it))
        return;
      std::size_t count = 0;
      TrayMenuEntry top = read_entry(&it, 0, count);
      menu_event(still, 0, "opened");
      done(std::move(top.children));
    });
  });
}

void TrayItems::choose(const Item &item, int entry) { menu_event(item, entry, "clicked"); }

void TrayItems::menu_event(const Item &item, int entry, const char *event) {
  Message m = method_call(item->service, item->menu, kMenu, "Event");
  if (m) {
    const dbus_int32_t id = entry, nothing = 0;
    const dbus_uint32_t time = 0;  // "now"
    DBusMessageIter it, variant;
    dbus_message_iter_init_append(m.get(), &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &id);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &event);
    dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, "i", &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_INT32, &nothing);
    dbus_message_iter_close_container(&it, &variant);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &time);
  }
  bus_.call(std::move(m), [](DBusMessage *) {});
}

}  // namespace nde

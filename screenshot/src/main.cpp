// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Pictures of the screen: into a file, on the clipboard, and a notification.
#include <NTK/N_PNG_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <array>
#include <charconv>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include "apps.hpp"
#include "area.hpp"
#include "clipboard.hpp"
#include "dbus.hpp"
#include "file_work.hpp"
#include "grab.hpp"
#include "i18n.hpp"
#include "mime.hpp"
#include "quit_signals.hpp"
#include "run_app.hpp"
#include "text.hpp"
#include "wallpaper_list.hpp"

namespace {

namespace fs = std::filesystem;

constexpr const char *kNotify = "org.freedesktop.Notifications", *kNotifyPath = "/org/freedesktop/Notifications";

bool running = true;

enum class What { Screen, Window, Part };

struct Options {
  What what = What::Screen;
  int delay = 0;  // seconds
  fs::path file;  // empty: a new one among the pictures
};

fs::path new_file() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  std::array<char, 32> time{};
  if (!localtime_r(&now, &local) || std::strftime(time.data(), time.size(), "%Y-%m-%d %H-%M-%S", &local) == 0) return {};
  // TRANSLATORS: the folder for pictures of the screen, inside of the one for pictures
  const fs::path pictures = nde::pictures_folder();
  if (pictures.empty()) return {};
  const fs::path folder = pictures / _("Screenshots");
  std::error_code error;
  fs::create_directories(folder, error);
  // TRANSLATORS: the name of a file; %s is the date and time
  const std::string name = nde::free_name(folder, nde::format(_("Screenshot %s.png"), std::string(time.data())));
  return error || name.empty() ? fs::path() : folder / name;
}

// Tells where the picture is; a click on that opens it.
class Notice {
 public:
  explicit Notice(const fs::path &file) : file_(file) {
    try {
      bus_ = std::make_unique<nde::DBus>(DBUS_BUS_SESSION, [this](DBusMessage *message) { return hear(message); });
    } catch (const std::runtime_error &error) {
      std::fprintf(stderr, "nexo-screenshot: no notification: %s\n", error.what());
      return;
    }
    bus_->listen(std::string("type='signal',sender='") + kNotify + "',interface='" + kNotify + "',member='ActionInvoked'");
    send();
  }

 private:
  void send() {
    nde::Message m = nde::method_call(kNotify, kNotifyPath, kNotify, "Notify");
    if (!m) return;
    const std::string shown = nde::printable(file_.filename().string()), place = nde::file_address(file_);
    const char *app = "nexo-screenshot", *icon = "applets-screenshooter", *title = _("Picture of the screen"), *body = shown.c_str();
    const dbus_uint32_t replaces = 0;
    const dbus_int32_t as_usual = -1;
    DBusMessageIter it, array, entry, variant;
    dbus_message_iter_init_append(m.get(), &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &app);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &replaces);
    for (const char **text : {&icon, &title, &body}) dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, text);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &array);
    const char *action = "default", *label = _("Open");
    for (const char **text : {&action, &label}) dbus_message_iter_append_basic(&array, DBUS_TYPE_STRING, text);
    dbus_message_iter_close_container(&it, &array);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &array);
    dbus_message_iter_open_container(&array, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    const char *hint = "image-path", *address = place.c_str();
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &hint);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &address);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(&array, &entry);
    dbus_message_iter_close_container(&it, &array);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &as_usual);
    bus_->call(std::move(m), [this](DBusMessage *answer) {
      DBusMessageIter number;
      if (answer && dbus_message_iter_init(answer, &number)) id_ = nde::read_basic<dbus_uint32_t>(&number, DBUS_TYPE_UINT32);
    });
  }

  bool hear(DBusMessage *message) {
    if (!dbus_message_is_signal(message, kNotify, "ActionInvoked")) return false;
    dbus_uint32_t id = 0;
    const char *action = nullptr;
    if (dbus_message_get_args(message, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_STRING, &action, DBUS_TYPE_INVALID) && id_ == id) {
      nde::Apps apps;
      apps.load(nde::data_folders(), nde::AppContext::from_environment());
      nde::open_file(apps, file_, "image/png");
    }
    return true;
  }

  const fs::path file_;
  std::optional<dbus_uint32_t> id_;
  std::unique_ptr<nde::DBus> bus_;
};

int take(const Options &options) {
  if (options.delay > 0) std::this_thread::sleep_for(std::chrono::seconds(options.delay));
  std::optional<nde::Shot> shot = nde::grab_screen();
  if (!shot) {
    std::fputs(_("nexo-screenshot: the X server doesn't give a picture of the screen\n"), stderr);
    return 1;
  }
  std::optional<nde::Area> area = nde::Area{0, 0, shot->w, shot->h};
  if (options.what == What::Window) {
    area = nde::active_window();
    if (!area) std::fputs(_("nexo-screenshot: there is no active window\n"), stderr);
  } else if (options.what == What::Part) {
    area = nde::AreaWindow(*shot).choose();
  }
  if (!area) return 1;
  const nde::Shot picture = nde::cut(*shot, *area);
  shot.reset();  // it is large, and we may stay for long
  if (picture.w == 0 || picture.h == 0) return 1;
  const fs::path file = options.file.empty() ? new_file() : options.file;
  if (file.empty() || n_write_png(file.c_str(), picture.rgb.data(), picture.w, picture.h, 3) != 0) {
    std::fprintf(stderr, _("nexo-screenshot: cannot write %s\n"), file.c_str());
    return 1;
  }
  std::printf("%s\n", file.c_str());
  std::fflush(stdout);
  const Notice notice(file);
  std::ifstream in(file, std::ios::binary);
  const nde::PictureClipboard clipboard({std::istreambuf_iterator<char>(in), {}}, [] { running = false; });
  constexpr double kForever = 1e20;
  while (running && clipboard.ours()) Ntk::wait(kForever);
  return 0;
}

void print_help() {
  std::fputs(_("Usage: nexo-screenshot [OPTION]...\n"
               "Takes a picture of the screen, for a file and the clipboard.\n\n"
               "  --screen          the whole screen; without an option too\n"
               "  --window          the active window\n"
               "  --area            a part of the screen, chosen with the mouse\n"
               "  --delay=SECONDS   wait first, up to a minute\n"
               "  --output=FILE     write to FILE, not to a new one among the pictures\n"
               "  --version         show the version and exit\n"
               "  --help            show this help and exit\n"),
             stdout);
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2, kLongestDelay = 60;
  constexpr std::string_view kDelay = "--delay=", kOutput = "--output=";
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    bool good = true;
    if (arg == "--screen") options.what = What::Screen;
    else if (arg == "--window") options.what = What::Window;
    else if (arg == "--area") options.what = What::Part;
    else if (arg.starts_with(kDelay)) {
      const std::string_view number = arg.substr(kDelay.size());
      const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), options.delay);
      good = error == std::errc() && end == number.data() + number.size() && options.delay >= 0 && options.delay <= kLongestDelay;
    } else if (arg.starts_with(kOutput) && arg.size() > kOutput.size()) {
      options.file = arg.substr(kOutput.size());
    } else if (arg == "--version") {
      std::printf("nexo-screenshot %s\n", NDE_VERSION);
      return 0;
    } else if (arg == "--help") {
      print_help();
      return 0;
    } else {
      good = false;
    }
    if (!good) {
      std::fprintf(stderr, _("nexo-screenshot: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }
  if (!options.file.empty()) {
    std::error_code error;
    options.file = fs::absolute(options.file, error);
  }
  n_open_display();
  if (!nde::on_quit_signals([] { running = false; })) {
    std::fputs("nexo-screenshot: cannot set up signals\n", stderr);
    return 1;
  }
  return take(options);
}

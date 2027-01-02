// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Keeps what was copied when its program ends, and what was copied before.
#include <NTK/N_Image.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

#include "chooser.hpp"
#include "file_work.hpp"
#include "history.hpp"
#include "history_bus.hpp"
#include "i18n.hpp"
#include "keeper.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "settings_client.hpp"

namespace {

bool running = true;

void quit() {
  running = false;
  while (N_Window *window = Ntk::first_window()) window->hide();
}

int show_history() {
  if (nde::Chooser::close_other()) return 0;  // the same keys open and close it
  Ntk::lock();  // pictures are read in other threads
  n_register_images();
  N_Image::RGB_scaling(NTK_RGB_SCALING_BILINEAR);
  constexpr std::size_t kBiggestPicture = 256UL * 1024 * 1024;  // unpacked; a small file can claim any size
  N_RGB_Image::max_size(kBiggestPicture);
  nde::Chooser chooser;
  chooser.open();
  return Ntk::run();
}

// Where the files are, a line for each, in every format that programs take text in.
nde::Items locations_of(const nde::Item &files, const nde::Targets &targets) {
  std::string text;
  for (const auto &file : nde::files_from_addresses(std::string(files.bytes.begin(), files.bytes.end()))) {
    if (!text.empty()) text += '\n';
    text += file.string();
  }
  nde::Items out;
  if (text.empty()) return out;
  for (const xcb_atom_t target : targets.texts) {
    nde::Item item;
    item.target = item.type = target;
    item.bytes.assign(text.begin(), text.end());
    out.push_back(std::make_shared<const nde::Item>(std::move(item)));
  }
  return out;
}

// Milliseconds until something ends by itself, or -1.
int time_to_wait(const nde::Keeper &keeper, const nde::History &history) {
  int wait = keeper.time_to_wait();
  if (const auto end = history.next_end()) {
    constexpr std::chrono::milliseconds::rep kLongest = 3'600'000;
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(*end - nde::History::Clock::now()).count();
    const int until = static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(left, 0, kLongest));
    wait = wait < 0 ? until : std::min(wait, until);
  }
  return wait;
}

int keep() {
  nde::Keeper keeper;
  if (!keeper.ok()) {
    std::fputs(_("nexo-clipboard: there is no X server\n"), stderr);
    return 1;
  }
  if (!keeper.is_manager()) {
    std::fputs("nexo-clipboard: another program keeps the clipboard, or XFixes is missing\n", stderr);
    return 0;
  }
  nde::History history(keeper.targets());
  std::unique_ptr<nde::HistoryBus> bus;
  const auto tell = [&bus](bool changed) {
    if (changed && bus) bus->send_changed();
  };
  const auto offer = [&](const nde::Items &items, std::uint32_t time) {
    if (!keeper.offer(items, time)) return false;
    tell(history.add(items, nde::History::Clock::now()));
    return true;
  };
  try {
    bus = std::make_unique<nde::HistoryBus>(
        history, nde::HistoryBus::Handlers{.choose = [&](std::uint32_t id, std::uint32_t time) {
                                             const nde::Copy *copy = history.find(id);
                                             return copy && offer(nde::Items(copy->items), time);  // adding it again moves it
                                           },
                                           .choose_locations = [&](std::uint32_t id, std::uint32_t time) {
                                             const nde::Copy *copy = history.find(id);
                                             const nde::Item *files = copy ? copy->item(history.targets().files) : nullptr;
                                             return files && offer(locations_of(*files, history.targets()), time);
                                           },
                                           .forget = [&](std::uint32_t id) { tell(history.forget(id)); },
                                           .clear = [&] { tell(history.clear()); }});
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-clipboard: %s, so there is no history\n", error.what());
  }
  keeper.on_copied([&](const nde::Items &items) { tell(history.add(items, nde::History::Clock::now())); });
  keeper.on_emptied([&](const nde::Items &items) { tell(history.take_back(items)); });
  // Without the settings nobody has said that it may.
  std::unique_ptr<nde::SettingsClient> settings;
  settings = std::make_unique<nde::SettingsClient>([&] {
    if (!settings) return;
    const bool any = !history.all().empty();
    history.set(settings->on(nde::kClipboardHistory), std::chrono::minutes(settings->number(nde::kClipboardForget)));
    tell(any);
  });
  Ntk::add_fd(keeper.fd(), NTK_READ, [](int, void *) {}, nullptr);  // it only has to wake us
  while (running && keeper.ok() && keeper.is_manager()) {
    keeper.work();
    tell(history.expire(nde::History::Clock::now()));
    const int left = time_to_wait(keeper, history);
    constexpr double kSecond = 1000, kForever = 1e20;
    Ntk::wait(left < 0 ? kForever : left / kSecond);
  }
  Ntk::remove_fd(keeper.fd());
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  bool window = false;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-clipboard %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-clipboard [OPTION]\n"
                   "Keeps what was copied when the program it is from ends.\n\n"
                   "  --history    show what was copied before, to choose from\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    if (arg != "--history") {
      std::fprintf(stderr, _("nexo-clipboard: unknown option \"%s\"\n"), argv[1]);
      return kUsageError;
    }
    window = true;
  }
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-clipboard: cannot set up signals\n", stderr);
    return 1;
  }
  if (!window) nde::be_a_part_of_the_session("nexo-clipboard");
  return window ? show_history() : keep();
}

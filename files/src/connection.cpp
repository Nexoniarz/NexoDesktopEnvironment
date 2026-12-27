// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "connection.hpp"

#include <algorithm>
#include <cstdlib>
#include <system_error>
#include <utility>

#include "apps.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

// Its messages in one language, as we read them.
std::vector<std::string> gio(std::vector<std::string> arguments) {
  std::vector<std::string> out{"env", "LC_ALL=C.UTF-8", "gio"};
  std::ranges::move(arguments, std::back_inserter(out));
  return out;
}

std::string last_line(const std::string &text) {
  const auto end = text.find_last_not_of('\n');
  if (end == std::string::npos) return {};
  const auto start = text.rfind('\n', end);
  return text.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start + 1) + 1);
}

// "gio: smb://nas/x: Connection refused" without what the user knows already.
std::string reason(const nde::Command::Result &result, const std::string &address) {
  std::string text = last_line(result.errors);
  const std::string start = "gio: " + address + ": ";
  if (text.starts_with(start)) text.erase(0, start.size());
  return text.empty() ? "gio" : text;
}

}  // namespace

Connection::Connection(std::string address, Questions questions,
                       std::function<void(const fs::path &, const std::string &)> done)
    : address_(std::move(address)), questions_(std::move(questions)), done_(std::move(done)) {
  ask_where(false);  // it may be connected already
}

void Connection::ask_where(bool connected) {
  command_ = std::make_unique<nde::Command>(gio({"info", address_}), nullptr, [this, connected](const nde::Command::Result &r) {
    constexpr std::string_view kStart = "local path: ";
    const auto at = r.output.find(kStart);
    if (at != std::string::npos) {
      const auto start = at + kStart.size();
      return end(r.output.substr(start, r.output.find('\n', start) - start), {});
    }
    if (!connected) return connect();
    end({}, r.worked ? "gvfsd-fuse?" : reason(r, address_));
  });
}

void Connection::connect() {
  command_ = std::make_unique<nde::Command>(gio({"mount", address_}), [this](std::string &text) { hear(text); },
                                       [this](const nde::Command::Result &r) {
                                         if (given_up_) return end({}, {});
                                         if (r.worked || r.errors.find("already mounted") != std::string::npos)
                                           return ask_where(true);
                                         end({}, reason(r, address_));
                                       });
}

// It asks one thing after the other; the user gets one form for all.
void Connection::hear(std::string &text) {
  if (!text.ends_with(": ") || given_up_) return;
  const std::string line = last_line(text);
  if (line.starts_with("Choice")) {
    std::vector<std::string> answers;
    std::string question;
    for (std::size_t at = 0; at < text.size();) {
      const auto next = std::min(text.find('\n', at), text.size());
      const std::string part = text.substr(at, next - at);
      const auto bracket = part.find("] ");
      if (part.starts_with('[') && bracket != std::string::npos) answers.push_back(part.substr(bracket + 2));
      else if (next < text.size()) question += part + "\n";
      at = next + 1;
    }
    text.clear();
    const int chosen = questions_.choice(question, answers);
    if (chosen < 0) given_up_ = true;
    return command_->answer(chosen < 0 ? "" : std::to_string(chosen + 1));
  }
  const bool user = line.starts_with("User"), domain = line.starts_with("Domain"),
             password = line.starts_with("Password");
  if (!user && !domain && !password) return;
  if (text.find("Authentication Required") != std::string::npos) login_.reset();
  if (!login_) {
    Questions::Wanted wanted{{}, user, address_.starts_with("smb"), asked_};
    const auto before = text.rfind('\n');
    if (before != std::string::npos) wanted.text = last_line(text.substr(0, before));
    const auto open = line.find('['), close = line.find(']');
    if (user && !asked_ && open != std::string::npos && close > open) last_.user = line.substr(open + 1, close - open - 1);
    login_ = questions_.login(wanted, last_);
    asked_ = true;
    if (!login_) {
      given_up_ = true;
      command_ = nullptr;  // stops it
      return end({}, {});
    }
    last_ = {login_->user, login_->domain, {}};
  }
  text.clear();
  command_->answer(user ? login_->user : domain ? login_->domain : login_->password);
}

void Connection::end(const fs::path &folder, const std::string &error) {
  const auto done = std::exchange(done_, nullptr);
  if (done) done(folder, error);
}

std::unique_ptr<nde::Command> list_network(const std::string &address,
                                      std::function<void(const std::vector<NetworkDrive> &, const std::string &)> done) {
  constexpr double kPatience = 20;  // seconds: some servers answer late, others never
  return std::make_unique<nde::Command>(
      gio({"list", "-u", "-a", "standard::display-name,standard::target-uri", address}), nullptr,
      [done = std::move(done), address](const nde::Command::Result &r) {
        done(read_listing(r.output), r.worked ? std::string() : reason(r, address));
      },
      kPatience);
}

std::unique_ptr<nde::Command> disconnect(const fs::path &folder, std::function<void(const std::string &)> done) {
  return std::make_unique<nde::Command>(gio({"mount", "-u", folder.string()}), nullptr,
                                   [done = std::move(done), folder](const nde::Command::Result &r) {
                                     done(r.worked ? std::string() : reason(r, folder.string()));
                                   });
}

bool has_network() {
  const nde::AppContext context = nde::AppContext::from_environment();
  return std::ranges::any_of(context.path, [](const fs::path &folder) {
    std::error_code error;
    return fs::exists(folder / "gio", error);
  });
}

fs::path mounts_folder() {
  const char *folder = std::getenv("XDG_RUNTIME_DIR");
  return folder && *folder == '/' ? fs::path(folder).lexically_normal() / "gvfs" : fs::path();
}

bool is_remote(const fs::path &path) {
  const fs::path root = mounts_folder();
  return !root.empty() && std::ranges::mismatch(root, path).in1 == root.end();
}

std::vector<fs::path> connected_drives() {
  std::vector<fs::path> out;
  const fs::path root = mounts_folder();
  if (root.empty()) return out;
  std::error_code error;
  for (fs::directory_iterator it(root, error); !error && it != fs::directory_iterator(); it.increment(error))
    out.push_back(it->path());
  std::ranges::sort(out);
  return out;
}

}  // namespace nexo

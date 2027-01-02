// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "download.hpp"

#include <curl/curl.h>

#include <memory>
#include <utility>

namespace nde {

namespace {

constexpr long kSeconds = 20;
constexpr std::size_t kLargest = 1024 * 1024;   // answers are a few kilobytes
constexpr const char *kAgent = "nexo-desktop";  // tells the program, and nothing about its user

struct FreeCurl {
  void operator()(CURL *curl) const noexcept { curl_easy_cleanup(curl); }
};

std::size_t take(char *data, std::size_t size, std::size_t count, void *to) {
  auto &text = *static_cast<std::string *>(to);
  if (text.size() + size * count > kLargest) return 0;  // which ends it
  text.append(data, size * count);
  return size * count;
}

int stop_when_cancelled(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return N_Task::cancelled() ? 1 : 0;
}

// In another thread.
std::optional<std::string> fetch(const std::string &url) {
  const std::unique_ptr<CURL, FreeCurl> curl(curl_easy_init());
  if (!curl) return {};
  CURL *c = curl.get();
  // Plain http only to a server of the tests, on this computer.
  const bool local = url.starts_with("http://127.0.0.1:");
  std::string text;
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, local ? "http" : "https");
  if (local) curl_easy_setopt(c, CURLOPT_NOPROXY, "*");
  curl_easy_setopt(c, CURLOPT_USERAGENT, kAgent);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, kSeconds);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);  // they would come to the whole program
  curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");  // all that it knows
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, take);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &text);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, stop_when_cancelled);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  if (curl_easy_perform(c) != CURLE_OK) return {};
  return text;
}

}  // namespace

void Download::start(std::string url, Done done) {
  cancel();
  static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;  // not safe in a thread
  if (!ready) return done({});
  task_ = N_Task::run([url = std::move(url)] { return fetch(url); }, std::move(done));
}

}  // namespace nde

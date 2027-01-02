// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "passwords.hpp"

#include <unistd.h>
#if __has_include(<crypt.h>)
#include <crypt.h>
#endif

#include <algorithm>
#include <array>
#include <vector>

namespace nexo {

namespace {

constexpr std::size_t kLongestName = 31;  // as useradd has it, and FreeBSD with one more

bool is_letter(char c) { return c >= 'a' && c <= 'z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

// For SHA-512, which Linux and FreeBSD both know. "" without good random numbers.
std::string sha512_salt() {
  constexpr std::string_view kLetters = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  static_assert(kLetters.size() == 64);  // so that every byte gives each of them as often
  std::array<unsigned char, 16> random{};
  if (getentropy(random.data(), random.size()) != 0) return {};
  std::string out = "$6$";
  for (const unsigned char byte : random) out += kLetters[byte % kLetters.size()];
  return out + "$";
}

std::string new_salt() {
#ifdef NEXO_HAS_CRYPT_GENSALT
  // The best that this system has, such as yescrypt.
  if (const char *best = crypt_gensalt(nullptr, 0, nullptr, 0); best && *best == '$') return best;
#endif
  return sha512_salt();
}

}  // namespace

bool good_login_name(std::string_view name) {
  return !name.empty() && name.size() <= kLongestName && (is_letter(name.front()) || name.front() == '_') &&
         std::ranges::all_of(name, [](char c) { return is_letter(c) || is_digit(c) || c == '_' || c == '-'; });
}

std::string suggested_login_name(std::string_view plain) {
  std::string out;
  for (const char c : plain) {
    if (c == ' ' && !out.empty()) break;
    if (is_letter(c) || (is_digit(c) && !out.empty())) out += c;
  }
  return out.substr(0, kLongestName);
}

std::string hash_of(const std::string &password) {
  const std::string salt = new_salt();
  if (salt.empty()) return {};
  const char *hash = crypt(password.c_str(), salt.c_str());
  // It says that it has failed with nullptr, or with something that is no hash.
  return hash && *hash == '$' && std::string_view(hash).size() > salt.size() ? hash : "";
}

std::string complaint_of(const std::string &output) {
  constexpr std::size_t kMost = 3;
  std::vector<std::string> parts;
  std::size_t at = 0;
  while (at < output.size() && parts.size() < kMost) {
    const std::size_t end = std::min(output.find('\n', at), output.size());
    std::string line = output.substr(at, end - at);
    at = end + 1;
    // "New password: Retype new password: It is too short"
    if (const auto question = line.rfind(": "); question != std::string::npos) line.erase(0, question + 2);
    if (!line.empty() && !line.ends_with(':') && std::ranges::find(parts, line) == parts.end()) parts.push_back(std::move(line));
  }
  std::string out;
  for (const std::string &part : parts) out += (out.empty() ? "" : "\n") + part;
  return out;
}

}  // namespace nexo

// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>

#include "words.hpp"

namespace {

int failures = 0;

void check(bool good, const char *what) {
  if (good) return;
  std::fprintf(stderr, "failed: %s\n", what);
  ++failures;
}

}  // namespace

int main() {
  using nde::Word;
  check(nde::unescape("Has\\305\\202o: ") == "Hasło: ", "UTF-8 comes as octal numbers");
  check(nde::unescape("a\\nb\\\"c\\\\") == "a\nb\"c\\", "control characters");
  check(nde::unescape("end\\") == "end\\", "a backslash at the end");
  check(nde::unescape("\\7") == "\a", "a short number at the end");
  check(nde::unescape("").empty(), "nothing");
  const Word secret = nde::read_word("PAM_PROMPT_ECHO_OFF Password: ");
  check(secret.kind == Word::Kind::AskSecret && secret.text == "Password: ", "a question for a password");
  check(nde::read_word("PAM_PROMPT_ECHO_ON Code: ").kind == Word::Kind::Ask, "a question");
  check(nde::read_word("PAM_TEXT_INFO Swipe").text == "Swipe", "information");
  check(nde::read_word("PAM_ERROR_MSG no").kind == Word::Kind::Error, "an error");
  check(nde::read_word("SUCCESS").kind == Word::Kind::Success, "success");
  for (const char *line : {"FAILURE", "", "SUCCES", " SUCCESS", "nonsense"})
    check(nde::read_word(line).kind == Word::Kind::Failure, line);
  return failures == 0 ? 0 : 1;
}

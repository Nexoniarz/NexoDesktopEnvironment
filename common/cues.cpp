// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "cues.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace nde {

namespace {

// One struck note, which fades by itself.
struct Note {
  double at, hertz, loudness, fade;  // seconds, hertz, 0 to 1, seconds until a third is left
};

std::vector<Note> notes_of(Cue cue) {
  // Notes of one chord (C major), so that they fit together.
  constexpr double kC5 = 523.25, kE5 = 659.26, kG5 = 783.99, kC6 = 1046.5, kG6 = 1567.98;
  switch (cue) {
    case Cue::Click: return {{0, 2 * kG6, 0.25, 0.008}, {0, kC6, 0.60, 0.030}};
    case Cue::Notice: return {{0, kE5, 0.55, 0.14}, {0.09, kC6, 0.55, 0.22}};
    case Cue::Connected: return {{0, kC5, 0.55, 0.12}, {0.10, kG5, 0.55, 0.20}};
    case Cue::Disconnected: return {{0, kG5, 0.55, 0.12}, {0.10, kC5, 0.55, 0.20}};
    case Cue::Level: return {{0, kC6, 0.60, 0.06}};
  }
  return {};
}

}  // namespace

const char *cue_name(Cue cue) {
  switch (cue) {
    case Cue::Click: return "nexo-click";
    case Cue::Notice: return "nexo-notice";
    case Cue::Connected: return "nexo-connected";
    case Cue::Disconnected: return "nexo-disconnected";
    case Cue::Level: return "nexo-level";
  }
  return "";
}

std::vector<std::int16_t> cue_samples(Cue cue) {
  constexpr double kUntilSilent = 7;  // fades: a thousandth is left
  constexpr double kRise = 0.001;     // seconds; a sudden start would crackle
  constexpr double kFullScale = 32767;
  const std::vector<Note> notes = notes_of(cue);
  double seconds = 0;
  for (const Note &note : notes) seconds = std::max(seconds, note.at + note.fade * kUntilSilent);
  std::vector<std::int16_t> out(static_cast<std::size_t>(seconds * kCueRate));
  for (std::size_t i = 0; i < out.size(); ++i) {
    const double now = static_cast<double>(i) / kCueRate;
    double level = 0;
    for (const Note &note : notes) {
      const double t = now - note.at;
      if (t < 0) continue;
      level += note.loudness * std::min(t / kRise, 1.0) * std::exp(-t / note.fade) *
               std::sin(2 * std::numbers::pi * note.hertz * t);
    }
    out[i] = static_cast<std::int16_t>(std::lround(std::clamp(level, -1.0, 1.0) * kFullScale));
  }
  return out;
}

}  // namespace nde

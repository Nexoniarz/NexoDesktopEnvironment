// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace nde {

namespace {

constexpr std::size_t kColours = 3;
constexpr int kFull = 255;
constexpr double kRed = 0.299, kGreen = 0.587, kBlue = 0.114;  // how bright people see them

using Pixel = std::array<double, kColours>;

double grey(const Pixel &p) { return p[0] * kRed + p[1] * kGreen + p[2] * kBlue; }

template <class Change>
void each_pixel(Shot &shot, const Area &area, Change change) {
  const Area part = common(area, shot.area());
  for (int y = part.y; y < part.y + part.h; ++y) {
    unsigned char *at = shot.rgb.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.w) + static_cast<std::size_t>(part.x)) * kColours;
    for (int x = 0; x < part.w; ++x, at += kColours) {
      const Pixel now = change(Pixel{static_cast<double>(at[0]), static_cast<double>(at[1]), static_cast<double>(at[2])});
      for (std::size_t i = 0; i < kColours; ++i) at[i] = static_cast<unsigned char>(std::lround(std::clamp(now[i], 0.0, static_cast<double>(kFull))));
    }
  }
}

// The average of `radius` pixels to each side, along one line. At the ends the last one counts again.
void blur_line(unsigned char *line, std::ptrdiff_t step, int count, int radius, std::vector<unsigned char> &copy) {
  copy.resize(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) copy[static_cast<std::size_t>(i)] = line[i * step];
  const auto at = [&copy, count](int i) { return static_cast<int>(copy[static_cast<std::size_t>(std::clamp(i, 0, count - 1))]); };
  const int width = 2 * radius + 1;
  int sum = 0;
  for (int i = -radius; i <= radius; ++i) sum += at(i);
  for (int i = 0; i < count; ++i) {
    line[i * step] = static_cast<unsigned char>((sum + width / 2) / width);
    sum += at(i + radius + 1) - at(i - radius);
  }
}

// Which pixels make one of the new ones, and how much of each.
struct Mix {
  int first = 0;
  std::vector<float> parts;
};

// Between the two nearest ones when it gets larger, and of all that come together when it gets smaller.
std::vector<Mix> mixes(int from, int to) {
  std::vector<Mix> out;
  const double scale = static_cast<double>(from) / to, reach = std::max(scale, 1.0);
  for (int i = 0; i < to; ++i) {
    const double middle = (i + 0.5) * scale - 0.5;
    const int first = std::clamp(static_cast<int>(std::ceil(middle - reach)), 0, from - 1);
    const int last = std::clamp(static_cast<int>(std::floor(middle + reach)), first, from - 1);
    Mix mix{first, {}};
    double sum = 0;
    for (int j = first; j <= last; ++j) {
      const double part = std::max(reach - std::abs(j - middle), 0.0);
      mix.parts.push_back(static_cast<float>(part));
      sum += part;
    }
    if (sum <= 0) mix.parts.assign(1, 1.0F);
    else
      for (float &part : mix.parts) part = static_cast<float>(part / sum);
    out.push_back(std::move(mix));
  }
  return out;
}

}  // namespace

void adjust(Shot &shot, const Area &area, const Adjustment &how) {
  if (how == Adjustment{}) return;
  constexpr double kWhole = 100, kMiddle = 127.5, kMostWarmth = 40;
  const double light = how.brightness / kWhole * kMiddle, warmth = how.warmth / kWhole * kMostWarmth;
  // Twice as much at most, and down to nothing.
  const double contrast = how.contrast >= 0 ? 1 + how.contrast / kWhole * 1.5 : 1 + how.contrast / kWhole;
  const double colour = how.saturation >= 0 ? 1 + how.saturation / kWhole * 1.5 : 1 + how.saturation / kWhole;
  each_pixel(shot, area, [&](Pixel p) {
    for (double &part : p) part = (part - kMiddle) * contrast + kMiddle + light;
    p[0] += warmth;
    p[2] -= warmth;
    const double middle = grey(p);
    for (double &part : p) part = middle + (part - middle) * colour;
    return p;
  });
}

void blur(Shot &shot, const Area &area, int radius) {
  const Area part = common(area, shot.area());
  if (part.empty() || radius <= 0) return;
  constexpr int kTimes = 3;  // then it is as smooth as a real one
  radius = std::min(radius, std::max(part.w, part.h));
  std::vector<unsigned char> copy;
  const std::ptrdiff_t row = static_cast<std::ptrdiff_t>(shot.w) * static_cast<std::ptrdiff_t>(kColours);
  unsigned char *start = shot.rgb.data() + part.y * row + part.x * static_cast<std::ptrdiff_t>(kColours);
  for (int time = 0; time < kTimes; ++time)
    for (std::size_t i = 0; i < kColours; ++i) {
      for (int y = 0; y < part.h; ++y) blur_line(start + y * row + static_cast<std::ptrdiff_t>(i), kColours, part.w, radius, copy);
      for (int x = 0; x < part.w; ++x) blur_line(start + x * static_cast<std::ptrdiff_t>(kColours) + static_cast<std::ptrdiff_t>(i), row, part.h, radius, copy);
    }
}

void apply(Shot &shot, const Area &area, Effect effect) {
  switch (effect) {
    case Effect::Grey:
      return each_pixel(shot, area, [](const Pixel &p) { return Pixel{grey(p), grey(p), grey(p)}; });
    case Effect::Sepia:
      // The usual numbers for it, as in the CSS filter.
      return each_pixel(shot, area, [](const Pixel &p) {
        return Pixel{0.393 * p[0] + 0.769 * p[1] + 0.189 * p[2], 0.349 * p[0] + 0.686 * p[1] + 0.168 * p[2], 0.272 * p[0] + 0.534 * p[1] + 0.131 * p[2]};
      });
    case Effect::Invert:
      return each_pixel(shot, area, [](const Pixel &p) { return Pixel{kFull - p[0], kFull - p[1], kFull - p[2]}; });
    case Effect::Blur: {
      constexpr int kLittle = 2;
      return blur(shot, area, kLittle);
    }
    case Effect::Sharpen: {
      // What a blurred one lacks is added once more.
      constexpr double kStrength = 0.8;
      Shot soft = cut(shot, common(area, shot.area()));
      blur(soft, soft.area(), 1);
      std::size_t at = 0;
      return each_pixel(shot, area, [&](Pixel p) {
        for (double &part : p) part += (part - soft.rgb[at++]) * kStrength;
        return p;
      });
    }
  }
}

std::vector<unsigned char> resample(const std::vector<unsigned char> &from, int w, int h, int bytes, int new_w, int new_h) {
  const auto depth = static_cast<std::size_t>(bytes), old_row = static_cast<std::size_t>(w) * depth, new_row = static_cast<std::size_t>(new_w) * depth;
  // First each line gets its new width, and then the columns their height.
  std::vector<float> wide(new_row * static_cast<std::size_t>(h));
  const std::vector<Mix> columns = mixes(w, new_w), rows = mixes(h, new_h);
  for (std::size_t y = 0; y < static_cast<std::size_t>(h); ++y)
    for (std::size_t x = 0; x < columns.size(); ++x)
      for (std::size_t i = 0; i < depth; ++i) {
        float sum = 0;
        std::size_t at = y * old_row + static_cast<std::size_t>(columns[x].first) * depth + i;
        for (const float part : columns[x].parts) {
          sum += part * static_cast<float>(from[at]);
          at += depth;
        }
        wide[y * new_row + x * depth + i] = sum;
      }
  std::vector<unsigned char> out(new_row * static_cast<std::size_t>(new_h));
  std::vector<float> line(new_row);
  for (std::size_t y = 0; y < rows.size(); ++y) {
    std::ranges::fill(line, 0.0F);
    std::size_t at = static_cast<std::size_t>(rows[y].first) * new_row;
    for (const float part : rows[y].parts)
      for (std::size_t i = 0; i < new_row; ++i) line[i] += part * wide[at++];
    for (std::size_t i = 0; i < new_row; ++i) out[y * new_row + i] = static_cast<unsigned char>(std::clamp(line[i] + 0.5F, 0.0F, static_cast<float>(kFull)));
  }
  return out;
}

Shot resized(const Shot &shot, int w, int h) {
  if (shot.area().empty() || w <= 0 || h <= 0) return {};
  return {w, h, resample(shot.rgb, shot.w, shot.h, static_cast<int>(kColours), w, h)};
}

Shot turned(const Shot &shot) {
  Shot out{shot.h, shot.w, std::vector<unsigned char>(shot.rgb.size())};
  const unsigned char *from = shot.rgb.data();
  for (int y = 0; y < shot.h; ++y)
    for (int x = 0; x < shot.w; ++x, from += kColours)
      std::copy_n(from, kColours, out.rgb.data() + (static_cast<std::size_t>(x) * static_cast<std::size_t>(out.w) + static_cast<std::size_t>(shot.h - 1 - y)) * kColours);
  return out;
}

Shot mirrored(const Shot &shot, bool across) {
  Shot out{shot.w, shot.h, std::vector<unsigned char>(shot.rgb.size())};
  const unsigned char *from = shot.rgb.data();
  for (int y = 0; y < shot.h; ++y)
    for (int x = 0; x < shot.w; ++x, from += kColours) {
      const auto to_x = static_cast<std::size_t>(across ? shot.w - 1 - x : x), to_y = static_cast<std::size_t>(across ? y : shot.h - 1 - y);
      std::copy_n(from, kColours, out.rgb.data() + (to_y * static_cast<std::size_t>(shot.w) + to_x) * kColours);
    }
  return out;
}

}  // namespace nde

// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Those that libraries read for us.
#include <webp/demux.h>

#ifdef NEXO_HAS_TIFF
#include <tiffio.h>
#endif
#ifdef NEXO_HAS_AVIF
#include <avif/avif.h>
#endif

#include <algorithm>
#include <cstring>

#include "decoders.hpp"

namespace nexo {

namespace {

constexpr double kMilliseconds = 1000;

// Whether one more of this size may be added to an animation.
[[maybe_unused]] bool has_room(const std::vector<Points> &frames, std::size_t bytes) {
  return frames.empty() || (frames.size() + 1) * bytes <= kMostAnimated;
}

struct DeleteAnimation {
  void operator()(WebPAnimDecoder *d) const noexcept { WebPAnimDecoderDelete(d); }
};

Turn webp_turn(const WebPDemuxer *file) {
  WebPChunkIterator chunk{};
  Turn turn;
  if (WebPDemuxGetChunk(file, "EXIF", 1, &chunk)) turn = exif_turn({chunk.chunk.bytes, chunk.chunk.size});
  WebPDemuxReleaseChunkIterator(&chunk);
  return turn;
}

}  // namespace

bool can_decode(Format format) {
#ifndef NEXO_HAS_TIFF
  if (format == Format::Tiff) return false;
#endif
#ifndef NEXO_HAS_AVIF
  if (format == Format::Avif) return false;
#endif
  return format != Format::Unknown;
}

Decoded decode_webp(Bytes file, std::size_t most) {
  WebPAnimDecoderOptions options;
  if (!WebPAnimDecoderOptionsInit(&options)) return {};
  options.color_mode = MODE_RGBA;
  options.use_threads = 1;
  const WebPData data{file.data(), file.size()};
  // It makes two of the whole size at once, which has at most 16383 points a side.
  WebPBitstreamFeatures head{};
  if (WebPGetFeatures(file.data(), file.size(), &head) != VP8_STATUS_OK ||
      static_cast<std::uint64_t>(head.width) * static_cast<std::uint64_t>(head.height) > kMostBytes / Points::kDepth)
    return {};
  const std::unique_ptr<WebPAnimDecoder, DeleteAnimation> decoder(WebPAnimDecoderNew(&data, &options));
  WebPAnimInfo info{};
  if (!decoder || !WebPAnimDecoderGetInfo(decoder.get(), &info)) return {};
  Decoded out;
  out.turn = webp_turn(WebPAnimDecoderGetDemuxer(decoder.get()));
  const std::size_t bytes = std::size_t{info.canvas_width} * info.canvas_height * Points::kDepth;
  int before = 0;
  while (out.frames.size() < most && WebPAnimDecoderHasMoreFrames(decoder.get()) && has_room(out.frames, bytes)) {
    std::uint8_t *points = nullptr;
    int time = 0;  // when it ends, from the start
    if (!WebPAnimDecoderGetNext(decoder.get(), &points, &time)) break;
    Points p = make_points(info.canvas_width, info.canvas_height);
    if (!p.rgba) return {};
    std::memcpy(p.rgba.get(), points, bytes);
    p.seconds = shown_for((time - before) / kMilliseconds);
    before = time;
    out.frames.push_back(std::move(p));
  }
  return out;
}

#ifdef NEXO_HAS_TIFF
namespace {

// The file in memory, for a library that wants to open one.
struct TiffFile {
  Bytes bytes;
  toff_t at = 0;
};

tmsize_t tiff_read(thandle_t handle, void *to, tmsize_t length) {
  auto &file = *static_cast<TiffFile *>(handle);
  if (length <= 0 || file.at >= file.bytes.size()) return 0;
  const std::size_t count = std::min(static_cast<std::size_t>(length), file.bytes.size() - static_cast<std::size_t>(file.at));
  std::memcpy(to, file.bytes.data() + file.at, count);
  file.at += count;
  return static_cast<tmsize_t>(count);
}
tmsize_t tiff_write(thandle_t, void *, tmsize_t) { return 0; }
toff_t tiff_seek(thandle_t handle, toff_t to, int from) {
  auto &file = *static_cast<TiffFile *>(handle);
  if (from == SEEK_CUR) to += file.at;
  else if (from == SEEK_END) to += file.bytes.size();
  return file.at = to;
}
int tiff_close(thandle_t) { return 0; }
toff_t tiff_size(thandle_t handle) { return static_cast<TiffFile *>(handle)->bytes.size(); }

struct CloseTiff {
  void operator()(TIFF *t) const noexcept { TIFFClose(t); }
};

}  // namespace

Decoded decode_tiff(Bytes bytes) {
  TIFFSetErrorHandler(nullptr);  // what is wrong with a file is told in the window
  TIFFSetWarningHandler(nullptr);
  TiffFile file{bytes};
  const std::unique_ptr<TIFF, CloseTiff> tiff(
      TIFFClientOpen("picture", "rm", &file, tiff_read, tiff_write, tiff_seek, tiff_close, tiff_size, nullptr, nullptr));
  std::uint32_t w = 0, h = 0;
  if (!tiff || !TIFFGetField(tiff.get(), TIFFTAG_IMAGEWIDTH, &w) || !TIFFGetField(tiff.get(), TIFFTAG_IMAGELENGTH, &h)) return {};
  Points p = make_points(w, h);
  if (!p.rgba) return {};
  std::vector<std::uint32_t> packed(std::size_t{w} * h);
  if (!TIFFReadRGBAImageOriented(tiff.get(), w, h, packed.data(), ORIENTATION_TOPLEFT, 0)) return {};
  for (std::size_t i = 0; i < packed.size(); ++i) {
    std::uint8_t *to = &p.rgba[i * Points::kDepth];
    to[0] = static_cast<std::uint8_t>(TIFFGetR(packed[i]));
    to[1] = static_cast<std::uint8_t>(TIFFGetG(packed[i]));
    to[2] = static_cast<std::uint8_t>(TIFFGetB(packed[i]));
    to[3] = static_cast<std::uint8_t>(TIFFGetA(packed[i]));
  }
  Decoded out;
  out.frames.push_back(std::move(p));
  return out;
}
#else
Decoded decode_tiff(Bytes) { return {}; }
#endif

#ifdef NEXO_HAS_AVIF
namespace {

struct DeleteAvif {
  void operator()(avifDecoder *d) const noexcept { avifDecoderDestroy(d); }
};

// The file says: turned to the left first, mirrored then. Ours is the other way round.
Turn avif_turn(const avifImage &image) {
  const int left = image.transformFlags & AVIF_TRANSFORM_IROT ? image.irot.angle % 4 : 0;
  if (!(image.transformFlags & AVIF_TRANSFORM_IMIR)) return {false, (4 - left) % 4};
  constexpr int kHalf = 2;
  return {true, (left + (image.imir.axis == 0 ? kHalf : 0)) % 4};
}

}  // namespace

Decoded decode_avif(Bytes file, std::size_t most) {
  const std::unique_ptr<avifDecoder, DeleteAvif> decoder(avifDecoderCreate());
  if (!decoder) return {};
  constexpr int kThreads = 4;
  decoder->maxThreads = kThreads;
  decoder->imageDimensionLimit = kLongestSide;
  decoder->imageSizeLimit = kMostBytes / Points::kDepth;
  decoder->ignoreExif = decoder->ignoreXMP = AVIF_TRUE;
  if (avifDecoderSetIOMemory(decoder.get(), file.data(), file.size()) != AVIF_RESULT_OK ||
      avifDecoderParse(decoder.get()) != AVIF_RESULT_OK)
    return {};
  Decoded out;
  while (out.frames.size() < most && avifDecoderNextImage(decoder.get()) == AVIF_RESULT_OK) {
    const avifImage &image = *decoder->image;
    if (!has_room(out.frames, std::size_t{image.width} * image.height * Points::kDepth)) break;
    Points p = make_points(image.width, image.height);
    if (!p.rgba) return {};
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, &image);
    rgb.depth = 8;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.pixels = p.rgba.get();
    rgb.rowBytes = image.width * Points::kDepth;
    if (avifImageYUVToRGB(&image, &rgb) != AVIF_RESULT_OK) break;
    p.seconds = shown_for(decoder->imageTiming.duration);
    if (out.frames.empty()) out.turn = avif_turn(image);
    out.frames.push_back(std::move(p));
  }
  return out;
}
#else
Decoded decode_avif(Bytes, std::size_t) { return {}; }
#endif

}  // namespace nexo

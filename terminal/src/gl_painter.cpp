// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <epoxy/gl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>

#include "painters.hpp"

namespace nexo {

namespace {

// Each instance is one Quad; its four corners come from the vertex's number.
constexpr const char *kVertex = R"(#version 330 core
layout(location = 0) in vec4 place;
layout(location = 1) in vec2 from;
layout(location = 2) in uint colour;
layout(location = 3) in uint kind;
uniform vec2 size;
out vec2 at;
flat out vec4 tint;
flat out uint what;
void main() {
  vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  vec2 point = (place.xy + corner * place.zw) / size * 2.0 - 1.0;
  gl_Position = vec4(point.x, -point.y, 0.0, 1.0);
  at = from + corner * place.zw;
  tint = vec4(colour >> 16 & 255u, colour >> 8 & 255u, colour & 255u, colour >> 24) / 255.0;
  what = kind;
})";
constexpr const char *kFragment = R"(#version 330 core
uniform sampler2D atlas;
in vec2 at;
flat in vec4 tint;
flat in uint what;
out vec4 pixel;
void main() {
  if (what == 0u) pixel = vec4(tint.rgb * tint.a, tint.a);
  else {
    vec4 found = texelFetch(atlas, ivec2(at), 0);
    pixel = what == 1u ? vec4(tint.rgb, 1.0) * found.a : found;
  }
})";

// One image: its corners in the window and in itself, both from 0 to 1.
constexpr const char *kImageVertex = R"(#version 330 core
uniform vec4 to;
uniform vec4 from;
out vec2 at;
void main() {
  vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  vec2 point = (to.xy + corner * to.zw) * 2.0 - 1.0;
  gl_Position = vec4(point.x, -point.y, 0.0, 1.0);
  at = from.xy + corner * from.zw;
})";
constexpr const char *kImageFragment = R"(#version 330 core
uniform sampler2D image;
in vec2 at;
out vec4 pixel;
void main() { pixel = texture(image, at); })";

GLuint compile(GLenum kind, const char *source) {
  const GLuint shader = glCreateShader(kind);
  glShaderSource(shader, 1, &source, nullptr);
  glCompileShader(shader);
  GLint good = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
  if (good) return shader;
  std::array<char, 512> log{};
  glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
  glDeleteShader(shader);
  throw std::runtime_error(std::string("a shader isn't accepted: ") + log.data());
}

// Where the attributes are, for the quads from this one on.
void begin_at(std::size_t quad) {
  const auto at = [quad](std::size_t offset) {  // GL wants numbers as pointers
    return reinterpret_cast<const void *>(quad * sizeof(Quad) + offset);
  };
  glVertexAttribPointer(0, 4, GL_SHORT, GL_FALSE, sizeof(Quad), at(offsetof(Quad, x)));
  glVertexAttribPointer(1, 2, GL_SHORT, GL_FALSE, sizeof(Quad), at(offsetof(Quad, from_x)));
  glVertexAttribIPointer(3, 1, GL_UNSIGNED_INT, sizeof(Quad), at(offsetof(Quad, kind)));
  glVertexAttribIPointer(2, 1, GL_UNSIGNED_INT, sizeof(Quad), at(offsetof(Quad, colour)));
}

GLuint link(const char *vertex_source, const char *fragment_source) {
  const GLuint vertex = compile(GL_VERTEX_SHADER, vertex_source);
  GLuint fragment = 0;
  try {
    fragment = compile(GL_FRAGMENT_SHADER, fragment_source);
  } catch (...) {
    glDeleteShader(vertex);
    throw;
  }
  const GLuint program = glCreateProgram();
  glAttachShader(program, vertex);
  glAttachShader(program, fragment);
  glLinkProgram(program);
  glDeleteShader(vertex);
  glDeleteShader(fragment);
  GLint good = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &good);
  if (good) return program;
  glDeleteProgram(program);
  throw std::runtime_error("the shaders don't fit together");
}

}  // namespace

GlPainter::GlPainter() {
  constexpr int kLeast = 33;
  if (epoxy_gl_version() < kLeast) throw std::runtime_error("OpenGL is older than 3.3");
  program_ = link(kVertex, kFragment);
  try {
    image_program_ = link(kImageVertex, kImageFragment);
  } catch (...) {
    glDeleteProgram(program_);
    throw;
  }
  image_to_ = glGetUniformLocation(image_program_, "to");
  image_from_ = glGetUniformLocation(image_program_, "from");
  glGenVertexArrays(1, &image_array_);  // empty, but there has to be one
  size_place_ = glGetUniformLocation(program_, "size");

  glGenVertexArrays(1, &array_);
  glGenBuffers(1, &buffer_);
  glGenTextures(1, &texture_);
  glBindVertexArray(array_);
  glBindBuffer(GL_ARRAY_BUFFER, buffer_);
  begin_at(0);
  for (GLuint i = 0; i < 4; ++i) {
    glEnableVertexAttribArray(i);
    glVertexAttribDivisor(i, 1);
  }
  glBindVertexArray(0);
}

GlPainter::~GlPainter() {
  glDeleteTextures(1, &texture_);
  glDeleteBuffers(1, &buffer_);
  glDeleteVertexArrays(1, &array_);
  glDeleteProgram(program_);
  for (const auto &[image, texture] : textures_) glDeleteTextures(1, &texture.second);
  glDeleteVertexArrays(1, &image_array_);
  glDeleteProgram(image_program_);
}

void GlPainter::forget_unused(const Picture &picture) {
  std::erase_if(textures_, [&](const auto &entry) {
    if (picture.behind && picture.behind->image.get() == entry.first) return false;
    if (std::ranges::any_of(picture.images, [&](const Placed &p) { return p.image.get() == entry.first; })) return false;
    glDeleteTextures(1, &entry.second.second);
    return true;
  });
}

void GlPainter::paint(const Placed &one, int width, int height) {
  const vt::Image &image = *one.image;
  auto found = textures_.find(&image);
  if (found == textures_.end()) {
    GLint most = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
    if (image.width > most || image.height > most) return;
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 image.pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    found = textures_.emplace(&image, std::pair{one.image, texture}).first;
  }
  glBindTexture(GL_TEXTURE_2D, found->second.second);
  const auto part = [](double a, int whole) { return static_cast<float>(a / whole); };
  glUseProgram(image_program_);
  glUniform4f(image_to_, part(one.x, width), part(one.y, height), part(one.width, width), part(one.height, height));
  glUniform4f(image_from_, part(one.from_x, image.width), part(one.from_y, image.height),
              part(one.from_width, image.width), part(one.from_height, image.height));
  glBindVertexArray(image_array_);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GlPainter::paint(const Picture &picture, Font &font, int width, int height) {
  Atlas &atlas = font.atlas();
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, texture_);
  const Atlas::Rows rows = atlas.take_changes();
  if (atlas_size_ != atlas.size()) {
    atlas_size_ = atlas.size();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, atlas_size_, atlas_size_, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 atlas.pixels().data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  } else if (rows.from < rows.to) {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, rows.from, atlas_size_, rows.to - rows.from, GL_RGBA, GL_UNSIGNED_BYTE,
                    atlas.at(0, rows.from));
  }
  glViewport(0, 0, width, height);
  glDisable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  forget_unused(picture);
  if (picture.behind) paint(*picture.behind, width, height);
  const std::vector<Quad> &quads = picture.quads;
  glBindBuffer(GL_ARRAY_BUFFER, buffer_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(quads.size() * sizeof(Quad)), quads.data(), GL_STREAM_DRAW);
  // Without an instance to begin with (that came later than 3.3) the attributes move instead.
  const auto draw = [&](std::size_t from, std::size_t to) {
    if (from >= to) return;
    glBindTexture(GL_TEXTURE_2D, texture_);
    glUseProgram(program_);
    glUniform2f(size_place_, static_cast<float>(width), static_cast<float>(height));
    glBindVertexArray(array_);
    begin_at(from);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(to - from));
  };
  if (picture.images.empty()) {
    draw(0, quads.size());  // most of the time: all at once
  } else {
    draw(0, picture.letters);
    for (std::size_t i = 0; i < picture.over; ++i) paint(picture.images[i], width, height);
    draw(picture.letters, picture.top);
    for (std::size_t i = picture.over; i < picture.images.size(); ++i) paint(picture.images[i], width, height);
    draw(picture.top, quads.size());
  }
  glBindVertexArray(0);
  glUseProgram(0);
}

}  // namespace nexo

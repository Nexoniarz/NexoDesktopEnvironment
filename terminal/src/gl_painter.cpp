// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <epoxy/gl.h>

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

}  // namespace

GlPainter::GlPainter() {
  constexpr int kLeast = 33;
  if (epoxy_gl_version() < kLeast) throw std::runtime_error("OpenGL is older than 3.3");
  const GLuint vertex = compile(GL_VERTEX_SHADER, kVertex);
  GLuint fragment = 0;
  try {
    fragment = compile(GL_FRAGMENT_SHADER, kFragment);
  } catch (...) {
    glDeleteShader(vertex);
    throw;
  }
  program_ = glCreateProgram();
  glAttachShader(program_, vertex);
  glAttachShader(program_, fragment);
  glLinkProgram(program_);
  glDeleteShader(vertex);
  glDeleteShader(fragment);
  GLint good = 0;
  glGetProgramiv(program_, GL_LINK_STATUS, &good);
  if (!good) {
    glDeleteProgram(program_);
    throw std::runtime_error("the shaders don't fit together");
  }
  size_place_ = glGetUniformLocation(program_, "size");

  glGenVertexArrays(1, &array_);
  glGenBuffers(1, &buffer_);
  glGenTextures(1, &texture_);
  glBindVertexArray(array_);
  glBindBuffer(GL_ARRAY_BUFFER, buffer_);
  const auto at = [](std::size_t offset) { return reinterpret_cast<const void *>(offset); };  // GL wants it so
  glVertexAttribPointer(0, 4, GL_SHORT, GL_FALSE, sizeof(Quad), at(offsetof(Quad, x)));
  glVertexAttribPointer(1, 2, GL_SHORT, GL_FALSE, sizeof(Quad), at(offsetof(Quad, from_x)));
  glVertexAttribIPointer(3, 1, GL_UNSIGNED_INT, sizeof(Quad), at(offsetof(Quad, kind)));
  glVertexAttribIPointer(2, 1, GL_UNSIGNED_INT, sizeof(Quad), at(offsetof(Quad, colour)));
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
}

void GlPainter::paint(const std::vector<Quad> &quads, Font &font, int width, int height) {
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
  glUseProgram(program_);
  glUniform2f(size_place_, static_cast<float>(width), static_cast<float>(height));
  glBindVertexArray(array_);
  glBindBuffer(GL_ARRAY_BUFFER, buffer_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(quads.size() * sizeof(Quad)), quads.data(), GL_STREAM_DRAW);
  glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(quads.size()));
  glBindVertexArray(0);
  glUseProgram(0);
}

}  // namespace nexo

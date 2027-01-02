// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The outputs and microphones, how loud they and the programs are, and who
// listens, through PulseAudio's protocol, which PipeWire speaks as well.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "cues.hpp"

namespace nde {

class Sound {
 public:
  struct Microphone {
    bool available = false, muted = false;
    int percent = 0;
    std::vector<std::string> users;  // the programs that listen now
    bool operator==(const Microphone &) const = default;
  };
  struct Device {
    std::string id, name;  // the name is for people
    bool in_use = false;   // the one that programs get when they don't choose
    bool operator==(const Device &) const = default;
  };
  struct Choice {
    std::string id, name;
    bool operator==(const Choice &) const = default;
  };
  // What a sound card can be: a headset for calls or for music, stereo or surround.
  struct Card {
    std::string id, name;
    std::vector<Choice> profiles;
    int current = -1;
    bool operator==(const Card &) const = default;
  };
  struct Program {  // one that plays something, or has it paused
    std::uint32_t id = 0;
    std::string name, icon;
    std::string title;  // of what it plays, if it says
    int percent = 0;
    bool muted = false;
    bool operator==(const Program &) const = default;
  };
  struct State {
    bool available = false, muted = false;
    int percent = 0;  // may be over 100
    Microphone microphone{};
    std::vector<Device> outputs{}, inputs{};
    std::vector<Program> programs{};
    std::vector<Choice> ports{};  // of the output in use, such as speakers and headphones
    int port = -1;                // the one of them that plays
    std::vector<Card> cards{};
    bool operator==(const State &) const = default;
  };

  // `with_cues`: the server learns the sounds that play() needs.
  explicit Sound(std::function<void()> changed, bool with_cues = false);
  ~Sound();
  Sound(const Sound &) = delete;
  Sound &operator=(const Sound &) = delete;

  State state() const;
  void play(Cue cue);
  void set_percent(int percent);  // also makes it audible again
  void set_muted(bool muted);
  void set_microphone_percent(int percent);  // also switches it on
  void set_microphone_muted(bool muted);
  void use_output(const std::string &id);
  void use_input(const std::string &id);
  void use_port(const std::string &id);  // of the output in use
  void use_profile(const std::string &card, const std::string &profile);
  void set_program_percent(std::uint32_t id, int percent);
  void set_program_muted(std::uint32_t id, bool muted);

 private:
  struct Link;
  std::shared_ptr<Link> link_;
};

}  // namespace nde

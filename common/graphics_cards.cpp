// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef NDE_HAS_VULKAN
#include <vulkan/vulkan.h>
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <set>
#include <string_view>
#include <utility>

#include "system_info.hpp"

extern char **environ;

namespace nde {

#ifdef NDE_HAS_VULKAN
namespace {

// Where the card is plugged in. Two drivers for the same one show it twice.
std::string bus_address(VkPhysicalDevice device) {
  std::uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> extensions(count);
  if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data()) != VK_SUCCESS) return {};
  if (std::ranges::none_of(extensions, [](const VkExtensionProperties &e) {
        return std::string_view(e.extensionName) == VK_EXT_PCI_BUS_INFO_EXTENSION_NAME;
      }))
    return {};
  VkPhysicalDevicePCIBusInfoPropertiesEXT bus{};
  bus.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT;
  VkPhysicalDeviceProperties2 properties{};
  properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  properties.pNext = &bus;
  vkGetPhysicalDeviceProperties2(device, &properties);
  std::string out;
  for (const std::uint32_t part : {bus.pciDomain, bus.pciBus, bus.pciDevice, bus.pciFunction})
    out += std::to_string(part) + ":";
  return out;
}

std::uint64_t own_memory(VkPhysicalDevice device) {
  VkPhysicalDeviceMemoryProperties memory{};
  vkGetPhysicalDeviceMemoryProperties(device, &memory);
  // Not the sum: some show a part of the same memory as a heap of its own.
  std::uint64_t most = 0;
  for (std::uint32_t i = 0; i < memory.memoryHeapCount; ++i)
    if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
      most = std::max<std::uint64_t>(most, memory.memoryHeaps[i].size);
  return most;
}

}  // namespace

int print_graphics_cards() {
  VkApplicationInfo application{};
  application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  application.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo create{};
  create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  create.pApplicationInfo = &application;
  VkInstance instance = VK_NULL_HANDLE;
  if (vkCreateInstance(&create, nullptr, &instance) != VK_SUCCESS) return 1;
  std::uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance, &count, nullptr);
  std::vector<VkPhysicalDevice> devices(count);
  if (vkEnumeratePhysicalDevices(instance, &count, devices.data()) != VK_SUCCESS) count = 0;
  devices.resize(count);
  std::set<std::string> known;
  for (const VkPhysicalDevice device : devices) {
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(device, &properties);
    const bool built_in = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    if (!built_in && properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU &&
        properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU)
      continue;  // the processor, drawing by itself
    if (properties.apiVersion >= VK_API_VERSION_1_1)
      if (const std::string address = bus_address(device); !address.empty() && !known.insert(address).second) continue;
    std::printf("%llu\t%s\n", static_cast<unsigned long long>(built_in ? 0 : own_memory(device)),
                plain_graphics_name(properties.deviceName).c_str());
  }
  vkDestroyInstance(instance, nullptr);
  return std::fflush(stdout) == 0 ? 0 : 1;
}
#else
int print_graphics_cards() { return 1; }
#endif

std::vector<GraphicsCard> ask_graphics_cards(const std::string &program) {
  std::array<int, 2> ends{};
  if (pipe(ends.data()) != 0) return {};
  for (const int end : ends) fcntl(end, F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) != 0) {
    for (const int end : ends) close(end);
    return {};
  }
  posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  std::string name = program, option = "--graphics-cards";
  std::array<char *, 3> arguments{name.data(), option.data(), nullptr};
  pid_t child = -1;
  const int error = posix_spawnp(&child, program.c_str(), &actions, nullptr, arguments.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  close(ends[1]);
  std::string text;
  if (error == 0) {
    using Clock = std::chrono::steady_clock;
    constexpr auto kPatience = std::chrono::seconds(10);  // a sleeping card has to wake up
    constexpr std::size_t kMost = 16 * 1024;
    const auto end = Clock::now() + kPatience;
    bool complete = false;
    while (!complete && text.size() < kMost) {
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
      if (left <= 0) break;
      pollfd ready{.fd = ends[0], .events = POLLIN, .revents = 0};
      const int found = poll(&ready, 1, static_cast<int>(left));
      if (found < 0 && errno == EINTR) continue;
      if (found <= 0) break;
      std::array<char, 1024> part{};
      const ssize_t got = read(ends[0], part.data(), part.size());
      if (got < 0 && errno == EINTR) continue;
      if (got < 0) break;
      complete = got == 0;
      text.append(part.data(), static_cast<std::size_t>(got));
    }
    if (!complete) {
      kill(child, SIGKILL);
      text.clear();
    }
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
  }
  close(ends[0]);
  return parse_graphics_cards(text);
}

}  // namespace nde

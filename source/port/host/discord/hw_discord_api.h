#pragma once
#include <cstdint>
// Versioned local ABI between the game and its Discord provider DLL. Only two
// lines of public text cross it: no account, lobby or SDK types.
struct HwDiscordProvider {
  std::uint32_t size, version;
  void* (*create)(std::uint64_t application_id);
  void (*pump)(void*);
  void (*publish)(void*, const char* details, const char* state);
  void (*clear)(void*);
  bool (*failed)(void*);
};
using HwDiscordProviderEntry = const HwDiscordProvider* (*)();

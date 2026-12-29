#pragma once
#include <array>
#include <algorithm>
#include <cstdint>

namespace rexglue_guide::uno_online_wire {
inline constexpr std::array<uint8_t, 8> kRulesTag{'U','N','O','R',0,0,0,1};

inline bool HasCurrentRules(const uint8_t* online) {
  return std::equal(kRulesTag.begin(), kRulesTag.end(), online + 12);
}
inline void MarkCurrentRules(uint8_t* online) {
  std::copy(kRulesTag.begin(), kRulesTag.end(), online + 12);
}
inline bool IsOnlineKid(uint8_t byte) { return (byte & 0xF0) == 0x80; }
}

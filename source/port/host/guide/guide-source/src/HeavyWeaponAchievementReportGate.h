#pragma once
#include <cstdint>
#include <string_view>
namespace rexglue_guide::heavy_weapon_achievement_report {
inline constexpr bool Matches(std::uint64_t request_generation,std::uint64_t current_generation,
   std::uint64_t request_owner,std::uint64_t current_owner,
   std::string_view request_title,std::string_view current_title,bool signed_in) noexcept {
 return signed_in && request_owner && request_owner==current_owner &&
        request_generation==current_generation && request_title=="58410810" &&
        request_title==current_title;
}
}

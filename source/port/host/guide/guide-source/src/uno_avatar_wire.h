#pragma once
// UNO avatar previews: fixed pixels only. No model, profile, filename, webcam, or codec input.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace rexglue_guide::net::avatar_wire {
constexpr std::array<uint8_t, 4> kTag{'U','N','A','1'};
inline constexpr size_t kSide = 48;
inline constexpr size_t kChunks = 3;
inline constexpr size_t kSize = kSide * kSide;
inline constexpr size_t kPart = kSize / kChunks;
inline constexpr size_t kHeader = 10;
using Pixels = std::array<uint8_t, kSize>;
using Packet = std::array<uint8_t, kHeader + kPart>;
enum class Kind : uint8_t { kReceive = 1, kClear = 2, kPixels = 3 };
struct Data { Kind kind; uint32_t frame; uint8_t part; std::span<const uint8_t> pixels; };
inline bool IsAvatar(std::span<const uint8_t> in) {
  return in.size() >= kTag.size() && std::equal(kTag.begin(), kTag.end(), in.begin());
}
inline bool Read(std::span<const uint8_t> in, Data& out) {
  if (!IsAvatar(in) || in.size() < kHeader) return false;
  const auto kind = static_cast<Kind>(in[4]);
  const auto frame = (uint32_t(in[5])<<24) | (uint32_t(in[6])<<16) |
                     (uint32_t(in[7])<<8) | uint32_t(in[8]);
  const uint8_t part = in[9];
  if (kind == Kind::kPixels) {
    if (!frame || part >= kChunks || in.size() != kHeader + kPart) return false;
  } else if (in.size() != kHeader || part != 0 ||
             !((kind == Kind::kReceive && !frame) || (kind == Kind::kClear && frame))) return false;
  out = {kind, frame, part, in.subspan(kHeader)};
  return true;
}
inline size_t Write(Packet& out, Kind kind, uint32_t frame = 0,
                    size_t part = 0, const Pixels* pixels = nullptr) {
  if (kind == Kind::kPixels ? (!pixels || !frame || part >= kChunks) :
      (part || pixels || !((kind == Kind::kReceive && !frame) ||
                            (kind == Kind::kClear && frame)))) return 0;
  std::copy(kTag.begin(), kTag.end(), out.begin());
  out[4] = uint8_t(kind); out[5]=uint8_t(frame>>24); out[6]=uint8_t(frame>>16);
  out[7]=uint8_t(frame>>8); out[8]=uint8_t(frame); out[9]=uint8_t(part);
  if (kind == Kind::kPixels)
    std::copy_n(pixels->begin() + part * kPart, kPart, out.begin() + kHeader);
  return kind == Kind::kPixels ? out.size() : kHeader;
}
inline bool Newer(uint32_t frame, uint32_t prior) {
  return !prior || (frame != prior && (frame - prior) < 0x80000000u);
}
struct Assembly {
  uint32_t serial{};
  uint8_t seen{};
  Pixels pixels{};
  bool Clear(uint32_t frame) {
    if (!Newer(frame, serial)) return false;
    serial=frame; seen=(1 << kChunks)-1;
    return true;
  }
  bool Add(const Data& data) {
    if (data.kind != Kind::kPixels || data.part >= kChunks ||
        data.pixels.size() != kPart || !data.frame) return false;
    if (data.frame != serial) {
      if (!Newer(data.frame, serial)) return false;
      serial=data.frame; seen=0;
    }
    const uint8_t mask = 1 << data.part;
    if (seen & mask) return false;
    std::copy(data.pixels.begin(), data.pixels.end(), pixels.begin() + kPart * data.part);
    seen |= mask;
    return seen == (1 << kChunks)-1;
  }
};
inline bool Pack(std::span<const uint8_t> rgba, unsigned w, unsigned h, Pixels& p) {
  if (!w || !h || w > 512 || h > 512 || rgba.size() != size_t(w) * h * 4) return false;
  for (size_t y = 0; y < kSide; ++y) for (size_t x = 0; x < kSide; ++x) {
    const auto i = ((y*h/kSide)*w + x*w/kSide)*4;
    const unsigned a=rgba[i+3];
    const auto tint = [&](size_t channel, unsigned bg) {
      return (rgba[i+channel]*a + bg*(255-a)+127)/255;
    };
    p[y*kSide+x] = uint8_t((tint(0,25)&224) | ((tint(1,19)&224)>>3) | (tint(2,37)>>6));
  }
  return true;
}
inline std::array<uint8_t,kSize*4> Expand(const Pixels& p) {
  std::array<uint8_t,kSize*4> out{};
  for (size_t i = 0; i < p.size(); ++i) {
    out[i*4+0]=uint8_t(((p[i]>>5)&7)*255/7);
    out[i*4+1]=uint8_t(((p[i]>>2)&7)*255/7);
    out[i*4+2]=uint8_t((p[i]&3)*85);
    out[i*4+3]=255;
  }
  return out;
}
}


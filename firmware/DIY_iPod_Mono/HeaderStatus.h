#pragma once
#include <stdint.h>

namespace HeaderStatus {
enum class Primary : uint8_t { None, Wifi, Playing, Paused };

constexpr int kFirstSlot = 3;
constexpr int kSecondSlot = 20;
constexpr int kHoldWidth = 9;
constexpr int kTitleLeft = 34;
static_assert(kSecondSlot + kHoldWidth <= kTitleLeft, "HOLD icon must fit before the title");

struct Layout {
  Primary primary;
  int holdX;
};

constexpr Layout layout(bool held, bool playing, bool paused, uint8_t wifiBars, bool nowPlaying) {
  const auto primary = playing ? (paused ? Primary::Paused : Primary::Playing) :
    (wifiBars && !nowPlaying ? Primary::Wifi : Primary::None);
  return {primary, held ? (primary == Primary::None ? kFirstSlot : kSecondSlot) : -1};
}
}

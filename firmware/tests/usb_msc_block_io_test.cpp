#include "UsbMscBlockIo.h"
#include <algorithm>
#include <array>
#include <cassert>

using namespace UsbMscBlockIo;

struct Card {
  std::array<uint8_t, 3 * BLOCK_BYTES> sectors{};
  bool writeFails = false, flushFails = false;
  unsigned flushCalls = 0;

  bool readSector(uint32_t lba, uint8_t* dest) {
    assert(lba < sectors.size() / BLOCK_BYTES);
    std::copy_n(sectors.data() + lba * BLOCK_BYTES, BLOCK_BYTES, dest);
    return true;
  }

  bool writeSector(uint32_t lba, const uint8_t* src) {
    assert(lba < sectors.size() / BLOCK_BYTES);
    if (writeFails) return false;
    std::copy_n(src, BLOCK_BYTES, sectors.data() + lba * BLOCK_BYTES);
    return true;
  }

  bool syncDevice() {
    ++flushCalls;
    return !flushFails;
  }
};

int main() {
  assert(validRange(3, 0, 500, 530));
  assert(validRange(3, 2, 511, 1));
  assert(!validRange(3, 2, 511, 2));
  assert(!validRange(3, 0, 512, 1));
  assert(!validRange(3, 3, 0, 1));
  assert(!validRange(3, UINT32_MAX, 0, 1));
  assert(!validRange(UINT32_MAX, 0, 0, UINT32_MAX));
  assert(!validRange(3, 0, 0, 0));

  Card card;
  card.sectors.fill(0xA5);
  std::array<uint8_t, 530> bytes;
  bytes.fill(0x5A);
  assert(transfer(card, true, 0, 500, bytes.data(), bytes.size()));
  assert(card.flushCalls == 1);
  assert(card.sectors[499] == 0xA5 && card.sectors[1030] == 0xA5);
  assert(std::all_of(card.sectors.begin() + 500, card.sectors.begin() + 1030,
      [](uint8_t v) { return v == 0x5A; }));
  bytes.fill(0);
  assert(transfer(card, false, 0, 500, bytes.data(), bytes.size()));
  assert(card.flushCalls == 1 && std::all_of(bytes.begin(), bytes.end(),
      [](uint8_t v) { return v == 0x5A; }));

  card.writeFails = true;
  assert(!transfer(card, true, 0, 0, bytes.data(), BLOCK_BYTES));
  card.writeFails = false;
  card.flushFails = true;
  assert(!transfer(card, true, 0, 0, bytes.data(), BLOCK_BYTES));
  assert(card.flushCalls == 2);
}

#pragma once
#include <stdint.h>
#include <string.h>

namespace UsbMscBlockIo {
constexpr uint32_t BLOCK_BYTES = 512;

inline bool validRange(uint32_t sectors, uint32_t lba, uint32_t offset, uint32_t count) {
  return offset < BLOCK_BYTES &&
      count > 0 && count <= INT32_MAX &&
      uint64_t(lba) * BLOCK_BYTES + offset + count <= uint64_t(sectors) * BLOCK_BYTES;
}

template<class Card>
bool transfer(Card& card, bool write, uint32_t lba, uint32_t offset, uint8_t* data, uint32_t count) {
  uint8_t scratch[BLOCK_BYTES];
  while (count) {
    uint32_t chunk = BLOCK_BYTES - offset;
    if (chunk > count) chunk = count;
    if (chunk == BLOCK_BYTES) {
      if (write ? !card.writeSector(lba, data) : !card.readSector(lba, data)) return false;
    } else {
      if (!card.readSector(lba, scratch)) return false;
      if (write) {
        memcpy(scratch + offset, data, chunk);
        if (!card.writeSector(lba, scratch)) return false;
      } else {
        memcpy(data, scratch + offset, chunk);
      }
    }
    lba++;
    offset = 0;
    data += chunk;
    count -= chunk;
  }
  return !write || card.syncDevice();
}
}

#pragma once
#include <SD.h>
#include "Config.h"

// MPB1: 12-byte header, then (duration in ms, little-endian RGB565 frame).
class BootLogoAsset {
public:
  static constexpr char Path[]="/MonoPod/bootlogo.mpb";
  static constexpr uint16_t Width=160,Height=128,MaxFrames=60;
  static constexpr size_t PixelBytes=(size_t)Width*Height*2;
  static constexpr size_t MaxBytes=12+MaxFrames*(2+PixelBytes);
  bool open(const char* path);
  void close(){file.close();count=0;}
  bool frame(uint16_t index,uint16_t* pixels);
  uint16_t frameCount() const{return count;}
  uint16_t endTime(uint16_t index) const{return ends[index];}
private:
  File file;
  uint16_t count=0,ends[MaxFrames]={};
};

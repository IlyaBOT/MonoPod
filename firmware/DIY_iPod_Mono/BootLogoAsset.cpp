#include "BootLogoAsset.h"
#include <cstring>

namespace {
uint16_t read16(const uint8_t* bytes){return (uint16_t)bytes[0]|((uint16_t)bytes[1]<<8);}
constexpr size_t kHeaderBytes=12;
constexpr size_t kFrameBytes=2+BootLogoAsset::PixelBytes;
}

bool BootLogoAsset::open(const char* path){
  close();
  file=SD.open(path,FILE_READ);
  if(!file)return false;
  uint8_t header[kHeaderBytes];
  if(file.read(header,sizeof(header))!=sizeof(header)||memcmp(header,"MPB1",4)||
     read16(header+4)!=Width||read16(header+6)!=Height||read16(header+10)){
    close();return false;
  }
  const uint16_t frames=read16(header+8);
  if(!frames||frames>MaxFrames||file.size()!=kHeaderBytes+frames*kFrameBytes){
    close();return false;
  }
  uint32_t duration=0;
  for(uint16_t i=0;i<frames;++i){
    uint8_t delayBytes[2];
    if(!file.seek(kHeaderBytes+i*kFrameBytes)||file.read(delayBytes,2)!=2){
      close();return false;
    }
    const uint16_t delayMs=read16(delayBytes);
    duration+=delayMs;
    if((frames>1 && delayMs<20)||duration>Config::BOOT_LOGO_MIN_MS){
      close();return false;
    }
    ends[i]=(uint16_t)duration;
  }
  count=frames;
  return true;
}

bool BootLogoAsset::frame(uint16_t index,uint16_t* pixels){
  if(index>=count||!pixels||!file.seek(kHeaderBytes+index*kFrameBytes+2))return false;
  auto* dest=reinterpret_cast<uint8_t*>(pixels);
  for(size_t done=0;done<PixelBytes;){
    const size_t chunk=min((size_t)4096,PixelBytes-done);
    const int n=file.read(dest+done,chunk);
    if(n<=0)return false;
    done+=(size_t)n;
  }
  return true;
}

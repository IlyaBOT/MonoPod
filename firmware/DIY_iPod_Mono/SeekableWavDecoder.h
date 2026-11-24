#pragma once
#include <AudioGeneratorWAV.h>
#include <limits.h>

class SeekableWavDecoder : public AudioGeneratorWAV {
public:
  bool begin(AudioFileSource* source, AudioOutput* sink) override {
    if(!AudioGeneratorWAV::begin(source,sink))return false;
    // begin() has parsed the RIFF chunks but has not buffered any PCM.
    dataOffset=source->getPos();
    const uint32_t fileSize=source->getSize();
    const uint32_t available=fileSize>dataOffset?fileSize-dataOffset:0;
    frameBytes=channels*(bitsPerSample/8);
    dataBytes=available<availBytes?available:availBytes;
    dataBytes-=dataBytes%frameBytes;
    availBytes=dataBytes;
    lastSample[0]=lastSample[1]=0;
    return true;
  }

  uint32_t durationSeconds() const {
    if(!frameBytes || !sampleRate)return 0;
    const uint64_t frames=dataBytes/frameBytes;
    // Round up so the final partially filled second remains reachable.
    return (uint32_t)((frames+sampleRate-1)/sampleRate);
  }

  bool seekToSecond(uint32_t seconds) {
    if(!running || !frameBytes || !sampleRate)return false;
    const uint64_t frame=(uint64_t)seconds*sampleRate;
    if(frame>=dataBytes/frameBytes)return false;
    const uint32_t relative=(uint32_t)(frame*frameBytes);
    const uint64_t absolute=(uint64_t)dataOffset+relative;
    if(absolute>INT32_MAX || !file->seek((int32_t)absolute,SEEK_SET))return false;
    availBytes=dataBytes-relative;
    buffPtr=buffLen=0;
    lastSample[0]=lastSample[1]=0;
    return true;
  }

private:
  uint32_t dataOffset=0,dataBytes=0;
  uint8_t frameBytes=0;
};

#include "SeekableWavDecoder.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>

class MemoryWav : public AudioFileSource {
public:
  std::vector<uint8_t> bytes;
  uint32_t cursor=0;
  bool opened=true;

  uint32_t read(void *data, uint32_t length) override {
    if(!opened)return 0;
    length=std::min(length,(uint32_t)bytes.size()-cursor);
    std::memcpy(data,bytes.data()+cursor,length);
    cursor+=length;
    return length;
  }
  bool seek(int32_t offset,int whence) override {
    int64_t target=offset;
    if(whence==SEEK_CUR)target+=cursor;
    if(whence==SEEK_END)target+=bytes.size();
    if(!opened || target<0 || (uint64_t)target>bytes.size())return false;
    cursor=target;
    return true;
  }
  bool isOpen() override {return opened;}
  bool close() override {opened=false;return true;}
  uint32_t getSize() override {return bytes.size();}
  uint32_t getPos() override {return cursor;}
};

class Samples : public AudioOutput {
public:
  size_t limit=3;
  std::vector<int16_t> left;
  bool begin() override {return true;}
  bool stop() override {return true;}
  bool ConsumeSample(int16_t stereo[2]) override {
    if(left.size()>=limit)return false;
    left.push_back(stereo[0]);
    return true;
  }
};

static void u16(std::vector<uint8_t>& bytes,uint16_t n){
  bytes.push_back(n & 0xff);bytes.push_back(n>>8);
}

static void u32(std::vector<uint8_t>& bytes,uint32_t n){
  u16(bytes,n & 0xffff);u16(bytes,n>>16);
}

static void tag(std::vector<uint8_t>& bytes,const char name[5]){
  bytes.insert(bytes.end(),name,name+4);
}

static MemoryWav makeWav(){
  MemoryWav source;
  auto& bytes=source.bytes;
  tag(bytes,"RIFF");u32(bytes,0);tag(bytes,"WAVE");
  tag(bytes,"fmt ");u32(bytes,16);u16(bytes,1);u16(bytes,2);
  u32(bytes,6);u32(bytes,24);u16(bytes,4);u16(bytes,16);
  // Valid optional RIFF chunk means PCM starts at byte 56 rather than 44.
  tag(bytes,"JUNK");u32(bytes,4);u32(bytes,0);
  tag(bytes,"data");u32(bytes,55);
  for(uint16_t frame=0;frame<13;frame++){
    u16(bytes,100+frame);u16(bytes,200+frame);
  }
  // A partial stereo frame, followed by chunk padding and a trailing chunk.
  u32(bytes,0xfefefefe);
  tag(bytes,"LIST");u32(bytes,4);tag(bytes,"INFO");
  const uint32_t riffLength=bytes.size()-8;
  for(int i=0;i<4;i++)bytes[4+i]=(riffLength>>(i*8)) & 0xff;
  return source;
}

int main(){
  auto file=makeWav();
  Samples output;
  SeekableWavDecoder wav;
  assert(wav.begin(&file,&output));
  assert(file.getPos()==56);
  assert(wav.durationSeconds()==3); // 13 frames at 6 Hz include a third partial second.
  assert(wav.loop());               // Buffer holds samples from before the seek.
  assert(output.left==std::vector<int16_t>({0,100,101}));
  assert(!wav.seekToSecond(3));
  assert(wav.seekToSecond(2));
  assert(file.getPos()==56+12*4);
  output.left.clear();
  output.limit=20;
  assert(!wav.loop());
  assert(output.left==std::vector<int16_t>({0,112})); // stale PCM and trailing chunks are excluded.

  auto truncated=makeWav();
  truncated.bytes.resize(56+49);
  SeekableWavDecoder cropped;
  assert(cropped.begin(&truncated,&output));
  assert(cropped.durationSeconds()==2);
  assert(!cropped.seekToSecond(2));
  assert(cropped.seekToSecond(1));
  assert(truncated.getPos()==56+6*4);
  assert(cropped.stop());
}

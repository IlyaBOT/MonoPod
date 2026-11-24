#pragma once
#include <stddef.h>
#include <stdint.h>

namespace DeviceName {
constexpr char Default[]="MonoPod";
constexpr size_t MaxCharacters=12;

inline bool valid(const char* text,size_t length) {
  if(!length||length>4*MaxCharacters)return false;
  size_t i=0,count=0;
  while(i<length){
    const uint8_t first=(uint8_t)text[i++];
    uint32_t code=first;
    uint32_t minimum=0;
    size_t extra=0;
    if(first>=0xf0 && first<=0xf4){code=first&7;minimum=0x10000;extra=3;}
    else if(first>=0xe0 && first<=0xef){code=first&15;minimum=0x800;extra=2;}
    else if(first>=0xc2 && first<=0xdf){code=first&31;minimum=0x80;extra=1;}
    else if(first>=0x80)return false;
    if(extra>length-i)return false;
    while(extra--){
      const uint8_t next=(uint8_t)text[i++];
      if((next&0xc0)!=0x80)return false;
      code=(code<<6)|(next&63);
    }
    if(code<minimum||code>0x10ffff||(code>=0xd800&&code<=0xdfff)||
       code<32||(code>=127&&code<=159)||++count>MaxCharacters)return false;
  }
  return true;
}
}

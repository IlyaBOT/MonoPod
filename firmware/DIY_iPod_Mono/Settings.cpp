#include "Settings.h"
#include "Config.h"
SettingsStore settings;
namespace {
constexpr uint8_t kRepeatMask=0x03;
constexpr uint8_t kShuffleBit=0x04;
}
void SettingsStore::begin() {
  pref.begin("monopod",false);
  data.volume=constrain((int)pref.getUChar("vol",30),0,100);
  data.shuffle=pref.getBool("shuffle",false);
  data.repeat=(RepeatMode)constrain((int)pref.getUChar("repeat",0),0,2);
  data.backlightSeconds=pref.getUChar("bklight",10);
  if(data.backlightSeconds!=5 && data.backlightSeconds!=10 && data.backlightSeconds!=15 &&
     data.backlightSeconds!=30 && data.backlightSeconds!=60) data.backlightSeconds=10;
  data.backlightBrightness=constrain((int)pref.getUChar("blpct",75),5,100);
  // v0.4 new key: do NOT read legacy clickmode (it encoded hardware Piezo/Haptic).
  data.clicker=(ClickerMode)constrain((int)pref.getUChar("clickroute",(uint8_t)ClickerMode::Buzzer),0,3);
  data.fontSmoothing=pref.getBool("fontAA",false);
  data.usbMode=(UsbMode)constrain((int)pref.getUChar("usbmode",(uint8_t)UsbMode::ITunes),0,1);
  // A card upgraded from an earlier build can already have a custom theme.
  data.themePreset=constrain((int)pref.getUChar("theme",ThemePresets::Custom),0,ThemePresets::Custom);
  const String name=pref.getString("deviceName",DeviceName::Default);
  if(DeviceName::valid(name.c_str(),name.length()))data.deviceName=name;
  publishPlaybackOptions();
}
void SettingsStore::publishPlaybackOptions(){
  publishedPlayback.store(
    static_cast<uint8_t>(data.repeat) | (data.shuffle?kShuffleBit:0),std::memory_order_relaxed);
}
SettingsStore::PlaybackOptions SettingsStore::playbackOptions() const{
  // An atomic snapshot lets the decoding core observe both options together.
  const uint8_t bits=publishedPlayback.load(std::memory_order_relaxed);
  return {static_cast<RepeatMode>(bits&kRepeatMask),(bits&kShuffleBit)!=0};
}
void SettingsStore::markDirty() { publishPlaybackOptions();dirty=true;updated=millis(); }
void SettingsStore::loop() {if(dirty && millis()-updated>=1800) saveNow();}
void SettingsStore::saveNow() {
  if(!dirty) return;
  pref.putUChar("vol",data.volume);pref.putBool("shuffle",data.shuffle);
  pref.putUChar("repeat",(uint8_t)data.repeat);
  pref.putUChar("bklight",data.backlightSeconds);
  pref.putUChar("blpct",data.backlightBrightness);
  pref.putUChar("clickroute",(uint8_t)data.clicker);
  pref.putUChar("usbmode",(uint8_t)data.usbMode);
  pref.putUChar("theme",data.themePreset);pref.putBool("fontAA",data.fontSmoothing);
  dirty=false;
}

void SettingsStore::resetDefaults(){
  data=SettingsState{};
  setDeviceName(DeviceName::Default);
  markDirty();saveNow();
}

bool SettingsStore::setDeviceName(const String& name){
  String value=name;
  value.trim();
  if(value.isEmpty())value=DeviceName::Default;
  if(!DeviceName::valid(value.c_str(),value.length()))return false;
  if(pref.putString("deviceName",value)!=value.length())return false;
  data.deviceName=value;
  return true;
}

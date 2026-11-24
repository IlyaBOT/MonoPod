#pragma once
#include "Types.h"
#include <Preferences.h>
#include <atomic>
class SettingsStore {
public:
  struct PlaybackOptions {RepeatMode repeat;bool shuffle;};
  SettingsState data;
  void begin();
  void markDirty();
  void loop();
  void saveNow();
  void resetDefaults();
  bool setDeviceName(const String& name);
  PlaybackOptions playbackOptions() const;
private:
  Preferences pref;
  bool dirty=false;
  uint32_t updated=0;
  std::atomic<uint8_t> publishedPlayback{0};
  void publishPlaybackOptions();
};
extern SettingsStore settings;

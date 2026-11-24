#include "AudioEngine.h"
#include "Config.h"
#include "Library.h"
#include "Settings.h"
#include "SeekableWavDecoder.h"
#include <math.h>
#if FEATURE_FLAC
#include "SeekableFlacDecoder.h"
#endif

class AudioEngineGuard {
public:
  explicit AudioEngineGuard(const AudioEngine &engine):mutex_(engine.mutex){
    if(mutex_)xSemaphoreTakeRecursive(mutex_,portMAX_DELAY);
  }
  ~AudioEngineGuard(){if(mutex_)xSemaphoreGiveRecursive(mutex_);}
private:SemaphoreHandle_t mutex_;
};
#define AUDIO_LOCK() AudioEngineGuard audioGuard(*this)
#include <AudioGeneratorMP3.h>
#if FEATURE_FLAC
#include <AudioGeneratorFLAC.h>
#endif
#if FEATURE_AAC
#include <AudioGeneratorAAC.h>
#endif
#if FEATURE_BLUETOOTH
#include "BluetoothOutput.h"
static BluetoothAudioOutput btOutput;
#endif
#if MONOPOD_BOARD == MONOPOD_BOARD_ESP32_S3
static constexpr uint16_t i2sBufferCount=24;
static constexpr uint16_t i2sBufferBytes=512;
#else
// Keep ESP8266Audio's default DMA size for the classic ESP32.
static constexpr uint16_t i2sBufferCount=5;
static constexpr uint16_t i2sBufferBytes=2304;
#endif
static constexpr uint16_t i2sBufferedFrames=i2sBufferCount*i2sBufferBytes/4;

AudioEngine player;
bool AudioEngine::active() const{AUDIO_LOCK();return activeTrack>=0;}
bool AudioEngine::paused() const{AUDIO_LOCK();return pausedState;}
int AudioEngine::current() const{AUDIO_LOCK();return activeTrack;}
uint32_t AudioEngine::playbackGeneration() const{AUDIO_LOCK();return activeTrack<0?0:trackGeneration;}
uint32_t AudioEngine::ordinal() const{AUDIO_LOCK();return queuePos>=0?(uint32_t)queuePos+1:0;}
uint32_t AudioEngine::queueSize() const{AUDIO_LOCK();return (uint32_t)queue.size();}
String AudioEngine::errorText() const{AUDIO_LOCK();return error;}
bool AudioEngine::backgroundSuspended() const{AUDIO_LOCK();return backgroundSuspended_;}
bool AudioEngine::idleForSleep() const{
  AUDIO_LOCK();
  return !backgroundSuspended_ && (!decoder || pausedState) && (!clickMix || clickMix->idle());
}
AudioOutput* AudioEngine::externalAudioSink() const{AUDIO_LOCK();return sink;}
bool AudioEngine::begin() {
  if(!mutex)mutex=xSemaphoreCreateRecursiveMutex();
  if(!mutex){error="Audio mutex allocation failed";return false;}
  AUDIO_LOCK();
  i2s=new AudioOutputI2S();
  if(!i2s){error="Cannot allocate I2S";return false;}
  i2s->SetPinout(Config::PIN_I2S_BCLK,Config::PIN_I2S_LRC,Config::PIN_I2S_DATA);
  i2s->SetBuffers(i2sBufferCount,i2sBufferBytes);
  clickMix=new ClickMixOutput(i2s,i2sBufferedFrames);
  if(!clickMix){error="Cannot allocate click mixer";return false;}
  sink=clickMix;
  clickMix->SetRate(44100);
  clickMix->SetChannels(2);
  setVolume(settings.data.volume);
  // Idle UI clicks work even before the first track is started.
  return clickMix->begin();
}
void AudioEngine::headphoneClick(uint16_t frequency,uint8_t durationMs){
  AUDIO_LOCK();
#if FEATURE_AUDIO
  if(clickMix && !backgroundSuspended_ && (!decoder || pausedState)){
    clickMix->trigger(frequency,durationMs);
  }
#else
  (void)frequency; (void)durationMs;
#endif
}
void AudioEngine::stopHeadphoneClick(){
  AUDIO_LOCK();
  if(clickMix)clickMix->cancelClick();
}
void AudioEngine::setVolume(uint8_t v){
  AUDIO_LOCK();
  float gain=(constrain((int)v,0,(int)Config::MAX_VOLUME)/100.0f);
  // 1.5-power taper: 30% remains audible (older square-law mapped it
  // to just 9% amplitude). 0 stays exactly silent; 100 stays unity gain.
  gain=gain*sqrtf(gain);
  if(i2s)i2s->SetGain(gain);
#if FEATURE_BLUETOOTH
  btOutput.SetGain(gain);
#endif
}
void AudioEngine::releaseDecoder() {
  if(decoder){decoder->stop();delete decoder;decoder=nullptr;}
  wavDecoder=nullptr;
#if FEATURE_FLAC
  if(flacBuffer){delete flacBuffer;flacBuffer=nullptr;}
  if(flacCleanSource){delete flacCleanSource;flacCleanSource=nullptr;}
#endif
  if(source){source->close();delete source;source=nullptr;}
}
void AudioEngine::stop() {
  AUDIO_LOCK();
  releaseDecoder();activeTrack=-1;pausedState=false;queuePos=-1;queue.clear();
}
bool AudioEngine::startFile(size_t index,bool newPlayback) {
  releaseDecoder();pausedState=false;pausedMs=0;seekBaseSeconds=0;
  if(index>=media.size())return false;
  const Track &t=media.at(index);
  source=new AudioFileSourceSD(t.path.c_str());
  if(!source || !source->isOpen()){error="Cannot open "+t.path;releaseDecoder();activeTrack=-1;return false;}
  String p=t.path;p.toLowerCase();
  if(p.endsWith(".mp3"))decoder=new AudioGeneratorMP3();
  else if(p.endsWith(".wav"))decoder=wavDecoder=new SeekableWavDecoder();
#if FEATURE_FLAC
  else if(p.endsWith(".flac")){
    flacCleanSource=new FlacPictureSkipSource(source);
    if(!flacCleanSource || !flacCleanSource->valid()){
      error="Malformed FLAC metadata";releaseDecoder();activeTrack=-1;return false;
    }
    if(flacCleanSource->skippedPictures())
      MONOPOD_LOG.printf("FLAC: ignored %u artwork block(s), %lu bytes (no allocation)\n",
        flacCleanSource->skippedPictures(),(unsigned long)flacCleanSource->skippedBytes());
    flacBuffer=new ChunkedFlacSource(flacCleanSource);
    if(flacBuffer)MONOPOD_LOG.printf("FLAC: compressed buffer=%lu KiB, free PSRAM=%lu KiB\n",
      (unsigned long)(flacBuffer->capacityBytes()/1024),
      (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)/1024));
    // No full-file prefetch: buffer is filled on demand in small SD chunks.
    decoder=new SeekableFlacDecoder();
  }
#endif
#if FEATURE_AAC
  else if(p.endsWith(".aac"))decoder=new AudioGeneratorAAC();
#endif
  else{error="Unsupported format";releaseDecoder();activeTrack=-1;return false;}
  if(!decoder){error="Decoder allocation failed";releaseDecoder();activeTrack=-1;return false;}
  AudioFileSource *decoderSource=source;
#if FEATURE_FLAC
  if(flacBuffer)decoderSource=flacBuffer;
#endif
  if(!decoder->begin(decoderSource,sink)){error="Decoder begin failed";releaseDecoder();activeTrack=-1;return false;}
  if(newPlayback && ++trackGeneration==0)++trackGeneration;
  activeTrack=(int)index;playStarted=millis();error="";return true;
}
bool AudioEngine::play(size_t libraryIndex,const std::vector<size_t>& context){
  AUDIO_LOCK();
  if(!sink){error="Audio disabled or output not initialized";return false;}
  queue=context;
  if(queue.empty())media.allIndices(queue);
  queuePos=-1;for(size_t i=0;i<queue.size();i++)if(queue[i]==libraryIndex){queuePos=(int)i;break;}
  if(queuePos<0){queue.insert(queue.begin(),libraryIndex);queuePos=0;}
  return startFile(libraryIndex);
}
void AudioEngine::pauseToggle(){
  AUDIO_LOCK();
  if(!active())return;
  if(pausedState){pausedMs+=millis()-pauseStarted;pausedState=false;}
  else{pausedState=true;pauseStarted=millis();}
}
uint32_t AudioEngine::elapsedSeconds() const {
  AUDIO_LOCK();
  if(!active())return 0;
  uint32_t end=pausedState?pauseStarted:millis();
  return seekBaseSeconds+(end-playStarted-pausedMs)/1000;
}
uint32_t AudioEngine::durationSeconds() const {
  AUDIO_LOCK();
  if(activeTrack<0 || (size_t)activeTrack>=media.size())return 0;
  if(wavDecoder)return wavDecoder->durationSeconds();
  return media.at((size_t)activeTrack).durationSeconds;
}
uint32_t AudioEngine::remainingSeconds() const {
  uint32_t duration=durationSeconds();
  uint32_t elapsed=elapsedSeconds();
  return duration>elapsed?duration-elapsed:0;
}
void AudioEngine::resetSeekPosition(uint32_t seconds,bool paused){
  if(clickMix)clickMix->discardQueuedAudio();
  seekBaseSeconds=seconds;playStarted=millis();pausedMs=0;
  pausedState=paused;pauseStarted=playStarted;
}
bool AudioEngine::seekSeconds(uint32_t seconds,uint32_t expectedGeneration){
  AUDIO_LOCK();
  if(!active() || !source || !decoder)return false;
  if(expectedGeneration && expectedGeneration!=trackGeneration)return false;
  const uint32_t duration=durationSeconds();
  if(duration==0)return false;
  seconds=min(seconds,duration-1);
  const bool wasPaused=pausedState;
  if(wavDecoder){
    if(!wavDecoder->seekToSecond(seconds))return false;
    resetSeekPosition(seconds,wasPaused);
    return true;
  }
  String path=media.at((size_t)activeTrack).path;path.toLowerCase();
#if FEATURE_FLAC
  if(path.endsWith(".flac")){
    const Track &track=media.at((size_t)activeTrack);
    if(!track.flacSampleRate || !track.flacTotalSamples)return false;
    uint64_t sample=(uint64_t)seconds*track.flacSampleRate;
    if(sample>=track.flacTotalSamples)sample=track.flacTotalSamples-1;
    SeekableFlacDecoder *flac=static_cast<SeekableFlacDecoder*>(decoder);
    if(!flac->seekToSample(sample)){
      // A failed libFLAC seek may leave its internal state in SEEK_ERROR.
      // Recreate the decoder rather than trying to continue corrupted state.
      const int index=activeTrack;
      if(startFile((size_t)index,false))resetSeekPosition(0,wasPaused);
      return false;
    }
    resetSeekPosition(seconds,wasPaused);
    return true;
  }
#endif
  if(!path.endsWith(".mp3"))return false;
  const uint32_t length=source->getSize();if(length<128)return false;
  const uint32_t position=(uint32_t)((uint64_t)length*seconds/duration);
  if(position>INT32_MAX)return false;
  const int index=activeTrack;
  // The MP3 decoder synchronizes to a frame near the estimated byte offset.
  if(!startFile((size_t)index,false))return false;
  if(!source->seek((int32_t)position,SEEK_SET)){
    if(startFile((size_t)index,false))resetSeekPosition(0,wasPaused);
    return false;
  }
  resetSeekPosition(seconds,wasPaused);
  return true;
}
bool AudioEngine::seekPercent(uint8_t pct){
  AUDIO_LOCK();
  pct=(uint8_t)constrain((int)pct,0,99);
  const uint32_t duration=durationSeconds();
  if(duration==0)return false;
  return seekSeconds((uint32_t)((uint64_t)duration*pct/100u));
}
uint8_t AudioEngine::approximateProgress() const {
  AUDIO_LOCK();
  if(!source || !source->getSize())return 0;
  if(durationSeconds())return (uint8_t)min(100UL,100UL*elapsedSeconds()/durationSeconds());
  return (uint8_t)min(100UL,(100UL*source->getPos())/source->getSize());
}
void AudioEngine::next(bool userInitiated){
  AUDIO_LOCK();
  if(queue.empty()||queuePos<0)return;
  const auto options=settings.playbackOptions();
  if(!userInitiated && options.repeat==RepeatMode::One){startFile(queue[queuePos]);return;}
  if(options.shuffle && queue.size()>1){
    int next=queuePos;while(next==queuePos)next=random(queue.size());queuePos=next;
  }else{
    queuePos++;
    if(queuePos>=(int)queue.size()){
      if(options.repeat==RepeatMode::All)queuePos=0;
      else{releaseDecoder();activeTrack=-1;return;}
    }
  }
  startFile(queue[queuePos]);
}
void AudioEngine::previous(){
  AUDIO_LOCK();
  if(!active())return;
  // No byte-accurate seek in this audio pipeline. Replay if >3s, otherwise previous.
  if(elapsedSeconds()>3){startFile(queue[queuePos]);return;}
  if(queuePos>0)queuePos--;
  else if(settings.playbackOptions().repeat==RepeatMode::All)queuePos=queue.size()-1;
  startFile(queue[queuePos]);
}
void AudioEngine::suspendBackground(bool suspend){
  AUDIO_LOCK();
  backgroundSuspended_=suspend;
  if(suspend && clickMix)clickMix->cancelClick();
}
bool AudioEngine::loop(){
  AUDIO_LOCK();
  if(backgroundSuspended_)return false;
  if(!decoder || pausedState){
    if(clickMix)clickMix->serviceIdle();
    return clickMix && !clickMix->idle();
  }
  if(decoder->isRunning()){
    if(!decoder->loop()){
      releaseDecoder();next(false);
    }
  }else {releaseDecoder();next(false);}
  return decoder!=nullptr;
}
 #if FEATURE_BLUETOOTH
bool AudioEngine::switchBluetooth(bool on){
  AUDIO_LOCK();
  if(on==bluetoothOn)return true;
  if(on && !btOutput.begin()){error="Bluetooth stack failed to start";return false;}

  int previous=activeTrack;
  std::vector<size_t> previousQueue=queue;
  releaseDecoder();activeTrack=-1;
  if(on){
    if(clickMix)clickMix->setTarget(&btOutput,BluetoothAudioOutput::CAPACITY);
    sink=clickMix;
    const float g=(settings.data.volume/100.0f);
    btOutput.SetGain(g*sqrtf(g));
    bluetoothOn=true;
  } else {
    if(clickMix)clickMix->setTarget(i2s,i2sBufferedFrames);
    sink=clickMix;bluetoothOn=false;
  }
  if(previous>=0)play(previous,previousQueue);
  return true;
}
#endif // FEATURE_BLUETOOTH

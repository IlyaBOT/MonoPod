#include "RuntimePower.h"
#include "Config.h"
#include "UI.h"
#include "Backlight.h"
#include "WiFiNetworks.h"
#include "WiFiSync.h"
#include "SyncMode.h"
#include "SyncFiles.h"
#include "UsbSync.h"
#include "UsbMassStorage.h"
#include "DevConsole.h"
#include "Input.h"
#include "AudioEngine.h"
#if MONOPOD_BOARD == MONOPOD_BOARD_ESP32_S3
#include <driver/gpio.h>
#include <esp_sleep.h>
#endif

namespace {
constexpr uint32_t kRadioIdleMs=90000;
#if MONOPOD_BOARD == MONOPOD_BOARD_ESP32_S3
constexpr uint64_t kIdleSampleUs=35000;

void sleepUntilInputSample(){
  const auto holdPin=static_cast<gpio_num_t>(Config::PIN_HOLD);
  // HOLD is level-triggered in sleep. Arm the opposite of its last polled state.
  const bool holdWake=gpio_wakeup_enable(
    holdPin,input.held()?GPIO_INTR_HIGH_LEVEL:GPIO_INTR_LOW_LEVEL)==ESP_OK;
  if(holdWake)esp_sleep_enable_gpio_wakeup();
#if FEATURE_TOUCH_WHEEL
  // The Arduino touch controller is configured in the RTC peripheral domain.
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_ON);
#endif
  if(esp_sleep_enable_timer_wakeup(kIdleSampleUs)==ESP_OK){
    // ADC and all six touch channels are sampled after the RTC timer wakes us.
    // Light-sleep preserves decoder, media index and current menu in RAM.
    esp_light_sleep_start();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  }
#if FEATURE_TOUCH_WHEEL
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_AUTO);
#endif
  if(holdWake){
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    gpio_wakeup_disable(holdPin);
  }
}
#endif
}

void RuntimePower::step(bool usbAttached){
  if(syncMode.active() || SyncFiles::busy() || usbSync.busy() || usbStorage.busy() ||
     wifiSync.pending() || wifiSync.busy() || wifiSync.otaUpdating())return;
  if(!ui.screenBlank()){
    wifiNetworks.wakeFromIdle();
    return;
  }
  if((uint32_t)(millis()-ui.screenBlankedAt())<kRadioIdleMs)return;
  wifiSync.stopDiscoveryForIdle();
  if(!wifiNetworks.powerDownForIdle())return;
#if MONOPOD_BOARD == MONOPOD_BOARD_ESP32_S3
  if(usbAttached || devConsole.hardwareDisabled() || input.activeInput() ||
     !backlight.dark() || !player.idleForSleep())return;
  sleepUntilInputSample();
#else
  (void)usbAttached;
#endif
}

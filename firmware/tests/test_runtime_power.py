from pathlib import Path
import shutil
import subprocess

import pytest


def test_light_sleep_keeps_playback_and_sync_awake(tmp_path):
    compiler = shutil.which("g++")
    if compiler is None:
        pytest.skip("g++ is required for the native runtime-power test")

    # Exercise the actual decision code, substituting only device services and ESP-IDF.
    firmware = Path(__file__).resolve().parents[1] / "DIY_iPod_Mono"
    for name in ("RuntimePower.cpp", "RuntimePower.h"):
        shutil.copyfile(firmware / name, tmp_path / name)
    headers = (
        "Config.h", "UI.h", "Backlight.h", "WiFiNetworks.h", "WiFiSync.h",
        "SyncMode.h", "SyncFiles.h", "UsbSync.h", "UsbMassStorage.h",
        "DevConsole.h", "Input.h", "AudioEngine.h", "driver/gpio.h", "esp_sleep.h",
    )
    for name in headers:
        destination = tmp_path / name
        destination.parent.mkdir(exist_ok=True)
        destination.write_text('#include "power_hal.h"\n')

    (tmp_path / "power_hal.h").write_text("""
#pragma once
#include <cstdint>
#include <cassert>
#define MONOPOD_BOARD_ESP32_S3 2
#define MONOPOD_BOARD MONOPOD_BOARD_ESP32_S3
#define FEATURE_TOUCH_WHEEL 1
namespace Config {constexpr int PIN_HOLD=21;}
inline uint32_t now=0, blankedAt=0;
inline unsigned sleeps=0, discoveryStops=0, radioStops=0, wakeScans=0;
inline bool blank=true, backlightDark=true, radioOff=false, audioIdle=false;
inline bool syncing=false, fileBusy=false, usbBusy=false, diskBusy=false;
inline bool consent=false, wifiBusy=false, ota=false, hold=false;
inline bool usingInput=false, hardwareOff=false, timerArmed=false;
inline bool holdWakeArmed=false, rtcOn=false, rtcGpioArmed=false;
inline int holdLevel=-1;
inline uint32_t millis(){return now;}
inline struct {
    bool screenBlank() const {return blank;}
    uint32_t screenBlankedAt() const {return blankedAt;}
} ui;
inline struct {bool dark() const {return backlightDark;}} backlight;
inline struct {
    bool powerDownForIdle(){radioOff=true;++radioStops;return true;}
    void wakeFromIdle(){if(radioOff){radioOff=false;++wakeScans;}}
} wifiNetworks;
inline struct {
    bool pending() const {return consent;}
    bool busy() const {return wifiBusy;}
    bool otaUpdating() const {return ota;}
    void stopDiscoveryForIdle(){++discoveryStops;}
} wifiSync;
inline struct {bool active() const {return syncing;}} syncMode;
namespace SyncFiles {inline bool busy(){return fileBusy;}}
inline struct {bool busy() const {return usbBusy;}} usbSync;
inline struct {bool busy() const {return diskBusy;}} usbStorage;
inline struct {bool hardwareDisabled() const {return hardwareOff;}} devConsole;
inline struct {
    bool held() const {return hold;}
    bool activeInput() const {return usingInput;}
} input;
inline struct {bool idleForSleep() const {return audioIdle;}} player;
using gpio_num_t=int;
enum {ESP_OK,GPIO_INTR_HIGH_LEVEL,GPIO_INTR_LOW_LEVEL,ESP_SLEEP_WAKEUP_TIMER,
      ESP_SLEEP_WAKEUP_GPIO,ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_ON,ESP_PD_OPTION_AUTO};
inline int gpio_wakeup_enable(int pin,int level){
    assert(pin==21);holdLevel=level;holdWakeArmed=true;return ESP_OK;
}
inline int esp_sleep_enable_gpio_wakeup(){rtcGpioArmed=true;return ESP_OK;}
inline int esp_sleep_enable_timer_wakeup(uint64_t us){
    assert(us==35000);timerArmed=true;return ESP_OK;
}
inline int esp_sleep_pd_config(int domain,int value){
    assert(domain==ESP_PD_DOMAIN_RTC_PERIPH);rtcOn=value==ESP_PD_OPTION_ON;return ESP_OK;
}
inline int esp_light_sleep_start(){
    assert(timerArmed && rtcGpioArmed && holdWakeArmed && rtcOn && radioOff);
    ++sleeps;return ESP_OK;
}
inline int esp_sleep_disable_wakeup_source(int source){
    if(source==ESP_SLEEP_WAKEUP_TIMER)timerArmed=false;
    else rtcGpioArmed=false;
    return ESP_OK;
}
inline int gpio_wakeup_disable(int pin){assert(pin==21);holdWakeArmed=false;return ESP_OK;}
""")
    (tmp_path / "run.cpp").write_text("""
#include "RuntimePower.h"
#include "power_hal.h"

int main(){
    now=89999;
    RuntimePower::step(false);
    assert(!radioOff && sleeps==0);
    now=90000;
    RuntimePower::step(false); // Playing: the radio can turn off but the CPU stays on.
    assert(radioOff && sleeps==0 && discoveryStops==1);
    audioIdle=true;
    bool* busyStates[]={&syncing,&fileBusy,&usbBusy,&diskBusy,&consent,&wifiBusy,&ota};
    for(bool* busy:busyStates){
        const auto previousStops=radioStops;
        *busy=true;RuntimePower::step(false);*busy=false;
        assert(sleeps==0 && radioStops==previousStops);
    }
    RuntimePower::step(true); // USB attached, even without a transfer.
    usingInput=true;RuntimePower::step(false);usingInput=false;
    hardwareOff=true;RuntimePower::step(false);hardwareOff=false;
    backlightDark=false;RuntimePower::step(false);backlightDark=true;
    assert(sleeps==0);
    RuntimePower::step(false);
    assert(sleeps==1 && holdLevel==GPIO_INTR_LOW_LEVEL);
    assert(!timerArmed && !rtcGpioArmed && !holdWakeArmed && !rtcOn);
    hold=true;
    RuntimePower::step(false);
    assert(sleeps==2 && holdLevel==GPIO_INTR_HIGH_LEVEL);
    blank=false;
    RuntimePower::step(false);RuntimePower::step(false);
    assert(wakeScans==1 && !radioOff && sleeps==2);

    // Short polling with a time counter that wrapped across UINT32_MAX.
    blank=true;blankedAt=UINT32_MAX-49999;now=40000;
    RuntimePower::step(false);
    assert(sleeps==3);
}
""")
    executable = tmp_path / "power-test.exe"
    subprocess.run([
        compiler, "-std=c++17", "-I", str(tmp_path),
        str(tmp_path / "RuntimePower.cpp"), str(tmp_path / "run.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)

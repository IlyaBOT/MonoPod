from pathlib import Path
import shutil
import subprocess

import pytest

R=Path(__file__).resolve().parents[1]/"DIY_iPod_Mono"

def test_wifi_refresh_moves_hold_with_the_icon():
    ui=(R/"UI.cpp").read_text()
    refresh=ui.split("A Wi-Fi change also moves HOLD")[1].split("Battery icon changes")[0]
    assert "if(next!=lastWiFiIndicator)" in refresh
    assert "display.statusIcons(input.held()" in refresh
    assert "page!=Page::NowPlaying && !playState" in refresh

def test_hold_slot_layout(tmp_path):
    compiler=shutil.which("g++")
    if compiler is None:
        pytest.skip("g++ is needed for the native HOLD layout test")
    source=tmp_path/"layout.cpp"
    source.write_text("""
        #include "HeaderStatus.h"
        using namespace HeaderStatus;
        constexpr auto idle=layout(true,false,false,0,false);
        constexpr auto wifi=layout(true,false,false,3,false);
        constexpr auto music=layout(true,true,false,3,false);
        constexpr auto paused=layout(true,true,true,3,true);
        constexpr auto noWifiOnPlayer=layout(true,false,false,3,true);
        constexpr auto unlocked=layout(false,false,false,3,false);
        static_assert(idle.primary==Primary::None && idle.holdX==kFirstSlot);
        static_assert(wifi.primary==Primary::Wifi && wifi.holdX==kSecondSlot);
        static_assert(music.primary==Primary::Playing && music.holdX==kSecondSlot);
        static_assert(paused.primary==Primary::Paused && paused.holdX==kSecondSlot);
        static_assert(noWifiOnPlayer.primary==Primary::None && noWifiOnPlayer.holdX==kFirstSlot);
        static_assert(unlocked.primary==Primary::Wifi && unlocked.holdX==-1);
    """, encoding="utf-8")
    subprocess.run([compiler,"-std=c++17","-fsyntax-only","-I",str(R),str(source)],check=True)

def test_boot_logo_scans_after_splash_and_wifi_starts_early():
    ino=(R/"DIY_iPod_Mono.ino").read_text()
    assert ino.index("media.begin(false)") < ino.index("display.begin()")
    assert ino.index("display.bootLogo(sdMounted)") < ino.index("media.rescan()")
    assert ino.index("display.bootLogoTick()") < ino.index("media.rescan()")
    assert ino.index("wifiNetworks.begin()") < ino.index("media.rescan()")
    assert ino.index("clockService.begin()") < ino.index("wifiNetworks.begin()")
    assert "BOOT_LOGO_MIN_MS = 1850UL" in (R/"Config.h").read_text()
    assert "builtinBootLogos[]" in (R/"BootLogoBitmap.h").read_text()

def test_adc_invalid_voltage_is_not_reported_as_charging():
    batt=(R/"Battery.cpp").read_text()
    h=(R/"Battery.h").read_text()
    dbg=(R/"DevConsole.cpp").read_text()
    assert "fault=volts>4.35f?2:(volts<2.90f?1:0);" in batt
    assert "if(fault){" in batt and "chargeDetected=false;" in batt
    assert "chargeDetected && fault==0" in h
    assert "ADC_STATUS=%s" in dbg

def test_adc_decoder_stays_active_but_debug_streaming_is_gone():
    inp=(R/"Input.cpp").read_text()
    dbg=(R/"DevConsole.cpp").read_text()
    ino=(R/"DIY_iPod_Mono.ino").read_text()
    assert "return decodeButtonMillivolts(readingMv);" in inp
    assert "buttonSupplyCompensation.observe(readingMv);" in inp
    assert "input.buttonAdcMillivolts()" not in dbg
    assert "$BTNS_ADC" not in dbg
    assert "$BUTTON_ADC" not in dbg
    assert "ui.event(k,input.lastEventFromWheel())" in ino

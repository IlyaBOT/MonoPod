from pathlib import Path
import re
ROOT = Path(__file__).resolve().parents[1] / 'DIY_iPod_Mono'

def test_header_now_playing_is_full():
    display = (ROOT/'Display.cpp').read_text()
    assert 'headerTitleMarquee(title,0)' in display
    assert 'windowText(left,small?4:3,width,label,small,scrollPx' in display
    font = (ROOT/'MonoFont.h').read_text()
    import re
    m = re.search(r'static const Glyph small\[\] PROGMEM = \{(.*?)\};', font, re.S)
    advances = {int(c):int(a) for c,a in re.findall(r'\{(\d+),(\d+),\d+,\d+\}',m.group(1))}
    assert sum(advances[ord(c)] for c in 'Now Playing') <= 100

def test_wifi_one_attempt_only():
    s = (ROOT/'WiFiNetworks.cpp').read_text()
    assert 'kConnectTimeoutMs=10000' in s
    assert 'WiFi.setAutoReconnect(false);' in s
    assert 'nextRetryAt' not in s
    assert s.count('beginConnection(savedSSID,savedPassword,false)') == 2 # boot and one successful wake scan
    assert 'if(knownNetworkVisible)beginConnection(savedSSID,savedPassword,false);' in s
    assert 'WiFi.disconnect(false);' in s

def test_id3_uses_new_decoder():
    s = (ROOT/'Library.cpp').read_text()
    assert 'Id3Parser::parse(f,tags)' in s
    assert 'static String id3Text(' not in s
    p = (ROOT/'Id3Parser.h').read_text()
    assert 'enc==1 || enc==2' in p
    assert 'kMaxTextFrame=4096' in p
    assert 'new(std::nothrow)' in p

def test_fw_version_updated_protocol_unchanged():
    assert re.search(r'^#define MONOPOD_FIRMWARE_VERSION "\d+\.\d+\.\d+(?:\.\d+)?"$',
                     (ROOT/'FirmwareVersion.h').read_text(), re.M)
    assert '"\\nMonoPod v" MONOPOD_FIRMWARE_VERSION' in (ROOT/'DIY_iPod_Mono.ino').read_text()
    assert 'case 3:value=MONOPOD_FIRMWARE_VERSION;' in (ROOT/'UI.cpp').read_text()
    sync = (ROOT/'SyncFiles.cpp').read_text()
    ota = (ROOT/'WiFiOta.cpp').read_text()
    assert r'\"firmware\":\"" MONOPOD_FIRMWARE_VERSION "\",\"protocol\":4' in sync
    assert r'\"protocol\":1,\"firmware\":\"" MONOPOD_FIRMWARE_VERSION' in ota


def test_id3_scans_large_artwork_without_allocating_it():
    p = (ROOT/'Id3Parser.h').read_text()
    assert 'kMaxTagScan=32UL*1024UL*1024UL' in p
    assert 'kMaxFrameHeaders=8192' in p
    assert 'len-payloadOffset<=kMaxTextFrame' in p
    assert 'f.seek(content+payloadOffset)' in p

def test_marquee_pixel_scrolling_and_clipping():
    display = (ROOT/'Display.cpp').read_text()
    ui = (ROOT/'UI.cpp').read_text()
    assert 'void Display::windowText(' in display
    assert 'dx<clipLeft||dx>=clipRight' in display
    assert 'windowText(4,38,152,title,true' in display
    assert 'surface().startWrite();' in display
    assert 'MarqueeMotion::pixelOffset' in ui
    assert 'MarqueeMotion::phase' in display
    assert 'display.listRow((uint8_t)row,label,true,submenu,(int)frame)' in ui

def test_offscreen_backlight_stays_off():
    ui = (ROOT/'UI.cpp').read_text()
    blank = ui.split('void PlayerUI::blankScreen(){',1)[1].split('void PlayerUI::wakeScreen(){',1)[0]
    assert 'blankedAt=millis();' in blank and 'backlight.sleep();' in blank
    loop = ui.split('void PlayerUI::loop(){',1)[1]
    blank_loop = loop.split('  if(blank){',1)[1].split('// Marquee is updated',1)[0]
    assert 'display.sleepPanel();' in blank_loop and 'return;' in blank_loop
    assert 'paint()' not in blank_loop and 'backlight.wake()' not in blank_loop

def test_default_metadata():
    library = (ROOT/'Library.cpp').read_text()
    for v in ('Unknown Artist','Unknown Album','Unknown Genre'):
        assert v in library
    assert 'if(tags.year)t.year=tags.year;' in library

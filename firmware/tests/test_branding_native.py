from pathlib import Path
import shutil
import struct
import subprocess
import zlib

import pytest


FIRMWARE = Path(__file__).resolve().parents[1]
SKETCH = FIRMWARE / "DIY_iPod_Mono"


def test_bundled_classic_dark_theme():
    data = (FIRMWARE / "assets" / "branding" / "classic-dark.mpt").read_bytes()
    size, crc = struct.unpack_from("<II", data, 36)
    assert data[:4] == b"MPT2"
    assert len(data[44:]) == size
    assert zlib.crc32(data[44:]) == crc
    assert struct.unpack_from("<HH", data, 12) == (0, 65535)


def test_firmware_checks_name_and_boot_asset(tmp_path):
    compiler = shutil.which("g++")
    if compiler is None:
        pytest.skip("g++ is needed for the native branding test")
    (tmp_path / "Arduino.h").write_text("""
        #pragma once
        #include <algorithm>
        #include <cstddef>
        #include <cstdint>
        using std::min;
    """)
    (tmp_path / "SD.h").write_text("""
        #pragma once
        #include <cstdint>
        #include <cstring>
        #include <vector>
        inline std::vector<uint8_t> fixture;
        class File {
            size_t pos = 0;
            bool opened = true;
          public:
            explicit operator bool() const { return opened; }
            size_t size() const { return fixture.size(); }
            void close() { opened = false; }
            bool seek(size_t offset) { pos = offset; return offset <= size(); }
            int read(uint8_t* dest, size_t n) {
                if (pos > size() || n > size() - pos) return 0;
                std::memcpy(dest, fixture.data() + pos, n);
                pos += n;
                return (int)n;
            }
        };
        enum { FILE_READ };
        inline struct SdCard {
            File open(const char*, int) { return File(); }
        } SD;
    """)
    (tmp_path / "test.cpp").write_text(r'''
        #include "BootLogoAsset.h"
        #include "DeviceName.h"
        #include <cassert>
        #include <string>

        int main() {
            assert(DeviceName::valid("MonoPod", 7));
            assert(DeviceName::valid("\xD0\xAF\xF0\x9F\x8E\xB5", 6));
            assert(!DeviceName::valid("\xc0\xaf", 2));
            assert(!DeviceName::valid("\xed\xa0\x80", 3));
            assert(!DeviceName::valid("\xf4\x90\x80\x80", 4));
            assert(!DeviceName::valid("two\nlines", 9));
            assert(!DeviceName::valid("1234567890123", 13));

            fixture = {'M','P','B','1',160,0,128,0,2,0,0,0};
            const size_t stride=BootLogoAsset::PixelBytes+2;
            fixture.resize(12+2*stride);
            fixture[12]=50;
            fixture[12+stride]=70;
            fixture[14+stride]=0x34;
            fixture[15+stride]=0x12;
            BootLogoAsset asset;
            assert(asset.open("fixture") && asset.frameCount()==2 && asset.endTime(1)==120);
            uint16_t frame[160*128];
            assert(asset.frame(1,frame) && frame[0]==0x1234);
            fixture[12]=19;
            assert(!asset.open("fixture"));
            fixture[12]=50;
            fixture[13]=8;
            assert(!asset.open("fixture"));
            fixture[13]=0;
            fixture.pop_back();
            assert(!asset.open("fixture"));
        }
    ''')
    executable = tmp_path / "branding.exe"
    subprocess.run([compiler, "-std=c++20", "-DCONFIG_IDF_TARGET_ESP32S3",
                    "-DARDUINO_USB_CDC_ON_BOOT=1", "-I", str(tmp_path), "-I", str(SKETCH),
                    str(SKETCH / "BootLogoAsset.cpp"), str(tmp_path / "test.cpp"),
                    "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)

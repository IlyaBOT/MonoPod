import os
from pathlib import Path
import shutil
import subprocess

import pytest


def test_seek_against_esp8266audio_wav_decoder(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("g++ is needed for the native WAV seek test")
    arduino = Path.home() / "Documents" / "Arduino" / "libraries" / "ESP8266Audio" / "src"
    library = Path(os.environ.get("MONOPOD_ESP8266AUDIO_SRC", arduino))
    implementation = library / "AudioGeneratorWAV.cpp"
    if not implementation.is_file():
        pytest.skip("Set MONOPOD_ESP8266AUDIO_SRC to the installed ESP8266Audio src directory")
    (tmp_path / "Arduino.h").write_text("""
        #pragma once
        #include <stdint.h>
        #include <stddef.h>
        #include <stdio.h>
        #include <stdlib.h>
        #define PSTR(value) value
        struct Print {
            virtual size_t write(uint8_t) { return 1; }
            void printf_P(const char*) {}
        };
        inline Print Serial;
    """, encoding="utf-8")
    here = Path(__file__).resolve().parent
    executable = tmp_path / "wav-seek-test.exe"
    subprocess.run([
        compiler, "-std=c++17", "-I", str(tmp_path), "-I", str(library),
        "-I", str(here.parent / "DIY_iPod_Mono"),
        str(implementation), str(here / "wav_seek_native.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)

from pathlib import Path
import shutil
import subprocess

import pytest


def test_msc_block_io(tmp_path):
    compiler = shutil.which("g++")
    if not compiler:
        pytest.skip("native C++ compiler unavailable")
    tests = Path(__file__).parent
    sketch = tests.parent / "DIY_iPod_Mono"
    exe = tmp_path / "usb_msc_test.exe"
    subprocess.run([compiler, "-std=c++17", "-I", str(sketch),
                    str(tests / "usb_msc_block_io_test.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

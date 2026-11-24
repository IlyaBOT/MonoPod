"""Package the firmware's built-in font glyphs for Desktop's standard themes."""
import re
import struct
import zlib
from pathlib import Path


DESKTOP = Path(__file__).resolve().parents[1]
FONT = DESKTOP.parent / "firmware" / "DIY_iPod_Mono" / "MonoFont.h"
OUTPUT = DESKTOP / "MonoPod.Desktop" / "Themes" / "factory-font.mpt"


def glyph_table(source, name, height):
    glyphs = re.search(rf"Glyph {name}\[\] PROGMEM = \{{(.*?)\}};", source, re.S)[1]
    pixels = re.search(rf"uint8_t {name}Pixels\[\] PROGMEM = \{{(.*?)\}};", source, re.S)[1]
    pixels = bytes(int(value, 16) for value in re.findall(r"0x([0-9a-fA-F]{2})", pixels))
    records = []
    for record in re.findall(r"\{(\d+),(\d+),(\d+),(\d+)\}", glyphs):
        codepoint, advance, width, offset = map(int, record)
        length = (width * height + 1) // 2
        assert 1 <= width <= 24 and 1 <= advance <= 32 and offset + length <= len(pixels)
        records.append(struct.pack("<IBBB", codepoint, width, advance, 0) + pixels[offset:offset + length])
    assert 1 <= len(records) <= 256
    return records


if __name__ == "__main__":
    source = FONT.read_text(encoding="utf-8")
    main = glyph_table(source, "big", 16)
    small = glyph_table(source, "small", 12)
    payload = b"".join(main + small)
    # Each standard theme supplies its own palette when the resource is loaded.
    header = struct.pack("<4sBBBBHH12HII", b"MPT2", 2, 1, 16, 12, len(main), len(small),
                         *([0] * 12), len(payload), zlib.crc32(payload))
    OUTPUT.write_bytes(header + payload)

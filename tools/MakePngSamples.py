"""Writes tests/Unit/PngSamples.h: small PNG and zlib samples made by Python's zlib, not by us."""
import pathlib
import struct
import zlib


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(depth, kind, rows, extra=b""):
    header = struct.pack(">IIBBBBB", 2, 2, depth, kind, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + extra
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")).hex()


PALETTE = chunk(b"PLTE", bytes([10, 20, 30, 40, 50, 60, 70, 80, 90])) + chunk(b"tRNS", bytes([255, 128, 7]))
SAMPLES = [
    ("rgb, all filters used", png(8, 2, [b"\x01\x0a\x14\x1e\x05\x05\x05", b"\x04\x01\x02\x03\x04\x05\x06"]),
     (10, 20, 30, 255), (19, 30, 41, 255)),
    ("grey, 1 bit", png(1, 0, [b"\x00\x40", b"\x00\x80"]), (0, 0, 0, 255), (0, 0, 0, 255)),
    ("grey, 4 bit", png(4, 0, [b"\x00\x3c", b"\x00\x0f"]), (51, 51, 51, 255), (255, 255, 255, 255)),
    ("grey and alpha", png(8, 4, [b"\x03\x0a\x64\x0a\x64", b"\x02\x01\x01\x01\x01"]), (10, 10, 10, 100), None),
    ("palette, 2 bit", png(2, 3, [b"\x00\x10", b"\x00\x20"], PALETTE), (10, 20, 30, 255), (70, 80, 90, 7)),
    ("rgb, 16 bit", png(16, 2, [b"\x00" + bytes(range(1, 13)), b"\x00" + bytes(range(21, 33))]),
     (1, 3, 5, 255), (27, 29, 31, 255)),
    ("grey with one clear value", png(8, 0, [b"\x00\x05\x06", b"\x00\x07\x05"], chunk(b"tRNS", b"\x00\x05")),
     (5, 5, 5, 0), (5, 5, 5, 0)),
]

if __name__ == "__main__":
    text = b"the engine reads what zlib wrote, " * 4 + bytes(range(64))
    lines = ["#pragma once", "// Made by tools/MakePngSamples.py. Do not edit.", "#include <cstdint>", "", "namespace Tests", "{", "",
             f'inline constexpr const char* ZlibSample = "{zlib.compress(text, 9).hex()}";', "",
             "struct PngSample // Two by two pixels.", "{", "\tconst char* Name;", "\tconst char* Hex;",
             "\tuint8_t First[4], Last[4]; // The upper left pixel and the lower right one.", "};",
             "inline constexpr PngSample PngSamples[] = {"]
    for name, data, first, last in SAMPLES:
        # Average filter: the second row of "grey and alpha" adds to the row above.
        last = last or (16, 16, 16, 151)
        lines.append(f'\t{{"{name}", "{data}", {{{", ".join(map(str, first))}}}, {{{", ".join(map(str, last))}}}}},')
    lines += ["};", "", "} // namespace Tests", ""]
    folder = pathlib.Path(__file__).resolve().parent.parent
    (folder / "tests/Unit/PngSamples.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")

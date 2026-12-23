# Writes tests/Unit/JpegSamples.h with small JPEG pictures made by libjpeg, so that the reader is tested on files it had no
# part in. Needs Pillow. Run from the project's folder: python tools/MakeJpegSamples.py
import io

from PIL import Image

COLOURS = [(200, 40, 40), (40, 180, 60), (50, 60, 210), (230, 220, 90)]
SIDE = 24  # Not a multiple of 16, so that the last blocks reach over the edge.


def picture(mode):
    image = Image.new("RGB", (SIDE, SIDE))
    for y in range(SIDE):
        for x in range(SIDE):
            image.putpixel((x, y), COLOURS[(y >= SIDE // 2) * 2 + (x >= SIDE // 2)])
    return image.convert(mode)


SAMPLES = [
    ("baseline", "RGB", dict(quality=95, subsampling=0)),
    ("colour at half size", "RGB", dict(quality=95, subsampling=2)),
    ("progressive", "RGB", dict(quality=95, subsampling=0, progressive=True)),
    ("restart markers", "RGB", dict(quality=95, subsampling=0, restart_marker_blocks=2)),
    ("grey", "L", dict(quality=95)),
]

with open("tests/Unit/JpegSamples.h", "w", encoding="utf-8", newline="\n") as out:
    out.write("#pragma once\n// Made by tools/MakeJpegSamples.py. Do not edit.\n#include <cstdint>\n\nnamespace Tests\n{\n\n")
    out.write("inline constexpr uint32_t JpegSide = %d;\n\n" % SIDE)
    out.write("struct JpegSample // Four squares, each of one colour.\n{\n\tconst char* Name;\n\tconst char* Hex;\n")
    out.write("\tuint8_t Colours[4][3]; // Upper left, upper right, lower left, lower right.\n};\n")
    out.write("inline constexpr JpegSample JpegSamples[] = {\n")
    for name, mode, options in SAMPLES:
        image = picture(mode)
        data = io.BytesIO()
        image.save(data, "JPEG", optimize=True, **options)
        rgb = image.convert("RGB")
        corners = [rgb.getpixel((x, y)) for y in (0, SIDE - 1) for x in (0, SIDE - 1)]
        colours = ", ".join("{%d, %d, %d}" % corner for corner in corners)
        out.write('\t{"%s", "%s", {%s}},\n' % (name, data.getvalue().hex(), colours))
    out.write("};\n\n} // namespace Tests\n")

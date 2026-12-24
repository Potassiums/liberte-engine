"""Makes the sounds, pictures and the model of the projects in tests/Projects. Needs only Python itself.

    python tools/MakeProjectFiles.py tests/Projects
"""
import math
import struct
import sys
import zlib
from pathlib import Path

from GltfWriter import Gltf, quaternion
from MakePngSamples import chunk
from MakeSoundSamples import wav

RATE = 22050


def tones(*parts):
    """parts: from how many cycles a second to how many, for how long and how loud. Each fades out."""
    samples = []
    phase = 0.0
    for first, last, seconds, volume in parts:
        count = int(seconds * RATE)
        for i in range(count):
            share = i / count
            phase += 2 * math.pi * (first + (last - first) * share) / RATE
            samples.append(round(32767 * volume * math.sin(phase) * min(1, i / 60) * (1 - share) ** 2))
    return wav(samples, RATE)


def picture(width, height, color_at):
    rows = [b"\0" + bytes(value for x in range(width) for value in color_at(x, y)) for y in range(height)]
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def flame(x, y):
    """Four pictures of 16 by 16 beside each other: a flame that leans from side to side."""
    frame, x = divmod(x, 16)
    lean = (0, 1.5, 0, -1.5)[frame]
    up = (15 - y) / 15
    aside = abs(x - 7.5 - lean * up * up * 2)
    wide = 5.5 * math.sin(math.pi * min(1, 0.25 + up * 0.8)) * (1 - 0.5 * up)
    if up > (0.95, 0.85, 1.0, 0.85)[frame] or aside > wide:
        return 0, 0, 0, 0
    return (255, 240, 160, 255) if aside < wide * 0.4 else (255, 150, 40, 255) if aside < wide * 0.75 else \
        (220, 60, 20, 255)


def tile(x, y):
    """Four tiles of 16 by 16: grass, earth, stone and a plank."""
    kind, x = divmod(x, 16)
    grain = (x * 7 + y * 13 + x * y * 3) % 5 - 2
    if kind == 0 and y < 4 + (x * 5 % 3):
        color = (70, 150, 60)
    elif kind in (0, 1):
        color = (110, 78, 50)
    elif kind == 2:
        color = (90, 95, 105) if y % 8 and (x + 4 * (y // 8 % 2)) % 8 else (55, 58, 66)
    else:
        color = (150, 105, 60) if y % 5 else (90, 60, 35)
    return *(max(0, min(255, value + grain * 4)) for value in color), 255


def arm():
    """A post of two joints, 1.2 m high, and a clip in which the upper one swings to and fro."""
    file = Gltf("tools/MakeProjectFiles.py", scene=0, scenes=[{"nodes": []}], nodes=[], meshes=[], skins=[],
                materials=[], accessors=[], bufferViews=[], animations=[])
    material = file.material("Post", (0.85, 0.35, 0.15, 1), roughness=0.6)
    shape = {"positions": [], "normals": [], "joints": [], "weights": [], "indices": []}
    heights = (0, 0.5, 0.7, 1.2)
    for normal, corners in (((0, 0, 1), ((-1, 1), (1, 1))), ((1, 0, 0), ((1, 1), (1, -1))),
                            ((0, 0, -1), ((1, -1), (-1, -1))), ((-1, 0, 0), ((-1, -1), (-1, 1)))):
        first = len(shape["positions"])
        for height in heights:
            upper = 0 if height < 0.6 else 255
            for x, z in corners:
                shape["positions"].append((0.12 * x, height, 0.12 * z))
                shape["normals"].append(normal)
                shape["joints"].append((0, 1, 0, 0))
                shape["weights"].append((255 - upper, upper, 0, 0))
        for i in range(len(heights) - 1):
            a = first + 2 * i
            shape["indices"] += [a, a + 1, a + 3, a, a + 3, a + 2]
    first = len(shape["positions"])
    for x, z in ((-1, 1), (1, 1), (1, -1), (-1, -1)):
        shape["positions"].append((0.12 * x, 1.2, 0.12 * z))
        shape["normals"].append((0, 1, 0))
        shape["joints"].append((0, 1, 0, 0))
        shape["weights"].append((0, 255, 0, 0))
    shape["indices"] += [first, first + 1, first + 2, first, first + 2, first + 3]

    root = file.node("Arm")
    lower = file.node("Lower", root)
    upper = file.node("Upper", lower, at=(0, 0.6, 0))
    file.node("Post", root, mesh=file.mesh("Post", [(shape, material)]), skin=0)

    def inverse(y):
        return 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -y, 0, 1

    file.add("skins", {"name": "Arm", "joints": [lower, upper], "skeleton": lower,
                       "inverseBindMatrices": file.accessor([inverse(0), inverse(0.6)], "MAT4")})
    times = [i / 10 for i in range(11)]
    turns = [quaternion(0, 0, 50 * math.sin(2 * math.pi * time)) for time in times]
    file.add("animations", {
        "name": "Swing",
        "samplers": [{"input": file.accessor(times, "SCALAR", bounds=True), "output": file.accessor(turns, "VEC4"),
                      "interpolation": "LINEAR"}],
        "channels": [{"sampler": 0, "target": {"node": upper, "path": "rotation"}}]})
    return file.binary()


def main():
    folder = Path(sys.argv[1])
    for name, data in {
        "Lanterns/Sounds/Collect.wav": tones((880, 880, 0.07, 0.4), (1320, 1320, 0.22, 0.4)),
        "Lanterns/Sounds/Lost.wav": tones((330, 220, 0.25, 0.5), (220, 110, 0.5, 0.5)),
        "Features/Sounds/Bell.wav": tones((660, 660, 0.4, 0.4)),
        "Features/Pictures/Flame.png": picture(64, 16, flame),
        "Features/Pictures/Tiles.png": picture(64, 16, tile),
        "Features/Models/Arm.glb": arm(),
    }.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes(data)


if __name__ == "__main__":
    main()

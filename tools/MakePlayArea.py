"""Makes the shapes of editor/Resources/Starters/PlayArea: a small playground for trying out movement, with stairs,
ramps, boxes, gaps, a tunnel, a doorway and poles. One square of the grid on them is one metre. Needs Pillow.

    python tools/MakePlayArea.py editor/Resources/Starters/PlayArea/Models

What is solid, the balls, the figures and the light are in the starter's scene, which was made in the editor.
"""
import math
import sys
from pathlib import Path

from GltfWriter import Gltf
from PIL import Image, ImageDraw

GRID = 512  # Pixels for a metre.
MATERIALS = {"Floor": ("a9b7c4", 0.85), "Wall": ("d5dee6", 0.8), "Stairs": ("2a62e8", 0.6), "Ramps": ("22c3dc", 0.6),
             "Boxes": ("2b4796", 0.6), "Gaps": ("12a3c4", 0.6), "Tunnel": ("6fe3f2", 0.6)}  # Colour and roughness.
LANDING = 2  # How high the stairs and the ramps climb, in metres.


def make_grid():
    grid = Image.new("RGB", (GRID, GRID), (236, 236, 236))
    draw = ImageDraw.Draw(grid)
    for i in range(1, 4):
        at = i * GRID // 4
        draw.line([(at, 0), (at, GRID)], fill=(220, 220, 220), width=3)
        draw.line([(0, at), (GRID, at)], fill=(220, 220, 220), width=3)
    draw.rectangle([0, 0, GRID - 1, GRID - 1], outline=(150, 150, 150), width=9)
    return grid


def linear(color):
    """'ff7a45' as glTF wants it."""
    channels = [byte / 255 for byte in bytes.fromhex(color)]
    return [*(((c + 0.055) / 1.055) ** 2.4 if c > 0.04045 else c / 12.92 for c in channels), 1]


def shape_of(faces, axis=None):
    """Flat faces, their corners counter-clockwise from outside, with the grid on them. `axis`: where an upright round
    thing has its middle, so that its sides look round."""
    positions, normals, uvs, indices = [], [], [], []
    for face in faces:
        u = [face[1][i] - face[0][i] for i in range(3)]
        v = [face[2][i] - face[0][i] for i in range(3)]
        normal = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        length = math.sqrt(sum(x * x for x in normal))
        normal = [x / length for x in normal]
        # The grid is laid on from the side it is seen from best, and stretched along a slope.
        side = max(range(3), key=lambda i: abs(normal[i]) + (0.001 if i == 1 else 0))
        first = len(positions)
        for x, y, z in face:
            positions.append((x, y, z))
            if axis and abs(normal[1]) < 0.5:
                away = (x - axis[0], z - axis[1])
                radius = math.hypot(*away)
                normals.append([away[0] / radius, 0, away[1] / radius])
            else:
                normals.append(normal)
            slope = 1 / abs(normal[1]) if abs(normal[1]) > 0.3 else 1
            uvs.append([(z, -y), (x, z * slope), (x, -y)][side])
        for i in range(1, len(face) - 1):
            indices += [first, first + i, first + i + 1]
    return dict(positions=positions, normals=normals, uvs=uvs, indices=indices)


def box(x0, y0, z0, x1, y1, z1):
    return [[(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)],
            [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)],
            [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)],
            [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)],
            [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)],
            [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)]]


def ramp(x0, x1, front, back, height):
    return [[(x0, 0, front), (x1, 0, front), (x1, height, back), (x0, height, back)],
            [(x1, 0, back), (x0, 0, back), (x0, height, back), (x1, height, back)],
            [(x1, 0, front), (x1, 0, back), (x1, height, back)],
            [(x0, 0, back), (x0, 0, front), (x0, height, back)],
            [(x0, 0, back), (x1, 0, back), (x1, 0, front), (x0, 0, front)]]


def pole(x, z, radius, height, sides=24):
    ring = [(x + radius * math.cos(2 * math.pi * i / sides), z - radius * math.sin(2 * math.pi * i / sides))
            for i in range(sides)]
    faces = []
    for (ax, az), (bx, bz) in zip(ring, ring[1:] + ring[:1]):
        faces.append([(ax, 0, az), (bx, 0, bz), (bx, height, bz), (ax, height, az)])
    return faces + [[(px, height, pz) for px, pz in ring]]


def make_area():
    area = Gltf("PlayArea", scene=0, scenes=[{"nodes": []}], nodes=[], meshes=[], materials=[], textures=[], images=[],
                accessors=[], bufferViews=[],
                samplers=[{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}])
    grid = {"baseColorTexture": {"index": area.texture("Grid")}}
    materials = {name: area.material(name, linear(color), 0, roughness, grid)
                 for name, (color, roughness) in MATERIALS.items()}
    materials["Poles"] = area.material("Poles", linear("ff7a45"), 0, 0.5)

    def add(name, material, faces, axis=None):
        area.node(name, mesh=area.mesh(name, [(shape_of(faces, axis), materials[material])]))

    add("Floor", "Floor", box(-90, -0.5, -90, 90, 0, 60))
    add("Back wall", "Wall", box(-16, 0, -13, 16, 4, -12.5))
    add("Side wall", "Wall", box(-16, 0, -12.5, -15.5, 4, 3))

    # Stairs up to a landing that goes on over all three ramps.
    steps = []
    for i in range(10):
        steps += box(-14, 0, -7 - 0.3 * i - 0.3 if i < 9 else -10, -11, 0.2 * (i + 1), -7 - 0.3 * i)
    add("Stairs", "Stairs", steps)
    add("Landing", "Wall", box(-14, 0, -12.5, 2, LANDING, -10))
    for x, degrees in ((-10, 45), (-6, 30), (-2, 20)):
        add(f"Ramp of {degrees} degrees", "Ramps",
            ramp(x, x + 3, -10 + LANDING / math.tan(math.radians(degrees)), -10, LANDING))

    for i, height in enumerate((0.5, 1, 1.5, 2, 2.5)):
        add(f"Box of {height:g} metres", "Boxes", box(4 + 2.3 * i, 0, -10.5, 5.8 + 2.3 * i, height, -8.7))
    x = -13
    for i, gap in enumerate((1, 2, 3, 4, 0)):
        add(f"Platform {i + 1}", "Gaps", box(x, 0, 2, x + 2.4, 1, 4.4))
        x += 2.4 + gap
    add("Tunnel", "Tunnel",
        box(6, 0, -5, 6.4, 1.2, 0) + box(8, 0, -5, 8.4, 1.2, 0) + box(6, 1.2, -5, 8.4, 1.5, 0))
    add("Doorway", "Wall",
        box(11, 0, -3, 12, 3, -2.6) + box(13.2, 0, -3, 14.4, 3, -2.6) + box(12, 2.2, -3, 13.2, 3, -2.6))
    for i in range(6):
        add(f"Pole {i + 1}", "Poles", pole(-6 + 2 * i, 8, 0.18, 1.6), (-6 + 2 * i, 8))
    return area


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    make_grid().save(folder / "Grid.png")
    (folder / "PlayArea.glb").write_bytes(make_area().binary())

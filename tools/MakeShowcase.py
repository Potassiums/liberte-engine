"""Makes tests/Assets/Showcase: a small glTF scene that uses everything the renderer can do. Needs only Python itself.

    python tools/MakeShowcase.py tests/Assets/Showcase
"""
import json
import math
import struct
import sys
import zlib
from pathlib import Path

SIZE = 256


def write_png(path, pixels, width=SIZE, height=SIZE):
    """pixels: rows of tuples of 3 or 4 numbers from 0 to 1."""
    channels = len(pixels[0][0])
    raw = b"".join(
        b"\0" + bytes(min(255, max(0, round(value * 255))) for pixel in row for value in pixel) for row in pixels)

    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 2 if channels == 3 else 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) +
                     chunk(b"IEND", b""))


def picture(function):
    return [[function((x + 0.5) / SIZE, (y + 0.5) / SIZE) for x in range(SIZE)] for y in range(SIZE)]


def normals_of(height, strength):
    """A normal map (+Y is up in the picture) from a function that says how high each place is."""

    def normal(u, v):
        step = 1 / SIZE
        across = (height((u + step) % 1, v) - height((u - step) % 1, v)) * strength
        down = (height(u, (v + step) % 1) - height(u, (v - step) % 1)) * strength
        length = math.sqrt(across * across + down * down + 1)
        return (0.5 - across / length / 2, 0.5 + down / length / 2, 0.5 + 0.5 / length)

    return picture(normal)


def smooth(low, high, value):
    t = min(1, max(0, (value - low) / (high - low)))
    return t * t * (3 - 2 * t)


# --- textures ---


def tile_height(u, v):
    """Two by two tiles with rounded edges and gaps between them."""
    x, y = abs((u * 2) % 1 - 0.5) * 2, abs((v * 2) % 1 - 0.5) * 2
    return 1 - smooth(0.86, 0.97, max(x, y))


def tile_shade(u, v):
    return (0.9, 0.7, 0.78, 0.98)[int(u * 2) % 2 + 2 * (int(v * 2) % 2)]


def tile_color(u, v):
    high, shade = tile_height(u, v), tile_shade(u, v)
    stone, gap = (0.62 * shade, 0.58 * shade, 0.52 * shade), (0.25, 0.23, 0.21)
    return tuple(g + (s - g) * high for s, g in zip(stone, gap))


def tile_orm(u, v):  # Occlusion, roughness, metalness.
    high = tile_height(u, v)
    return (0.5 + 0.5 * high, 0.95 - high * (0.35 + 0.3 * tile_shade(u, v)), 0)


def leaf_color(u, v):
    """Round holes in a sheet; what is cut away still has the sheet's colour, so that no edge shows another one."""
    x, y = (u * 4) % 1 - 0.5, (v * 4) % 1 - 0.5
    return (0.2 + 0.2 * v, 0.45, 0.12, smooth(0.30, 0.34, math.hypot(x, y)))


def is_letter(u, v):
    """An F, which looks different mirrored and upside down."""
    x, y = u * 8, v * 8
    return 2 <= x < 3.2 and 1.2 <= y < 6.8 or 2 <= x < 6 and 1.2 <= y < 2.4 or 2 <= x < 5.2 and 3.6 <= y < 4.8


def sign_height(u, v):
    count = 0
    for i in range(9):
        count += is_letter(u + (i % 3 - 1) * 0.012, v + (i // 3 - 1) * 0.012)
    return count / 9


def sign_color(u, v):
    high = sign_height(u, v)
    return (0.75 - 0.6 * high, 0.75 - 0.45 * high, 0.78 - 0.2 * high)


def edge_shade(u, v):
    """Darker toward the edges, as if it had been computed for the crate's sides."""
    edge = min(u, 1 - u, v, 1 - v)
    shade = 0.25 + 0.75 * smooth(0, 0.3, edge)
    return (shade, shade, shade)


def panel_color(u, v):
    return (u, v, 0.5 - 0.5 * u) if (int(u * 8) + int(v * 8)) % 2 else (u * 0.7, v * 0.7, 0.35 - 0.35 * u)


def glow_color(u, v):
    line = smooth(0.35, 0.4, abs((v * 5) % 1 - 0.5))
    return (line, line, line)


# --- the file ---


class Gltf:
    def __init__(self):
        self.data = bytearray()
        self.document = {
            "asset": {"version": "2.0", "generator": "tools/MakeShowcase.py"},
            "extensionsUsed": ["KHR_lights_punctual", "KHR_materials_emissive_strength", "KHR_materials_unlit",
                               "KHR_texture_transform"],
            "scene": 0,
            "scenes": [{"nodes": []}],
            "nodes": [], "meshes": [], "materials": [], "textures": [], "images": [], "accessors": [],
            "bufferViews": [], "cameras": [],
            "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
            "extensions": {"KHR_lights_punctual": {"lights": []}},
        }

    def add(self, name, value):
        self.document[name].append(value)
        return len(self.document[name]) - 1

    def accessor(self, rows, kind, code="f", component=5126, normalized=False, bounds=False):
        while len(self.data) % 4:
            self.data.append(0)
        flat = [value for row in rows for value in row] if kind != "SCALAR" else rows
        packed = struct.pack(f"<{len(flat)}{code}", *flat)
        view = self.add("bufferViews", {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(packed)})
        self.data += packed
        accessor = {"bufferView": view, "componentType": component, "count": len(rows), "type": kind}
        if normalized:
            accessor["normalized"] = True
        if bounds:
            as_floats = [struct.unpack("<3f", struct.pack("<3f", *row)) for row in rows]
            accessor["min"] = [min(row[i] for row in as_floats) for i in range(3)]
            accessor["max"] = [max(row[i] for row in as_floats) for i in range(3)]
        return self.add("accessors", accessor)

    def texture(self, name):
        return self.add("textures", {"sampler": 0, "source": self.add("images", {"uri": name + ".png", "name": name})})

    def material(self, name, color=(1, 1, 1, 1), metalness=0.0, roughness=1.0, textures=None, **more):
        body = {"baseColorFactor": list(color), "metallicFactor": metalness, "roughnessFactor": roughness}
        body.update(textures or {})
        return self.add("materials", {"name": name, "pbrMetallicRoughness": body, **more})

    def mesh(self, name, shapes):
        """shapes: (shape, material) for each part."""
        primitives = []
        for shape, material in shapes:
            attributes = {"POSITION": self.accessor(shape["positions"], "VEC3", bounds=True)}
            if "normals" in shape:
                attributes["NORMAL"] = self.accessor(shape["normals"], "VEC3")
            if "uvs" in shape:
                attributes["TEXCOORD_0"] = self.accessor(shape["uvs"], "VEC2")
            if "second_uvs" in shape:
                attributes["TEXCOORD_1"] = self.accessor(shape["second_uvs"], "VEC2")
            if "colors" in shape:
                attributes["COLOR_0"] = self.accessor(shape["colors"], "VEC4", "B", 5121, True)
            primitives.append({"attributes": attributes, "material": material,
                               "indices": self.accessor(shape["indices"], "SCALAR", "H", 5123)})
        return self.add("meshes", {"name": name, "primitives": primitives})

    def node(self, name, parent=None, at=None, turn=None, scale=None, **more):
        node = {"name": name, **more}
        if at:
            node["translation"] = list(at)
        if turn:
            node["rotation"] = quaternion(*turn)
        if scale:
            node["scale"] = list(scale)
        index = self.add("nodes", node)
        siblings = self.document["scenes"][0]["nodes"] if parent is None else \
            self.document["nodes"][parent].setdefault("children", [])
        siblings.append(index)
        return index

    def light(self, name, **more):
        light = {"name": name, **more}
        lights = self.document["extensions"]["KHR_lights_punctual"]["lights"]
        lights.append(light)
        return {"extensions": {"KHR_lights_punctual": {"light": len(lights) - 1}}}


def quaternion(pitch, yaw, roll=0):
    """Degrees around X, Y and Z, turned around Z first, then X, then Y."""
    x, y, z = (math.radians(angle) / 2 for angle in (pitch, yaw, roll))

    def multiply(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)

    turned = multiply(multiply((0, math.sin(y), 0, math.cos(y)), (math.sin(x), 0, 0, math.cos(x))),
                      (0, 0, math.sin(z), math.cos(z)))
    return [round(value, 7) for value in turned]


# --- shapes ---


def grid(columns, rows, place):
    """place(u, v) -> position, normal. Counter-clockwise where u goes right and v down, seen from the front."""
    shape = {"positions": [], "normals": [], "uvs": [], "indices": []}
    for row in range(rows + 1):
        for column in range(columns + 1):
            u, v = column / columns, row / rows
            position, normal = place(u, v)
            shape["positions"].append(position)
            shape["normals"].append(normal)
            shape["uvs"].append((u, v))
    for row in range(rows):
        for column in range(columns):
            a = row * (columns + 1) + column
            b = a + columns + 1
            shape["indices"] += [a, b, b + 1, a, b + 1, a + 1]
    return shape


def quad(width, height):  # Upright, facing +Z.
    return grid(1, 1, lambda u, v: (((u - 0.5) * width, (0.5 - v) * height, 0), (0, 0, 1)))


def floor(size):
    return grid(1, 1, lambda u, v: (((u - 0.5) * size, 0, (v - 0.5) * size), (0, 1, 0)))


def sphere(radius, columns=48, rows=24):
    def place(u, v):
        around, down = u * 2 * math.pi, v * math.pi
        normal = (-math.cos(around) * math.sin(down), math.cos(down), math.sin(around) * math.sin(down))
        return tuple(value * radius for value in normal), normal

    return grid(columns, rows, place)


def torus(radius, thickness, columns=64, rows=24):
    def place(u, v):
        around, inside = u * 2 * math.pi, -v * 2 * math.pi
        normal = (math.cos(around) * math.cos(inside), math.sin(inside), -math.sin(around) * math.cos(inside))
        middle = (math.cos(around) * radius, 0, -math.sin(around) * radius)
        return tuple(m + n * thickness for m, n in zip(middle, normal)), normal

    return grid(columns, rows, place)


def box(width, height, depth):
    shape = {"positions": [], "normals": [], "uvs": [], "second_uvs": [], "indices": []}
    half = (width / 2, height / 2, depth / 2)
    for normal, right, up in [((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
                              ((1, 0, 0), (0, 0, -1), (0, 1, 0)), ((-1, 0, 0), (0, 0, 1), (0, 1, 0)),
                              ((0, 1, 0), (1, 0, 0), (0, 0, -1)), ((0, -1, 0), (1, 0, 0), (0, 0, 1))]:
        first = len(shape["positions"])
        for u, v in [(0, 0), (1, 0), (1, 1), (0, 1)]:
            shape["positions"].append(tuple(
                (n + r * (u * 2 - 1) + t * (1 - v * 2)) * h for n, r, t, h in zip(normal, right, up, half)))
            shape["normals"].append(normal)
            # The first set lays a texture a metre in size on it, the second all of it on each side.
            across = sum(abs(r) * h * 2 for r, h in zip(right, half))
            along = sum(abs(t) * h * 2 for t, h in zip(up, half))
            shape["uvs"].append((u * across, v * along))
            shape["second_uvs"].append((u, v))
        shape["indices"] += [first, first + 3, first + 2, first, first + 2, first + 1]
    return shape


def colored(shape, function):
    shape["colors"] = [tuple(round(255 * value) for value in function(*position)) for position in shape["positions"]]
    return shape


# --- the scene ---


def main(folder):
    folder.mkdir(parents=True, exist_ok=True)
    write_png(folder / "TileColor.png", picture(tile_color))
    write_png(folder / "TileNormal.png", normals_of(tile_height, 1.5))
    write_png(folder / "TileOrm.png", picture(tile_orm))
    write_png(folder / "Leaf.png", picture(leaf_color))
    write_png(folder / "SignColor.png", picture(sign_color))
    write_png(folder / "SignNormal.png", normals_of(sign_height, 2.5))
    write_png(folder / "EdgeShade.png", picture(edge_shade))
    write_png(folder / "Panel.png", picture(panel_color))
    write_png(folder / "Glow.png", picture(glow_color))

    file = Gltf()
    texture = {name: file.texture(name) for name in
               ("TileColor", "TileNormal", "TileOrm", "Leaf", "SignColor", "SignNormal", "EdgeShade", "Panel", "Glow")}

    def tiled(name, scale, turn=0.0):
        transform = {"extensions": {"KHR_texture_transform": {"scale": [scale, scale], "rotation": math.radians(turn)}}}
        return {"textures": {"baseColorTexture": {"index": texture["TileColor"], **transform},
                             "metallicRoughnessTexture": {"index": texture["TileOrm"], **transform}},
                "normalTexture": {"index": texture["TileNormal"], **transform},
                "occlusionTexture": {"index": texture["TileOrm"], **transform}, "name": name}

    ground = file.material(**tiled("Ground", 8))
    wall = file.material(**tiled("Wall", 0.5, 45))
    gold = file.material("Gold", (1, 0.77, 0.34, 1), 1, 0.12)
    copper = file.material("Copper", (0.95, 0.64, 0.54, 1), 1, 0.45)
    plastic = file.material("Plastic", (0.75, 0.05, 0.04, 1), 0, 0.35)
    clay = file.material("Clay", (1, 1, 1, 1), 0, 0.9)
    crate = file.material("Crate", (0.7, 0.5, 0.3, 1), 0, 0.8,
                          occlusionTexture={"index": texture["EdgeShade"], "texCoord": 1})
    leaf = file.material("Leaf", (1, 1, 1, 1), 0, 0.7, {"baseColorTexture": {"index": texture["Leaf"]}},
                         alphaMode="MASK", alphaCutoff=0.5, doubleSided=True)
    glass = file.material("Glass", (0.2, 0.55, 0.9, 0.35), 0, 0.05, alphaMode="BLEND", doubleSided=True)
    pane = file.material("Pane", (0.9, 0.35, 0.15, 0.5), 0, 0.1, alphaMode="BLEND")
    lamp = file.material("Lamp", (0, 0, 0, 1), 0, 1, emissiveFactor=[1, 0.45, 0.12],
                         extensions={"KHR_materials_emissive_strength": {"emissiveStrength": 30}})
    stripes = file.material("Stripes", (0.05, 0.05, 0.06, 1), 0, 0.5, emissiveFactor=[0.1, 0.9, 1],
                            emissiveTexture={"index": texture["Glow"]},
                            extensions={"KHR_materials_emissive_strength": {"emissiveStrength": 3}})
    panel = file.material("Panel", (1, 1, 1, 1), 0, 1, {"baseColorTexture": {"index": texture["Panel"]}},
                          extensions={"KHR_materials_unlit": {}})
    sign = file.material("Sign", (1, 1, 1, 1), 0, 0.4, {"baseColorTexture": {"index": texture["SignColor"]}},
                         normalTexture={"index": texture["SignNormal"]})

    file.node("Ground", mesh=file.mesh("Ground", [(floor(16), ground)]))
    file.node("Wall", at=(0, 1.5, -3), mesh=file.mesh("Wall", [(box(10, 3, 0.3), wall)]))
    ball = file.mesh("GoldBall", [(sphere(0.5), gold)])
    file.node("GoldBall", at=(-1.1, 0.5, 0.3), mesh=ball)
    file.node("CopperBall", at=(-2.3, 0.4, 0.9), mesh=file.mesh("CopperBall", [(sphere(0.4), copper)]))
    file.node("PlasticRing", at=(0.35, 0.18, 1.35), mesh=file.mesh("PlasticRing", [(torus(0.4, 0.18), plastic)]))
    rainbow = colored(sphere(0.35), lambda x, y, z: (0.5 + x * 1.4, 0.5 + y * 1.4, 0.5 + z * 1.4, 1))
    file.node("PaintedClay", at=(-0.25, 0.35, -0.9), mesh=file.mesh("PaintedClay", [(rainbow, clay)]))

    crate_mesh = file.mesh("Crate", [(box(0.9, 0.9, 0.9), crate)])
    crates = file.node("Crates", at=(1.7, 0, -1.4))
    file.node("Lower", crates, at=(0, 0.45, 0), turn=(0, 20), mesh=crate_mesh)
    file.node("Upper", crates, at=(0.05, 1.2, 0), turn=(0, -15), scale=(0.65, 0.65, 0.65), mesh=crate_mesh)
    file.node("Leaf", at=(-3.1, 0.9, -1), turn=(0, 35), mesh=file.mesh("Leaf", [(quad(1.6, 1.8), leaf)]))
    file.node("GlassBall", at=(1.35, 0.45, 0.75), mesh=file.mesh("GlassBall", [(sphere(0.45), glass)]))
    file.node("Pane", at=(2.3, 0.6, 1.2), turn=(0, -25), mesh=file.mesh("Pane", [(box(0.9, 1.2, 0.05), pane)]))
    file.node("Panel", at=(3.4, 0.75, -1.2), turn=(0, -30), mesh=file.mesh("Panel", [(quad(1, 1.5), panel)]))

    sign_mesh = file.mesh("Sign", [(quad(1, 1), sign)])
    file.node("Sign", at=(-1.7, 2, -2.84), mesh=sign_mesh)
    file.node("MirroredSign", at=(-0.4, 2, -2.84), scale=(-1, 1, 1), mesh=sign_mesh)
    file.node("Tube", at=(3.1, 0.35, 0.4), turn=(0, 0, 90),
              mesh=file.mesh("Tube", [(torus(0.25, 0.1, 48, 16), stripes)]))
    lantern = file.node("Lantern", at=(-3.6, 0.35, 1))
    file.node("Bulb", lantern, mesh=file.mesh("Bulb", [(sphere(0.12, 24, 12), lamp)]))
    file.node("LanternLight", lantern, at=(0, 0.2, 0),
              **file.light("LanternLight", type="point", color=[1, 0.45, 0.12], intensity=2.5, range=5))
    file.node("Spot", at=(2.2, 3.2, 0.6), turn=(-48, 8),
              **file.light("Spot", type="spot", color=[0.6, 0.75, 1], intensity=30, range=9,
                           spot={"innerConeAngle": math.radians(18), "outerConeAngle": math.radians(24)}))
    file.node("Sun", turn=(-40, -62), **file.light("Sun", type="directional", color=[1, 0.95, 0.85], intensity=3))
    view = file.add("cameras", {"name": "View", "type": "perspective",
                                "perspective": {"yfov": math.radians(42), "znear": 0.1}})
    file.node("View", at=(0.4, 2.3, 6.6), turn=(-12, 3), camera=view)

    file.document["buffers"] = [{"uri": "Showcase.bin", "byteLength": len(file.data)}]
    (folder / "Showcase.bin").write_bytes(file.data)
    (folder / "Showcase.gltf").write_text(json.dumps(file.document, indent=1) + "\n", encoding="utf-8", newline="\n")


main(Path(sys.argv[1]))

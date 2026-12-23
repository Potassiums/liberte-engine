"""Puts glTF files together: what tools/MakeShowcase.py and tools/MakeMannequin.py have in common."""
import json
import math
import struct


class Gltf:
    def __init__(self, generator, **more):
        self.data = bytearray()
        self.document = {"asset": {"version": "2.0", "generator": generator}, **more}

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
            size = 1 if kind == "SCALAR" else len(rows[0])
            as_floats = [struct.unpack(f"<{size}f", struct.pack(f"<{size}f", *(row if size > 1 else [row])))
                         for row in rows]
            accessor["min"] = [min(row[i] for row in as_floats) for i in range(size)]
            accessor["max"] = [max(row[i] for row in as_floats) for i in range(size)]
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
            if "joints" in shape:
                attributes["JOINTS_0"] = self.accessor(shape["joints"], "VEC4", "B", 5121)
                attributes["WEIGHTS_0"] = self.accessor(shape["weights"], "VEC4", "B", 5121, True)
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

    def binary(self):
        """The whole of it as one .glb."""
        document = {**self.document, "buffers": [{"byteLength": len(self.data)}]}
        text = json.dumps(document, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        data = bytes(self.data) + b"\0" * (-len(self.data) % 4)
        return struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(data), len(text), 0x4E4F534A) + text + \
            struct.pack("<II", len(data), 0x004E4942) + data


def multiply(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def quaternion(pitch, yaw, roll=0):
    """Degrees around X, Y and Z, turned around Z first, then X, then Y."""
    x, y, z = (math.radians(angle) / 2 for angle in (pitch, yaw, roll))
    turned = multiply(multiply((0, math.sin(y), 0, math.cos(y)), (math.sin(x), 0, 0, math.cos(x))),
                      (0, 0, math.sin(z), math.cos(z)))
    return [round(value, 7) for value in turned]

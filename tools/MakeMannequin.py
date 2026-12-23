"""Makes tests/Assets/Mannequin: a jointed figure with 60 joints and four clips, for testing animation. Needs only
Python itself.

    python tools/MakeMannequin.py tests/Assets/Mannequin

It looks along +Z, as the glTF standard has it, and rests with its arms stretched out. All joints rest unturned, so that
the angles below are around the figure's own axes: X to its left, Y up, Z ahead.
"""
import math
import sys
from pathlib import Path

from GltfWriter import Gltf, quaternion

FINGERS = {"Thumb": (0.71, 1.41, 0.035, 0.026), "Index": (0.775, 1.425, 0.032, 0.026),
           "Middle": (0.78, 1.427, 0.011, 0.028), "Ring": (0.777, 1.425, -0.010, 0.026),
           "Little": (0.768, 1.42, -0.030, 0.021)}  # Where they begin, and how long each of their three parts is.
SHELL, RUBBER, ACCENT = range(3)


def make_joints():
    """name -> (parent, where it is in the figure)"""
    joints = {"Hips": (None, (0, 0.96, 0)), "Spine": ("Hips", (0, 1.06, -0.005)), "Chest": ("Spine", (0, 1.19, -0.01)),
              "UpperChest": ("Chest", (0, 1.32, -0.01)), "Neck": ("UpperChest", (0, 1.49, -0.01)),
              "Head": ("Neck", (0, 1.57, 0.005))}
    for side, sign in (("Left", 1), ("Right", -1)):
        def joint(name, parent, x, y, z):
            joints[side + name] = (parent if parent in joints else side + parent, (sign * x, y, z))
        joint("Thigh", "Hips", 0.095, 0.91, 0)
        joint("ThighTwist", "Thigh", 0.095, 0.70, 0)
        joint("Shin", "Thigh", 0.095, 0.49, 0)
        joint("ShinTwist", "Shin", 0.095, 0.29, 0)
        joint("Foot", "Shin", 0.095, 0.09, 0)
        joint("Toes", "Foot", 0.095, 0.025, 0.13)
        joint("Clavicle", "UpperChest", 0.03, 1.43, 0)
        joint("UpperArm", "Clavicle", 0.18, 1.43, 0)
        joint("UpperArmTwist", "UpperArm", 0.31, 1.43, 0)
        joint("Forearm", "UpperArm", 0.44, 1.43, 0)
        joint("ForearmTwist", "Forearm", 0.56, 1.43, 0)
        joint("Hand", "Forearm", 0.68, 1.43, 0)
        for finger, (x, y, z, length) in FINGERS.items():
            slant = length if finger == "Thumb" else 0
            for part in range(3):
                joint(f"{finger}{part + 1}", "Hand" if part == 0 else f"{finger}{part}", x + length * part, y,
                      z + slant * part)
    return joints


JOINTS = make_joints()
ORDER = list(JOINTS)
assert len(ORDER) == 60

# --- its body ---


def smooth(low, high, value):
    t = min(1, max(0, (value - low) / (high - low)))
    return t * t * (3 - 2 * t)


def chain(axis, sign, names, reach):
    """Weights along a limb: at each joint it goes over from the one to the next within `reach` metres."""
    starts = [sign * JOINTS[name][1][axis] for name in names]

    def weights(place):
        along = sign * place[axis]
        shares = [1.0] + [smooth(start - reach, start + reach, along) for start in starts[1:]]
        return {name: share * (1 - after) for name, share, after in zip(names, shares, shares[1:] + [0.0])}

    return weights


class Body:
    """Rings that are joined to tubes, sorted by what they are made of."""

    def __init__(self):
        self.parts = [{"positions": [], "normals": [], "uvs": [], "joints": [], "weights": [], "indices": []}
                      for _ in range(3)]

    def tube(self, rings, weights, sides=16):
        """rings: (center, half its width, half its depth, stuff) with `width` and `depth` as vectors. The stuff is that
        of the piece up to the next ring. The first and the last ring are closed when their size is 0."""
        def point(ring, side):
            center, wide, deep, _ = ring
            angle = 2 * math.pi * side / sides
            return tuple(c + w * math.cos(angle) + d * math.sin(angle) for c, w, d in zip(center, wide, deep))

        places = [[point(ring, side) for side in range(sides)] for ring in rings]
        normals = []
        for i, row in enumerate(places):
            before, after = places[max(i - 1, 0)], places[min(i + 1, len(places) - 1)]
            line = []
            for side in range(sides):
                along = [a - b for a, b in zip(after[side], before[side])]
                across = [a - b for a, b in zip(row[(side + 1) % sides], row[side - 1])]
                if max(map(abs, across)) < 1e-6:  # A tip.
                    direction = [a - b for a, b in zip(rings[i][0], rings[i - 1 if i else 1][0])]
                else:
                    direction = [across[1] * along[2] - across[2] * along[1],
                                 across[2] * along[0] - across[0] * along[2],
                                 across[0] * along[1] - across[1] * along[0]]
                    outward = sum(d * (p - c) for d, p, c in zip(direction, row[side], rings[i][0]))
                    if outward < 0:
                        direction = [-d for d in direction]
                length = math.sqrt(sum(d * d for d in direction)) or 1
                line.append(tuple(d / length for d in direction))
            normals.append(line)
        # Which way round its faces have to go to be seen from outside.
        middle = len(rings) // 2
        a, b, c = places[middle][0], places[middle][1], places[middle + 1][0]
        ab, ac = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
        flip = sum(n * d for n, d in zip(normals[middle][0], (
            ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]))) < 0

        first = 0
        while first < len(rings) - 1:
            stuff, last = rings[first][3], first + 1
            while last < len(rings) - 1 and rings[last][3] == stuff:
                last += 1
            part = self.parts[stuff]
            base = len(part["positions"])
            for i in range(first, last + 1):
                for side in range(sides + 1):
                    place = places[i][side % sides]
                    strongest = sorted(weights(place).items(), key=lambda item: -item[1])[:4]
                    whole = [round(255 * share / sum(s for _, s in strongest)) for _, share in strongest]
                    whole[0] += 255 - sum(whole)
                    part["positions"].append(tuple(round(value, 5) for value in place))
                    part["normals"].append(normals[i][side % sides])
                    part["uvs"].append((side / sides, i / (len(rings) - 1)))
                    part["joints"].append([ORDER.index(name) if share else 0
                                           for (name, _), share in zip(strongest, whole)] + [0] * (4 - len(whole)))
                    part["weights"].append(whole + [0] * (4 - len(whole)))
            for i in range(last - first):
                for side in range(sides):
                    a = base + i * (sides + 1) + side
                    b = a + sides + 1
                    faces = [(a, a + 1, b + 1), (a, b + 1, b)]
                    for face in faces:
                        corners = [part["positions"][corner] for corner in face]
                        if len(set(corners)) == 3:
                            part["indices"] += face[::-1] if flip else face
            first = last

    def limb(self, axis, sign, along, center, weights, sides=16):
        """along: (how far along the axis, half its width, half its depth, stuff)"""
        rings = []
        for at, wide, deep, stuff in along:
            if axis == 0:
                rings.append(((sign * at, center[0], center[1]), (0, wide, 0), (0, 0, deep), stuff))
            else:
                rings.append(((center[0], at, center[1]), (wide, 0, 0), (0, 0, deep), stuff))
        self.tube(rings, weights, sides)


def between(rows, step):
    """More rings between the given ones, at most `step` metres apart, on a smooth curve."""
    out = []
    for i in range(len(rows) - 1):
        a, b = rows[i], rows[i + 1]
        before, after = rows[max(i - 1, 0)], rows[min(i + 2, len(rows) - 1)]
        count = max(1, math.ceil(abs(b[0] - a[0]) / step - 1e-6))
        for k in range(count):
            t = k / count

            def curve(n):
                def slope(p, q, r):  # Never beyond its neighbours, so that nothing bulges.
                    if (q[n] - p[n]) * (r[n] - q[n]) <= 0:
                        return 0
                    return (r[n] - p[n]) / (r[0] - p[0]) * (b[0] - a[0])
                low = slope(before, a, b) if i else b[n] - a[n]
                high = slope(a, b, after) if i + 2 < len(rows) else b[n] - a[n]
                return ((2 * t**3 - 3 * t**2 + 1) * a[n] + (t**3 - 2 * t**2 + t) * low +
                        (3 * t**2 - 2 * t**3) * b[n] + (t**3 - t**2) * high)

            out.append((a[0] + (b[0] - a[0]) * t, max(0, curve(1)), max(0, curve(2)), a[3]))
    return out + [rows[-1]]


def make_body():
    body = Body()
    torso = [(0.855, 0, 0, SHELL), (0.862, 0.06, 0.05, SHELL), (0.89, 0.12, 0.085, SHELL), (0.95, 0.152, 0.1, SHELL),
             (1.02, 0.138, 0.092, RUBBER), (1.08, 0.118, 0.08, RUBBER), (1.15, 0.125, 0.083, SHELL),
             (1.25, 0.152, 0.1, SHELL), (1.29, 0.16, 0.104, ACCENT), (1.31, 0.163, 0.105, SHELL),
             (1.38, 0.165, 0.1, SHELL), (1.44, 0.125, 0.08, SHELL), (1.475, 0.07, 0.06, SHELL),
             (1.485, 0.05, 0.05, RUBBER), (1.52, 0.044, 0.047, RUBBER), (1.58, 0.044, 0.05, RUBBER),
             (1.60, 0, 0, RUBBER)]
    body.limb(1, 1, between(torso, 0.02), (0, -0.005),
              chain(1, 1, ["Hips", "Spine", "Chest", "UpperChest", "Neck", "Head"], 0.05), sides=24)
    head = [(1.545, 0, 0, SHELL), (1.55, 0.03, 0.04, SHELL), (1.575, 0.055, 0.075, SHELL), (1.64, 0.074, 0.094, ACCENT),
            (1.68, 0.077, 0.097, SHELL), (1.73, 0.07, 0.09, SHELL), (1.77, 0.045, 0.06, SHELL),
            (1.785, 0.02, 0.03, SHELL), (1.788, 0, 0, SHELL)]
    body.limb(1, 1, between(head, 0.015), (0, 0.02), lambda place: {"Head": 1.0}, sides=24)
    for side, sign in (("Left", 1), ("Right", -1)):
        leg = [(0.975, 0, 0, SHELL), (0.965, 0.045, 0.05, SHELL), (0.92, 0.078, 0.085, SHELL),
               (0.80, 0.077, 0.082, SHELL), (0.60, 0.058, 0.062, SHELL), (0.545, 0.052, 0.056, RUBBER),
               (0.49, 0.05, 0.055, RUBBER), (0.435, 0.047, 0.052, SHELL), (0.35, 0.05, 0.058, SHELL),
               (0.20, 0.037, 0.04, SHELL), (0.125, 0.031, 0.036, RUBBER), (0.08, 0.031, 0.038, RUBBER),
               (0.055, 0, 0, RUBBER)]
        body.limb(1, sign, between(leg, 0.02), (sign * 0.095, 0),
                  chain(1, -1, [side + name for name in ("Thigh", "ThighTwist", "Shin", "ShinTwist", "Foot")], 0.05))
        # The foot: from the heel ahead.
        foot = [(-0.07, 0, 0, SHELL), (-0.062, 0.022, 0.02, SHELL), (-0.03, 0.034, 0.036, SHELL),
                (0.03, 0.037, 0.038, SHELL), (0.10, 0.043, 0.026, SHELL), (0.13, 0.044, 0.02, RUBBER),
                (0.16, 0.042, 0.017, SHELL), (0.185, 0.032, 0.013, SHELL), (0.195, 0, 0, SHELL)]
        rings = [((sign * 0.097, 0.002 + deep, at), (wide, 0, 0), (0, deep, 0), stuff)
                 for at, wide, deep, stuff in between(foot, 0.015)]
        body.tube(rings, chain(2, 1, [side + "Foot", side + "Toes"], 0.02))
        arm = [(0.10, 0, 0, SHELL), (0.11, 0.035, 0.035, SHELL), (0.15, 0.056, 0.056, SHELL),
               (0.21, 0.052, 0.054, SHELL), (0.36, 0.039, 0.042, SHELL), (0.40, 0.036, 0.038, RUBBER),
               (0.44, 0.034, 0.036, RUBBER), (0.48, 0.035, 0.038, SHELL), (0.52, 0.036, 0.04, SHELL),
               (0.63, 0.024, 0.028, SHELL), (0.655, 0.022, 0.026, RUBBER), (0.69, 0.018, 0.028, RUBBER),
               (0.705, 0, 0, RUBBER)]
        body.limb(0, sign, between(arm, 0.02), (1.43, 0),
                  chain(0, sign, [side + name for name in ("Clavicle", "UpperArm", "UpperArmTwist", "Forearm",
                                                           "ForearmTwist", "Hand")], 0.045))
        palm = [(0.668, 0, 0, SHELL), (0.675, 0.012, 0.024, SHELL), (0.71, 0.017, 0.04, SHELL),
                (0.76, 0.015, 0.043, SHELL), (0.782, 0.009, 0.036, SHELL), (0.786, 0, 0, SHELL)]
        body.limb(0, sign, between(palm, 0.015), (1.425, 0.002), lambda place, side=side: {side + "Hand": 1.0})
        for finger, (x, y, z, length) in FINGERS.items():
            thick = 0.0085 if finger == "Little" else 0.0105 if finger == "Thumb" else 0.0095
            names = [f"{side}{finger}{part}" for part in (1, 2, 3)]
            slant = 1 if finger == "Thumb" else 0
            rows = [(-0.006, 0), (-0.003, thick), (length * 1.0, thick), (length * 1.9, thick * 0.92),
                    (length * 2.8, thick * 0.8), (length * 3.0, thick * 0.5), (length * 3.05, 0)]
            fine = between([(at, r, r, SHELL) for at, r in rows], length / 3)
            rings = [((sign * (x + at), y, z + slant * at), (0, wide, 0), (-sign * slant * deep * 0.7, 0, deep), stuff)
                     for at, wide, deep, stuff in fine]
            body.tube(rings, chain(0, sign, names, 0.006), sides=8)
    return body


# --- how it moves ---


def bump(phase, at, width):
    """1 at the phase, falling to 0 within the width on both sides, going round."""
    away = abs((phase - at + 0.5) % 1 - 0.5) / width
    return 0 if away >= 1 else (0.5 + 0.5 * math.cos(math.pi * away))


def wave(phase, shift=0.0):
    return math.cos(2 * math.pi * (phase - shift))


def curl(pose, side, amounts):
    """Bends the fingers: degrees for each of their joints."""
    sign = 1 if side == "Left" else -1
    for finger in FINGERS:
        for part in range(3):
            if finger == "Thumb":
                pose[f"{side}Thumb{part + 1}"] = (0, 0.35 * sign * amounts, 0)
            else:
                pose[f"{side}{finger}{part + 1}"] = (0, 0, -sign * amounts)


def arm(pose, side, forward, out, elbow):
    """The arm hangs down, `forward` degrees ahead and `out` to the side, and is bent at the elbow."""
    sign = 1 if side == "Left" else -1
    pose[side + "Clavicle"] = (0, 0, -sign * 4)
    pose[side + "UpperArm"] = (-forward, 0, -sign * (86 - out))
    pose[side + "Forearm"] = (0, -sign * elbow, 0)


def idle(seconds):
    breath = wave(seconds / 3, 0.25)
    sway = wave(seconds / 6 * 2, 0.1)
    pose = {"Spine": (1.2 * breath, 0, 0.6 * sway), "Chest": (-1.6 * breath, 0, -0.4 * sway),
            "UpperChest": (-0.8 * breath, 0, 0), "Neck": (3 + 0.8 * breath, 0, 0), "Head": (-3, 4 * sway, 0),
            "HipsAt": (0.006 * sway, -0.004 - 0.003 * breath, 0)}
    for side, sign in (("Left", 1), ("Right", -1)):
        arm(pose, side, 4 + 1.5 * breath, 9 + breath, 14 + 2 * breath)
        pose[side + "Thigh"] = (-4, sign * 5, sign * 3)
        pose[side + "Shin"] = (8, 0, 0)
        pose[side + "Foot"] = (-4, 0, -sign * 3)
        curl(pose, side, 14 + breath)
    return pose


def step(phase, swing, lift, strike, push):
    """One leg over a round that begins when its heel touches the ground: the angles of thigh, shin and foot. `swing`
    is how far the thigh goes, `lift` how far the knee bends, `strike` and `push` turn the foot at both ends."""
    thigh = -(swing[0] + swing[1] * wave(phase, 0.0) + swing[2] * wave(2 * phase, 0.2))
    shin = lift[0] + lift[1] * bump(phase, 0.13, 0.16) + lift[2] * bump(phase, lift[3], 0.27)
    # How the foot stands on the ground, whatever the leg above it does.
    foot = -strike * bump(phase, 0.0, 0.1) + push * bump(phase, lift[3] - 0.1, 0.24) - strike * bump(phase, 0.92, 0.1)
    return thigh, shin, foot - thigh - shin


def go(seconds, length, swing, lift, strike, push, lean, twist, arms, elbows, fist, fly):
    phase = seconds / length
    turn = wave(phase, 0.0)
    pose = {"Hips": (lean * 0.4, -twist * turn, 2.0 * wave(phase, 0.2)),
            "Spine": (lean * 0.3, twist * 0.6 * turn, -1.0 * wave(phase, 0.2)),
            "Chest": (lean * 0.3, twist * 0.9 * turn, -1.0 * wave(phase, 0.2)),
            "UpperChest": (0, twist * 0.5 * turn, 0),
            "Neck": (-lean * 0.4, -twist * 0.5 * turn, 0), "Head": (-lean * 0.4, -twist * 0.5 * turn, 0),
            "HipsAt": (0.012 * wave(phase, 0.2), fly * (0.5 - 0.5 * wave(2 * phase, 0.1)), 0)}
    for side, shift in (("Left", 0.0), ("Right", 0.5)):
        thigh, shin, foot = step((phase - shift) % 1, swing, lift, strike, push)
        pose[side + "Thigh"] = (thigh, 0, 0)
        pose[side + "Shin"] = (shin, 0, 0)
        pose[side + "Foot"] = (foot, 0, 0)
        pose[side + "Toes"] = (-0.6 * push * bump((phase - shift) % 1, lift[3] - 0.14, 0.14), 0, 0)
        ahead = -wave(phase, shift)
        arm(pose, side, arms[0] + arms[1] * ahead, arms[2], elbows[0] + elbows[1] * (0.5 + 0.5 * ahead))
        curl(pose, side, fist)
    return pose


def walk(seconds):
    return go(seconds, 1.0, (5, 22, 2), (4, 12, 54, 0.72), 16, 38, 4, 5, (2, 20, 8), (12, 16), 18, 0)


def run(seconds):
    return go(seconds, 0.7, (16, 38, 3), (12, 26, 84, 0.66), 4, 50, 14, 9, (-8, 38, 14), (82, 18), 55, 0.075)


def wave_hand(seconds):
    pose = idle(0)
    up = smooth(0, 0.45, seconds) * (1 - smooth(1.55, 2.0, seconds))
    shake = math.sin(2 * math.pi * (seconds - 0.45) / 0.4) * smooth(0.4, 0.55, seconds) * (1 - smooth(1.4, 1.6, seconds))

    def go_to(name, target):
        pose[name] = tuple(a + (b - a) * up for a, b in zip(pose.get(name, (0, 0, 0)), target))

    go_to("RightClavicle", (0, 0, -8))
    go_to("RightUpperArm", (-20, 0, 12))
    go_to("RightForearm", (0, 0, -78 - 16 * shake))
    go_to("RightHand", (0, 0, 8 - 14 * shake))
    go_to("Head", (-2, -8, 4))
    for finger in FINGERS:
        for part in range(3):
            go_to(f"Right{finger}{part + 1}", (0, 0, 0))
    return pose


def matrix_of(turn):
    x, y, z, w = quaternion(*turn)
    return ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
            (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
            (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))


def lowest(pose):
    """How far the soles reach down when the hips stay where they rest."""
    turns, places = {}, {}
    for name in ORDER:
        parent, rest = JOINTS[name]
        own = matrix_of(pose.get(name, (0, 0, 0)))
        if parent is None:
            turns[name], places[name] = own, rest
            continue
        above = turns[parent]
        offset = [a - b for a, b in zip(rest, JOINTS[parent][1])]
        places[name] = tuple(p + sum(m * o for m, o in zip(row, offset)) for p, row in zip(places[parent], above))
        turns[name] = tuple(tuple(sum(row[k] * own[k][column] for k in range(3)) for column in range(3))
                            for row in above)
    low = 9
    for side in ("Left", "Right"):
        for joint, offset in ((side + "Foot", (0, -0.088, -0.06)), (side + "Foot", (0, -0.088, 0.1)),
                              (side + "Toes", (0, -0.023, 0.05))):
            low = min(low, places[joint][1] + sum(m * o for m, o in zip(turns[joint][1], offset)))
    return low


def add_clip(file, name, function, seconds, rate, loops):
    count = round(seconds * rate)
    times = [i / rate for i in range(count + 1)]
    poses = [function(0 if loops and i == count else time) for i, time in enumerate(times)]
    if loops:
        poses[-1] = poses[0]
    keys = file.accessor(times, "SCALAR", bounds=True)
    clip = {"name": name, "samplers": [], "channels": []}

    def channel(joint, path, output, step):
        clip["samplers"].append({"input": output[0], "output": output[1], "interpolation": step})
        clip["channels"].append({"sampler": len(clip["samplers"]) - 1, "target": {"node": 1 + joint, "path": path}})

    for index, joint in enumerate(ORDER):
        turns = [quaternion(*pose.get(joint, (0, 0, 0))) for pose in poses]
        if all(turn == [0, 0, 0, 1] for turn in turns):
            continue
        whole = [[round(value * 32767) for value in turn] for turn in turns]
        channel(index, "rotation", (keys, file.accessor(whole, "VEC4", "h", 5122, True)), "LINEAR")
    rest = JOINTS["Hips"][1]
    places = []
    for pose in poses:
        shift = pose["HipsAt"]
        places.append((rest[0] + shift[0], rest[1] + shift[1] - lowest(pose), rest[2] + shift[2]))
    channel(0, "translation", (keys, file.accessor(places, "VEC3")), "LINEAR")
    file.document["animations"].append(clip)


def main(folder):
    folder.mkdir(parents=True, exist_ok=True)
    file = Gltf("tools/MakeMannequin.py", scene=0, scenes=[{"nodes": []}], nodes=[], meshes=[], skins=[], materials=[],
                accessors=[], bufferViews=[], animations=[])
    materials = [file.material("Shell", (0.62, 0.63, 0.66, 1), 0.0, 0.42),
                 file.material("Rubber", (0.035, 0.037, 0.042, 1), 0.0, 0.7),
                 file.material("Accent", (0.02, 0.16, 0.75, 1), 0.0, 0.25)]
    mesh = file.mesh("Mannequin", list(zip(make_body().parts, materials)))
    file.node("Mannequin", mesh=mesh, skin=0)
    nodes = {}
    for name, (parent, place) in JOINTS.items():
        above = JOINTS[parent][1] if parent else (0, 0, 0)
        nodes[name] = file.node(name, nodes.get(parent), at=[round(a - b, 5) for a, b in zip(place, above)])
    assert nodes["Hips"] == 1
    inverse = [(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1) for _, (x, y, z) in JOINTS.values()]
    file.document["skins"].append({"joints": list(nodes.values()), "skeleton": nodes["Hips"],
                                   "inverseBindMatrices": file.accessor(inverse, "MAT4")})
    add_clip(file, "Idle", idle, 3.0, 15, True)
    add_clip(file, "Walk", walk, 1.0, 30, True)
    add_clip(file, "Run", run, 0.7, 30, True)
    add_clip(file, "Wave", wave_hand, 2.0, 30, False)
    (folder / "Mannequin.glb").write_bytes(file.binary())
    parts = file.document["meshes"][0]["primitives"]
    print(f"{len(file.binary()) / 1000:.0f} kB,",
          sum(file.document["accessors"][part["attributes"]["POSITION"]]["count"] for part in parts), "vertices,",
          sum(file.document["accessors"][part["indices"]]["count"] for part in parts) // 3, "triangles")


main(Path(sys.argv[1]))

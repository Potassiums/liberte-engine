"""Makes a project to listen to: soft music that is the same everywhere, a brook at the left, a clock at the right, a bee
that flies round the listener and a train that passes in front. Its sounds are calculated here. Needs only Python itself.

    python tools/MakeSoundRoom.py <a new folder> build/windows/bin/Release/editor.exe

The scene is made by the editor, without its window and silent, and is told at the end as it would sound: how loud it is on
each side, second by second. To listen, open the project in the editor and play it.
"""
import json
import math
import random
import struct
import subprocess
import sys
from pathlib import Path

RATE = 48000
TURN = 2 * math.pi


def write_wav(path, *sides):
    frames = [max(-1, min(1, value)) for frame in zip(*sides) for value in frame]
    data = struct.pack(f"<{len(frames)}h", *(round(value * 32767) for value in frames))
    size = 2 * len(sides)
    path.write_bytes(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                     struct.pack("<IHHIIHH", 16, 1, len(sides), RATE, RATE * size, size, 16) + b"data" +
                     struct.pack("<I", len(data)) + data)


# All of these are repeated, so what goes on over their end goes on at their beginning.


def music(seconds=16):
    """Four chords, picked note by note."""
    left, right = ([0.0] * (seconds * RATE) for _ in range(2))
    chords = ((57, 60, 64, 69), (53, 60, 65, 69), (48, 55, 64, 67), (55, 59, 62, 67))
    for step in range(seconds * 2):
        note = chords[step // 8][(0, 2, 1, 3, 2, 1, 3, 2)[step % 8]]
        cycles = 440 * 2 ** ((note - 69) / 12)
        first, place = step * RATE // 2, 0.5 + 0.3 * math.sin(step)
        for at in range(3 * RATE):
            time = at / RATE
            value = math.exp(-1.6 * time) * min(1, time * 200) * min(1, (3 - time) * 20) * 0.16
            value *= math.sin(TURN * cycles * time) + 0.25 * math.sin(2 * TURN * cycles * time)
            left[(first + at) % len(left)] += value * math.cos(place * math.pi / 2)
            right[(first + at) % len(left)] += value * math.sin(place * math.pi / 2)
    return left, right


def bee(seconds=2):
    out = []
    for at in range(seconds * RATE):
        time = at / RATE
        phase = TURN * (190 * time + 1.2 * math.sin(TURN * 3 * time))
        out.append(sum(math.sin(phase * n) / n for n in range(1, 9)) * (0.2 + 0.05 * math.sin(TURN * 11 * time)))
    return out


def brook(seconds=6):
    """Noise without its highs and lows, in which it bubbles here and there."""
    dice = random.Random(1)
    noise = [dice.uniform(-1, 1) for _ in range(seconds * RATE)]
    out, slow, fast = [0.0] * len(noise), 0.0, 0.0
    for _ in range(2):  # The second time it begins as it ended.
        for at, value in enumerate(noise):
            fast += 0.12 * (value - fast)
            slow += 0.02 * (fast - slow)
            out[at] = 0.7 * (fast - slow)
    for _ in range(seconds * 14):
        first, cycles, loudness = dice.randrange(len(out)), dice.uniform(400, 1100), dice.uniform(0.02, 0.09)
        for at in range(RATE // 15):
            time = at / RATE
            out[(first + at) % len(out)] += loudness * math.sin(TURN * cycles * (1 + 4 * time) * time) * math.sin(
                math.pi * time * 15)
    return out


def clock():
    out = [0.0] * RATE
    for first, cycles in ((0, 2100), (RATE // 2, 1600)):
        for at in range(RATE // 12):
            time = at / RATE
            out[first + at] = 0.7 * math.exp(-90 * time) * math.sin(TURN * cycles * time) * min(1, time * 4000)
    return out


def train(seconds=2):
    """Its engine, and the wheels on the joints of the rails."""
    dice = random.Random(2)
    noise = [dice.uniform(-1, 1) for _ in range(seconds * RATE)]
    out, low = [0.0] * len(noise), 0.0
    for _ in range(2):
        for at, value in enumerate(noise):
            time = at / RATE
            low += 0.03 * (value - low)
            knock = sum(math.exp(-30 * ((time - beat) % 1)) for beat in (0, 0.16))
            out[at] = low * (1.2 + 3 * knock) + 0.13 * math.sin(TURN * 62 * time) + 0.08 * math.sin(TURN * 93 * time)
    return out


class Editor:
    def __init__(self, command):
        self.last = 0
        self.program = subprocess.Popen([*command, "--mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        encoding="utf-8")
        self.ask("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                "clientInfo": {"name": "MakeSoundRoom", "version": "1"}})
        self.send({"method": "notifications/initialized"})

    def send(self, message):
        self.program.stdin.write(json.dumps({"jsonrpc": "2.0", **message}) + "\n")
        self.program.stdin.flush()

    def ask(self, method, parameters):
        self.last += 1
        self.send({"id": self.last, "method": method, "params": parameters})
        while True:
            line = self.program.stdout.readline()
            if not line:
                sys.exit("The editor has ended")
            answer = json.loads(line)
            if answer.get("id") == self.last:
                return answer["result"]

    def use(self, command, **arguments):
        result = self.ask("tools/call", {"name": command.replace(".", "_"), "arguments": arguments})
        text = result["content"][0]["text"]
        if result.get("isError"):
            sys.exit(f"{command}: {text}")
        return json.loads(text)

    def close(self):
        self.program.stdin.close()
        self.program.wait(30)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    folder = Path(sys.argv[1]).resolve()
    # Windows does not find a program by a path like the one above.
    command = [str(Path(part).resolve()) if Path(part).is_file() else part for part in sys.argv[2:]]
    if folder.exists():
        sys.exit(f"{folder} is there already")
    editor = Editor(command)
    editor.use("Project.Create", Folder=str(folder), Name="Sound Room")
    sounds = folder / "Sounds"
    sounds.mkdir()
    write_wav(sounds / "Music.wav", *music())
    for make in (bee, brook, clock, train):
        write_wav(sounds / f"{make.__name__.capitalize()}.wav", make())
    editor.use("Asset.Refresh")
    asset = {entry["Name"]: entry["Asset"] for kind in ("Sound", "Mesh") for entry in
             editor.use("Asset.List", Kind=kind)["Assets"]}

    def create(name, position, parent=None, turned=(0, 0, 0), size=(1, 1, 1), shape=None, color=None, **components):
        if shape:
            paint = editor.use("Asset.Create", Path=f"Materials/{name}.material", Values={"Color": [*color, 1]})["Asset"]
            components["MeshRenderer"] = {"Mesh": asset[shape], "Materials": [paint]}
        components["Transform"] = {"Position": position, "Rotation": turned, "Scale": size}
        return editor.use("Entity.Create", Name=name, Parent=parent, Components=components)["Entity"]

    def source(sound, **more):
        return {"Sound": asset[sound], "Loops": True, **more}

    create("Sun", [0, 5, 0], turned=[-50, 30, 0], DirectionalLight={})
    create("Sky", [0, 0, 0], Sky={})
    create("Camera", [0, 1.7, 6], Camera={})
    create("Floor", [0, 0, 0], size=[200, 1, 60], shape="Plane", color=[0.2, 0.24, 0.17])
    create("Music", [0, 0, 0], SoundSource=source("Music", Volume=0.5, Group="Music", IsInSpace=False, Priority=100,
                                                  FadeSeconds=2))
    create("Brook", [-5, 0.1, 1], size=[1, 0.2, 6], shape="Cube", color=[0.05, 0.25, 0.6],
           SoundSource=source("Brook", Near=1.5, Far=25))
    create("Clock", [3.5, 1, 1.5], size=[0.6, 2, 0.4], shape="Cube", color=[0.6, 0.25, 0.06],
           SoundSource=source("Clock", Near=1, Far=20))
    way = create("The bee's way", [0, 1.7, 6], Body={"Kind": "Kinematic", "AngularVelocity": [0, 0.8, 0]})
    create("Bee", [0, 0, -2.5], parent=way, size=[0.15, 0.15, 0.15], shape="Sphere", color=[0.9, 0.6, 0.02],
           SoundSource=source("Bee", Near=1, Far=12))
    create("Train", [-60, 1, -6], size=[8, 2, 2], shape="Cube", color=[0.55, 0.03, 0.03],
           Body={"Kind": "Kinematic", "Velocity": [10, 0, 0]}, SoundSource=source("Train", Near=8, Far=45))
    editor.use("Scene.Save", Path="Room.scene")
    editor.use("Project.Set", Values={"StartScene": "Room.scene"})
    editor.use("Project.Save")

    heard = editor.use("Sound.Check", Seconds=14, Window=1)
    print(f"Peak {heard['Peak']} dB, loudness {heard['Loudness']} dB")
    for line in heard["Levels"]:
        print(f"{line['At']:5.1f} s   left {line['Left']:6.1f} dB   right {line['Right']:6.1f} dB   {line['Groups']}")
    for warning in heard["Warnings"]:
        print("Warning:", warning)
    editor.close()


if __name__ == "__main__":
    main()

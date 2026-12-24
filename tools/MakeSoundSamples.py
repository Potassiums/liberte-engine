"""Writes tests/Unit/SoundSamples.h: a short tone as WAV, FLAC and MP3. The files are written here, bit by bit, so that
nothing has to be installed or downloaded for them."""
import math
import pathlib
import struct


class Bits:
    def __init__(self):
        self.text = []

    def add(self, value, count):
        self.text.append(format(value & ((1 << count) - 1), f"0{count}b") if count else "")

    def bytes(self, size=0):
        text = "".join(self.text)
        text = text.ljust(max(size * 8, (len(text) + 7) // 8 * 8), "0")
        return int(text, 2).to_bytes(len(text) // 8, "big")


def checksum(data, polynomial, width):
    rest = 0
    for byte in data:
        rest ^= byte << (width - 8)
        for _ in range(8):
            rest = (rest << 1) ^ polynomial if rest >> (width - 1) else rest << 1
            rest &= (1 << width) - 1
    return rest


def wav(samples, rate):
    data = struct.pack(f"<{len(samples)}h", *samples)
    return (b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(data)) + data)


def flac(samples, rate, block=192):
    """Each sample as its distance from the straight line through the two before it, in Rice's code."""
    info = Bits()
    for value, count in ((block, 16), (block, 16), (0, 24), (0, 24), (rate, 20), (0, 3), (15, 5), (len(samples), 36)):
        info.add(value, count)
    out = b"fLaC\x80" + struct.pack(">I", 34)[1:] + info.bytes() + bytes(16)
    for number in range(0, (len(samples) + block - 1) // block):
        part = samples[number * block:(number + 1) * block]
        # The size of the block follows in 16 bits, the rate is that of the file, one channel of 16 bits.
        head = bytes([0xFF, 0xF8, 0x70, 0x08, number]) + struct.pack(">H", len(part) - 1)
        body = Bits()
        body.add(0b00010100, 8)  # Predicted by a line.
        body.add(part[0], 16)
        body.add(part[1], 16)
        rest = [part[i] - 2 * part[i - 1] + part[i - 2] for i in range(2, len(part))]
        folded = [2 * value if value >= 0 else -2 * value - 1 for value in rest]
        rice = max(0, min(14, int(math.log2(sum(folded) / len(folded) + 1))))
        body.add(0, 6)  # All in one partition.
        body.add(rice, 4)
        for value in folded:
            body.text.append("0" * (value >> rice) + "1")
            body.add(value, rice)
        frame = head + bytes([checksum(head, 0x07, 8)]) + body.bytes()
        out += frame + struct.pack(">H", checksum(frame, 0x8005, 16))
    return out


def mp3(frames, line, gain, delay=None, padding=0):
    """44100 Hz, one channel, 32 kbit/s. In every frame the same one of the 576 frequency lines sounds."""
    def frame(data):
        return (b"\xff\xfb\x10\xc0" + data).ljust(144 * 32000 // 44100, b"\0")

    codes = Bits()
    for _ in range(line // 2):
        codes.add(1, 1)  # Two lines that are silent.
    codes.add(0b01 if line % 2 == 0 else 0b001, 2 if line % 2 == 0 else 3)
    codes.add(0, 1)
    length = sum(map(len, codes.text))
    side = Bits()
    side.add(0, 9 + 5 + 4)
    for _ in range(2):
        for value, count in ((length, 12), (line // 2 + 1, 9), (gain, 8), (0, 4), (0, 1), (1, 5), (1, 5), (1, 5), (15, 4),
                             (7, 3), (0, 3)):
            side.add(value, count)
    main = Bits()
    main.text = codes.text * 2
    out = b""
    if delay is not None:
        tag = b"Info" + struct.pack(">II", 1, frames) + b"LAME3.100" + bytes(12)
        tag += bytes([delay >> 4, (delay & 15) << 4 | padding >> 8, padding & 255]) + bytes(12)
        out += frame(bytes(17) + tag)
    return out + frame(side.bytes() + main.bytes()) * frames


if __name__ == "__main__":
    tone = [round(12000 * math.sin(2 * math.pi * 440 * i / 8000)) for i in range(500)]
    samples = [("ToneWav", "440 Hz, 500 samples of 16 bits at 8000 Hz.", wav(tone, 8000)),
               ("ToneFlac", "The same.", flac(tone, 8000)),
               ("ToneMp3", "10 frames of 1152 samples at 44100 Hz, about 1150 Hz.", mp3(10, 30, 200)),
               ("CutMp3", "The same, but it says that its first 576 + 529 samples and its last 1000 - 529 do not belong to it.",
                mp3(10, 30, 200, 576, 1000))]
    lines = ["#pragma once", "// Made by tools/MakeSoundSamples.py. Do not edit.", "", "namespace Tests", "{", ""]
    for name, note, data in samples:
        lines += [f"// {note}", f'inline constexpr const char* {name} =']
        text = data.hex()
        lines += [f'\t"{text[i:i + 112]}"' for i in range(0, len(text), 112)]
        lines[-1] += ";"
    lines += ["", "} // namespace Tests", ""]
    folder = pathlib.Path(__file__).resolve().parent.parent
    (folder / "tests/Unit/SoundSamples.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")

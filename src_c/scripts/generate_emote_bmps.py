"""Regenerate procedural artwork as BMP using the firmware's Adafruit GFX rasterizer.
Requires g++ and PlatformIO's installed Adafruit GFX dependency. Existing BMPs
and MPH files are preserved. Runtime assets live in data/faces; complete menu
previews live in emotes_bmp and are illustrative snapshots of animated emotes.
"""
import json
import re
import zlib
import shutil
import struct
import sys
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FACES = ROOT / "data/faces"
EXPORT = ROOT / "scripts/bmp_export"


def read_bmp(path):
    data = path.read_bytes()
    offset, = struct.unpack_from("<I", data, 10)
    w, h = struct.unpack_from("<ii", data, 18)
    depth, = struct.unpack_from("<H", data, 28)
    assert depth == 24 and w > 0 and h > 0, path
    stride = (w * 3 + 3) & ~3
    pixels = []
    for y in range(h):
        row = offset + (h - 1 - y) * stride
        pixels.append([tuple(data[row+x*3:row+x*3+3][::-1]) for x in range(w)])
    return pixels


def write_bmp(path, pixels):
    h, w = len(pixels), len(pixels[0])
    stride = (w * 3 + 3) & ~3
    header = b"BM" + struct.pack("<IHHI", 54 + stride*h, 0, 0, 54)
    header += struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, stride*h, 2835, 2835, 0, 0)
    rows = [b"".join(bytes(rgb[::-1]) for rgb in row) + bytes(stride-w*3) for row in pixels[::-1]]
    path.write_bytes(header + b"".join(rows))


def contact_sheet(target, recipes):
    w, h = 1152, 166 * ((len(recipes) + 3) // 4)
    pixels = [[(16, 20, 28)] * w for _ in range(h)]
    font = (ROOT / "include/fonts.h").read_text().split("faceGlyph")[0]
    glyphs = {int(n): [int(x) for x in v.split(",")]
              for n, v in re.findall(r'case (\d+): \{ static const uint8_t v\[\]=\{([^}]+)\}', font)}
    for i, name in enumerate(recipes):
        x0, y0 = (i % 4) * 288, (i // 4) * 166
        for j, ch in enumerate(name.upper()):
            for xx, column in enumerate(glyphs.get(ord(ch), [0]*5)):
                for yy in range(7):
                    if column & (1 << yy):
                        for dy in range(2):
                            for dx in range(2):
                                pixels[y0+7+yy*2+dy][x0+16+j*12+xx*2+dx] = (230, 235, 245)
        image = read_bmp(target / (name.replace(" ", "_") + ".bmp"))
        for y, row in enumerate(image):
            for x, color in enumerate(row):
                for dy in range(4):
                    for dx in range(4):
                        pixels[y0+28+y*4+dy][x0+16+x*4+dx] = color
    raw = b"".join(b"\x00" + b"".join(bytes(c) for c in row) for row in pixels)
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    (target / "preview.png").write_bytes(png + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def previews():
    target = ROOT / "emotes_bmp"
    target.mkdir(exist_ok=True)
    # Each recipe is eye, nose, mouth or a fullscreen bitmap.
    recipes = {
        "Hearth": ["hearth", "nose", "mouth"],
        "Sleep": ["night"], "Danger": ["danger"],
        "Angry": ["angry", "nose", "sad_mouth"],
        "Question": ["question_full"], "Slots": ["slots"],
        "Blep": ["eye", "nose", "blep"],
        "Dead": ["cross", "nose", "sad_mouth"],
        "Annoyed": ["annoyed", "nose", "sad_mouth"],
        "Name": ["name"], "Clock": ["clock"],
        "Cross": ["cross", "nose", "mouth"],
        "Narrow": ["eye_blink", "nose", "flat_mouth"],
        "Open eye": ["eye_open", "nose", "mouth_speak"],
        "OwO": ["eye_open", "blank", "wwww"],
        "Sad": ["sad_eye", "nose", "sad_mouth"],
        "UwU": ["u", "blank", "wwww"], "UwU Full": ["uwu_text"], "BSOD": ["bsod"],
        "Speak": ["eye", "nose", "mouth"], "Scream": ["eye", "nose", "mouth"],
    }
    def paste(canvas, name, x, y, red=False, transparent=False):
        image = read_bmp(FACES / (name + ".bmp"))
        for yy, row in enumerate(image):
            for xx, rgb in enumerate(row):
                if not (0 <= x+xx < 64 and 0 <= y+yy < 32):
                    continue
                if transparent and rgb == (0, 0, 0):
                    continue
                # Match runtime face palette and RGB565 precision.
                r, g, b = rgb
                if (r >> 3, g >> 2, b >> 3) == (2, 57, 31):
                    r, g, b = 80, 235, 255
                rgb = ((r >> 3)*255//31, (g >> 2)*255//63, (b >> 3)*255//31)
                if red and rgb != (0, 0, 0):
                    rgb = (255, 0, 0)
                canvas[y+yy][x+xx] = rgb
    for name, parts in recipes.items():
        canvas = [[(0, 0, 0)] * 64 for _ in range(32)]
        if len(parts) == 1:
            paste(canvas, parts[0], 0, 0)
        else:
            # Physical LEFT panel, unmirrored face, idle animation phase.
            paste(canvas, parts[1], 0, 0, name in ("Angry", "Dead"))
            paste(canvas, parts[0], 31, 0, name in ("Angry", "Dead"))
            paste(canvas, parts[2], 0, 16, name in ("Angry", "Dead"))
        if name == "Clock":
            for i, ch in enumerate("12:34"):
                paste(canvas, "clock_" + ("10" if ch == ":" else ch), 3+i*12, 9, transparent=True)
        elif name == "Sleep":
            for i, (x, y) in enumerate(((38, 5), (54, 10), (43, 19), (57, 26), (7, 27))):
                paste(canvas, "star_large" if i % 2 == 0 else "star_small", x-1, y-1, transparent=True)
        elif name == "Slots":
            for i in range(3):
                paste(canvas, "slot_symbol_"+str(i), 4+20*i, 8, transparent=True)
        write_bmp(target / (name.replace(" ", "_") + ".bmp"), canvas)
    (target / "manifest.json").write_text(json.dumps({
        "size": [64, 32], "panel": "physical LEFT, unmirrored",
        "note": "Static menu previews; firmware animates BMP parts from data/faces. Clock shows 12:34; Sleep shows all stars; Slots shows example symbols.",
        "emotes": recipes,
    }, indent=2) + "\n", encoding="utf-8")
    contact_sheet(target, recipes)
    print(f"{len(recipes)} complete emote BMP previews written to {target}")


def main():
    compiler = shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        raise SystemExit("Install g++ or clang++ and add it to PATH.")
    gfx = ROOT / ".pio/libdeps/matrixportal_s3/Adafruit GFX Library"
    if not (gfx / "Adafruit_GFX.cpp").is_file():
        raise SystemExit("Install firmware dependencies first: pio pkg install -d src_c")
    binary = ROOT / "test/bin/export_bmp.exe"
    binary.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([compiler, "-std=c++17", "-DARDUINO=100", "-I"+str(EXPORT),
                    "-I"+str(gfx), "-I"+str(ROOT / "include"), str(EXPORT / "export.cpp"),
                    str(gfx / "Adafruit_GFX.cpp"), str(ROOT / "src/core.cpp"),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary), str(FACES)], check=True)
    previews()


if __name__ == "__main__":
    if "--previews-only" in sys.argv:
        previews()
    else:
        main()

"""PlatformIO preflight: avoid uploading an incomplete filesystem image."""
Import("env")
from pathlib import Path

root = Path(env.subst("$PROJECT_DIR"))
required = [root / "data/faces/eye.bmp", root / "data/static/index.html", root / "data/static/portal.html",
            root / "data/transitions/mouth--mouth_speak.mph"]
for path in required:
    if not path.is_file():
        raise RuntimeError("Missing asset: {}. Run scripts/sync_assets.py".format(path))

# Validate every bitmap used by the C++ renderer, including sprite parts.
import re
import struct
source = (root / "src/core.cpp").read_text()
names = re.search(r'const char\* assetName\(Asset a\).*?names\[\]=\{(.*?)\};', source, re.S)
required_names = set(filter(None, re.findall(r'"([^"\n]*)"', names.group(1))))
graphics = (root / "src/graphics.cpp").read_text()
sprites = re.search(r'const char\* sprites\[\]=\{(.*?)\};', graphics, re.S)
required_names.update(re.findall(r'"([^"\n]+)"', sprites.group(1)))
for name in sorted(required_names):
    path = root / "data/faces" / (name + ".bmp")
    data = path.read_bytes() if path.is_file() else b""
    if len(data) < 54 or data[:2] != b"BM":
        raise RuntimeError("Missing/invalid BMP: {}. Restore assets or run scripts/generate_emote_bmps.py".format(path))
    width, height = struct.unpack_from("<ii", data, 18)
    if not (0 < width <= 128 and 0 < abs(height) <= 64):
        raise RuntimeError("Invalid BMP dimensions: {}".format(path))

    depth, = struct.unpack_from("<H", data, 28)
    compression, = struct.unpack_from("<I", data, 30)
    offset, = struct.unpack_from("<I", data, 10)
    stride = ((width * depth + 31) // 32) * 4
    if depth not in (1, 4, 8, 24, 32) or compression or offset + stride * abs(height) > len(data):
        raise RuntimeError("Unsupported/truncated BMP: {}".format(path))

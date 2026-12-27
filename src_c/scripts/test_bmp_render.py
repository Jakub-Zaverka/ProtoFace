"""Compare BMP rendering pixel-for-pixel with the previous procedural renderer."""
import shutil
import subprocess
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/graphics.cpp").read_text()
dynamic = source[source.index("void Graphics::dynamic("):source.index("\nvoid Graphics::render(")]
target = ROOT / "test/bin/test_bmp_render.cpp"
target.parent.mkdir(exist_ok=True)
header = (ROOT / "test/bmp_render_harness.h").read_text()
main = (ROOT / "test/bmp_render_main.inc").read_text()
target.write_text(header + "\n" + dynamic + "\n" + main)
gfx = ROOT / ".pio/libdeps/matrixportal_s3/Adafruit GFX Library"
compiler = shutil.which("g++") or shutil.which("clang++")
if not compiler:
    raise SystemExit("Install g++ or clang++ and add it to PATH.")
binary = target.with_suffix(".exe")
subprocess.run([compiler, "-std=c++17", "-DARDUINO=100", "-I"+str(ROOT / "scripts/bmp_export"),
                "-I"+str(gfx), "-I"+str(ROOT / "include"), "-I"+str(ROOT / "test"),
                str(target), str(gfx / "Adafruit_GFX.cpp"), str(ROOT / "src/core.cpp"),
                "-o", str(binary)], check=True)
subprocess.run([str(binary), str(ROOT / "data/faces")], check=True)

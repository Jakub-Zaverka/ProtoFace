"""Exercise the pinned DMA library's pixel method on host memory, without hardware.

Run after building matrixportal_s3_dma_test (which fetches the pinned dependency).
The upstream NO_CIE1931 bugs are why testing only our input conversion is not enough.
"""
import re
import shutil
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
library = root / ".pio/libdeps/matrixportal_s3_dma_test/ESP32 HUB75 LED MATRIX PANEL DMA Display/src/ESP32-HUB75-MatrixPanel-I2S-DMA.cpp"
source = library.read_text(encoding="utf-8")
compensation = re.search(r"/\* LED Brightness Compensation \*/.*?(?=/\* This library is designed)", source, re.S)
assert compensation, "Pinned library compensation block changed; review harness"
start = source.index("void IRAM_ATTR MatrixPanel_I2S_DMA::updateMatrixDMABuffer(uint16_t")
opening = source.index("{", start)
depth = 1
end = opening + 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
method = source[start:end]
compiler = shutil.which("g++") or shutil.which("clang++")
if not compiler:
    raise SystemExit("Install g++ or clang++ and add it to PATH.")
out = root / "test/bin/dma_library.cpp"
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text((root / "test/dma_library_harness.h").read_text() + "\n" +
               compensation[0] + "\n" + method + "\n" +
               (root / "test/dma_library_main.inc").read_text(), encoding="utf-8")
binary = out.with_suffix(".exe")
subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic",
                "-I" + str(root / "include"), str(out), "-o", str(binary)], check=True)
subprocess.run([str(binary)], check=True)

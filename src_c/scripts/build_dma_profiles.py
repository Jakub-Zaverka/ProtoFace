"""Build all DMA depths without changing the checked-in experimental profile.

Each profile builds both the standalone exerciser and the full firmware.
Logs and temporary project configs are kept under .pio. The final build is the
default 8-bit candidate so subsequent deployment can use the normal config.
"""
import shutil
import subprocess
import os
from pathlib import Path

root = Path(__file__).resolve().parents[1]
pio = shutil.which("pio")
if not pio:
    raise SystemExit("PlatformIO is not on PATH")
config = (root / "platformio.ini").read_text(encoding="utf-8")
assert config.count("bits = 8") == 1, "Review the default DMA profile before running"
out = root / ".pio"
out.mkdir(exist_ok=True)
for bits in (2, 4, 6, 8):
    ini = out / f"dma-profile-{bits}.ini"
    # PlatformIO may clean ALL environments when its project config changes.
    # Isolate each experimental depth; use the normal config for the last one.
    profile = config.replace("bits = 8", f"bits = {bits}")
    profile = profile.replace("[platformio]", f"[platformio]\nbuild_dir = .pio/dma-build-{bits}")
    ini.write_text(profile, encoding="utf-8")
    if bits == 8:
        ini = root / "platformio.ini"
    log = out / f"dma-profile-{bits}.log"
    command = [pio, "run", "-d", str(root), "-c", str(ini),
               "-e", "matrixportal_s3_dma_test", "-e", "matrixportal_s3_dma"]
    print(f"Building DMA {bits} bits; log: {log}", flush=True)
    with log.open("w", encoding="utf-8") as output:
        environment = dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8")
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT, env=environment)
    if result.returncode:
        print(log.read_text(encoding="utf-8", errors="replace")[-12000:])
        raise SystemExit(result.returncode)
    print(f"DMA {bits} bits: standalone and full firmware passed", flush=True)

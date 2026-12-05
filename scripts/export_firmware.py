# PlatformIO post-build script: copies the firmware image into the web app and
# updates webapp/firmware/firmware.json (F-OTA-1). Deploying the webapp folder
# then also publishes the update.
import json
import re
import shutil
import zlib
from pathlib import Path

Import("env")  # noqa: F821 (provided by PlatformIO)

PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
TARGET_DIR = PROJECT_DIR / "webapp" / "firmware"


def firmware_version():
    config = (PROJECT_DIR / "include" / "config.h").read_text(encoding="utf-8")
    match = re.search(r'FIRMWARE_VERSION\[\]\s*=\s*"([^"]+)"', config)
    return match.group(1) if match else "0.0.0"


def export(source, target, env):
    image = Path(str(target[0]))
    chip = env.BoardConfig().get("build.mcu")  # e.g. esp32c6
    TARGET_DIR.mkdir(parents=True, exist_ok=True)
    file_name = f"firmware-{chip}.bin"
    shutil.copyfile(image, TARGET_DIR / file_name)

    data = image.read_bytes()
    manifest_path = TARGET_DIR / "firmware.json"
    manifest = json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    manifest[chip] = {
        "version": firmware_version(),
        "file": file_name,
        "size": len(data),
        "crc32": zlib.crc32(data) & 0xFFFFFFFF,
    }
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Exported {file_name} ({manifest[chip]['version']}) to webapp/firmware/")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", export)  # noqa: F821

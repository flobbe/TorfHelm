# PlatformIO post-build script: copies the firmware images into the web app and
# updates webapp/firmware/firmware.json. Deploying the webapp folder then also
# publishes the update.
#
# Per chip, firmware.json holds:
# - version, file, size, crc32: the app image for BLE-OTA (F-OTA-1)
# - usb: every image a full USB flash needs, with its flash offset (F-USB-11):
#   bootloader, partition table, boot_app0 (otadata) and the app image.
#   They are written one by one at their offsets and never as a merged image,
#   because a merged image would overwrite the NVS gap in between (F-USB-5).
import json
import re
import shutil
import zlib
from pathlib import Path

Import("env")  # noqa: F821 (provided by PlatformIO)

PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
TARGET_DIR = PROJECT_DIR / "webapp" / "firmware"
DEFAULT_APP_OFFSET = "0x10000"


def firmware_version():
    config = (PROJECT_DIR / "include" / "config.h").read_text(encoding="utf-8")
    match = re.search(r'FIRMWARE_VERSION\[\]\s*=\s*"([^"]+)"', config)
    return match.group(1) if match else "0.0.0"


def describe(path, file_name):
    data = path.read_bytes()
    return {"file": file_name, "size": len(data), "crc32": zlib.crc32(data) & 0xFFFFFFFF}


def copy_image(path, file_name):
    shutil.copyfile(path, TARGET_DIR / file_name)
    return describe(TARGET_DIR / file_name, file_name)


def export(source, target, env):
    image = Path(str(target[0]))
    chip = env.BoardConfig().get("build.mcu")  # e.g. esp32c6
    TARGET_DIR.mkdir(parents=True, exist_ok=True)

    app = copy_image(image, f"firmware-{chip}.bin")

    # Bootloader, partition table and boot_app0 as PlatformIO itself flashes them.
    usb = []
    for offset, path in env.get("FLASH_EXTRA_IMAGES", []):
        extra = Path(env.subst(path))
        if not extra.exists():
            print(f"Warning: {extra} is missing, USB flashing from the web app is not offered for {chip}")
            usb = None
            break
        usb.append({"offset": int(env.subst(offset), 16), **copy_image(extra, f"{extra.stem}-{chip}.bin")})
    if usb is not None:
        app_offset = env.subst("$ESP32_APP_OFFSET") or DEFAULT_APP_OFFSET
        usb.append({"offset": int(app_offset, 16), **app})
        usb.sort(key=lambda item: item["offset"])

    manifest_path = TARGET_DIR / "firmware.json"
    manifest = json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    manifest[chip] = {"version": firmware_version(), **app}
    if usb:
        manifest[chip]["usb"] = usb
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Exported firmware {manifest[chip]['version']} for {chip} to webapp/firmware/")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", export)  # noqa: F821

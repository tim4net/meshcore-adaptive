#!/usr/bin/env python3
"""Sanity-check a built ESP32 app image before release.

Checks: ESP image magic, size fits the heltec_v4 OTA slot
(0x640000 = 6.25 MB in default_16MB.csv), esp_app_desc present,
the expected FIRMWARE_VERSION string is embedded, and (with
--variant) the per-variant GitHub manifest name is embedded.
Note the Arduino app_desc version field carries the ESP-IDF
version, not the firmware version, so it is not compared.
This proves the image is well-formed and versioned; it does NOT
prove it boots -- that is the on-device canary step.
"""
import argparse
import struct
import sys

SLOT_SIZE = 0x640000
APP_DESC_MAGIC = 0xABCD5432


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bin")
    ap.add_argument("--version", required=True)
    ap.add_argument("--variant", default="")
    args = ap.parse_args()

    data = open(args.bin, "rb").read()
    errors = []
    if len(data) < 0x100:
        errors.append("image too small: %d bytes" % len(data))
    if data and data[0] != 0xE9:
        errors.append("bad ESP image magic: 0x%02x" % data[0])
    if len(data) > SLOT_SIZE:
        errors.append("image %d bytes exceeds OTA slot %d" % (len(data), SLOT_SIZE))

    # esp_app_desc_t sits at offset 0x20 in the first segment:
    # magic(4) secure_version(4) reserv1(8) version[32] project[32] ...
    desc_version = None
    if len(data) >= 0x20 + 48:
        magic = struct.unpack_from("<I", data, 0x20)[0]
        if magic == APP_DESC_MAGIC:
            raw = data[0x20 + 16:0x20 + 48]
            desc_version = raw.split(b"\x00")[0].decode("ascii", "replace")
    if desc_version is None:
        errors.append("esp_app_desc not found at 0x20")
    if args.version.encode() not in data:
        errors.append("firmware version %r not embedded in image" % args.version)
    if args.variant:
        # URL is assembled at runtime: prefix + variant + suffix
        if args.variant.encode() not in data or b"releases/latest/download/manifest-" not in data:
            errors.append("default GitHub manifest URL parts for %r not embedded" % args.variant)

    if errors:
        for e in errors:
            print("FAIL %s: %s" % (args.bin, e), file=sys.stderr)
        return 1
    print("OK %s size=%d version=%s idf=%s slot=%d" % (args.bin, len(data), args.version, desc_version, SLOT_SIZE))
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Build, sign, and publish a meshcore-adaptive GitHub release.

Nodes pull https://github.com/tim4net/meshcore-adaptive/releases/latest/
download/manifest-<variant>.txt, so a full (non-prerelease) release is
immediately visible to every provisioned node with auto-check on.
Staged rollout: publish --prerelease first (latest/download ignores
prereleases), point a canary node at the prerelease manifest with
`set update.url <prerelease manifest url>`, prove boot/identity/
rollback on hardware, then publish the full release. Full releases
therefore require --canary-note describing that proof.

Assets per variant (heltec_v4_ble / heltec_v4_wifi / heltec_v4_usb):
  firmware-<variant>.bin, manifest-<variant>.txt (Ed25519-signed)

The signing private key never lives in the repo; pass --key.
"""
import argparse
import hashlib
import os
import subprocess
import sys

from cryptography.hazmat.primitives import serialization

REPO = "tim4net/meshcore-adaptive"
VARIANTS = {
    "heltec_v4_ble": "heltec_v4_companion_radio_ble",
    "heltec_v4_wifi": "heltec_v4_companion_radio_wifi",
    "heltec_v4_usb": "heltec_v4_companion_radio_usb",
}
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(cmd, **kw):
    print("+", " ".join(cmd))
    return subprocess.run(cmd, check=True, **kw)


def firmware_version():
    with open(os.path.join(ROOT, "examples/companion_radio/MyMesh.h")) as f:
        for line in f:
            if line.startswith('#define FIRMWARE_VERSION'):
                return line.split('"')[1]
    raise SystemExit("FIRMWARE_VERSION not found")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", required=True, help="e.g. v1.19.0-adaptive.4")
    ap.add_argument("--key", required=True, help="Ed25519 signing key PEM")
    ap.add_argument("--pio", default="pio")
    ap.add_argument("--prerelease", action="store_true")
    ap.add_argument("--canary-note", default="",
                    help="required for full release: on-device canary proof")
    ap.add_argument("--notes", default="")
    ap.add_argument("--skip-build", action="store_true")
    ap.add_argument("--dry-run", action="store_true",
                    help="build/sign/stage assets, do not publish")
    args = ap.parse_args()

    if firmware_version() != args.version:
        raise SystemExit("MyMesh.h FIRMWARE_VERSION %s != --version %s"
                         % (firmware_version(), args.version))
    if not args.prerelease and not args.dry_run and not args.canary_note:
        raise SystemExit("full release requires --canary-note (on-device "
                         "canary proof) or use --prerelease first")

    with open(args.key, "rb") as f:
        key = serialization.load_pem_private_key(f.read(), password=None)
    pubkey = key.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()
    print("update pubkey:", pubkey)

    if not args.skip_build:
        for env in VARIANTS.values():
            run([args.pio, "run", "-e", env], cwd=ROOT)

    stage = os.path.join(ROOT, ".pio", "release", args.version)
    os.makedirs(stage, exist_ok=True)
    assets = []
    for variant, env in VARIANTS.items():
        src = os.path.join(ROOT, ".pio/build", env, "firmware.bin")
        run([sys.executable, os.path.join(ROOT, "tools/check_firmware_image.py"),
             src, "--version", args.version, "--variant", variant])
        data = open(src, "rb").read()
        bin_name = "firmware-%s.bin" % variant
        url = ("https://github.com/%s/releases/download/%s/%s"
               % (REPO, args.version, bin_name))
        digest = hashlib.sha256(data).hexdigest()
        payload = ("meshcore-adaptive-update-v1\n%s\n%d\n%s\n%s\n"
                   % (args.version, len(data), digest, url)).encode()
        manifest = ("version=%s\nsize=%d\nsha256=%s\nurl=%s\nsig=%s\n"
                    % (args.version, len(data), digest, url,
                       key.sign(payload).hex()))
        with open(os.path.join(stage, bin_name), "wb") as f:
            f.write(data)
        man_name = "manifest-%s.txt" % variant
        with open(os.path.join(stage, man_name), "w") as f:
            f.write(manifest)
        assets += [os.path.join(stage, bin_name), os.path.join(stage, man_name)]
        print("%s size=%d sha256=%s" % (bin_name, len(data), digest))

    if args.dry_run:
        print("dry-run: staged in", stage)
        return 0

    notes = args.notes or ("Signed firmware update release %s. Nodes with "
                           "auto-check pull manifest-<variant>.txt from "
                           "releases/latest/download." % args.version)
    if args.canary_note:
        notes += "\n\nCanary: " + args.canary_note
    cmd = ["gh", "release", "create", args.version, "--repo", REPO,
           "--title", args.version, "--notes", notes]
    if args.prerelease:
        cmd.append("--prerelease")
    cmd += assets
    run(cmd)
    print("published", args.version, "prerelease" if args.prerelease else "full")
    return 0


if __name__ == "__main__":
    sys.exit(main())

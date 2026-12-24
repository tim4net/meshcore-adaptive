#!/usr/bin/env python3
"""Sign a meshcore-adaptive firmware image and emit an update manifest.

The private key never lives in the repo. Generate once, keep it offline /
chmod 600, and provision only the public key to nodes:
    firmware_update_sign.py genkey --key ~/.meshcore-update-key.pem
    # prints pubkey hex -> on each node: set update.pubkey <hex>

Sign a release:
    firmware_update_sign.py sign --key ~/.meshcore-update-key.pem \
        --bin firmware.bin --version v1.19.0-adaptive.3 \
        --url http://192.168.1.10:8000/firmware.bin --out manifest.txt

Serve manifest.txt + firmware.bin from any LAN HTTP server, then on a docked
node (app command line / USB CLI):
    set update.url http://192.168.1.10:8000/manifest.txt
    update check
    update apply
"""
import argparse
import hashlib
import os
import sys

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey


def load_key(path):
    with open(path, "rb") as f:
        return serialization.load_pem_private_key(f.read(), password=None)


def pubkey_hex(key):
    return key.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("genkey")
    g.add_argument("--key", required=True)
    s = sub.add_parser("sign")
    s.add_argument("--key", required=True)
    s.add_argument("--bin", required=True)
    s.add_argument("--version", required=True)
    s.add_argument("--url", required=True)
    s.add_argument("--out", required=True)
    args = ap.parse_args()

    if args.cmd == "genkey":
        if os.path.exists(args.key):
            print("refusing to overwrite existing key", file=sys.stderr)
            return 1
        key = Ed25519PrivateKey.generate()
        pem = key.private_bytes(
            serialization.Encoding.PEM,
            serialization.PrivateFormat.PKCS8,
            serialization.NoEncryption())
        fd = os.open(args.key, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(pem)
        print("pubkey:", pubkey_hex(key))
        return 0

    key = load_key(args.key)
    data = open(args.bin, "rb").read()
    digest = hashlib.sha256(data).hexdigest()
    payload = ("meshcore-adaptive-update-v1\n%s\n%d\n%s\n%s\n"
               % (args.version, len(data), digest, args.url)).encode()
    sig = key.sign(payload).hex()
    manifest = ("version=%s\nsize=%d\nsha256=%s\nurl=%s\nsig=%s\n"
                % (args.version, len(data), digest, args.url, sig))
    with open(args.out, "w") as f:
        f.write(manifest)
    print(manifest)
    print("pubkey:", pubkey_hex(key))
    return 0


if __name__ == "__main__":
    sys.exit(main())

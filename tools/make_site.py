#!/usr/bin/env python3
"""Copies the release files from dist/ into site/files/ and writes site/files/manifest.json
(sizes + SHA-256) for the web flasher. Used by the Pages workflow and for local previews.
SPDX-License-Identifier: MIT
"""
import hashlib
import json
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIST = os.path.join(ROOT, "dist")
OUT = os.path.join(ROOT, "site", "files")
import re

FW_VERSION = re.search(r'WRF_FW_VERSION\s+"([0-9.]+)"',
                       open(os.path.join(ROOT, "src", "firmware", "config.h"), encoding="utf-8").read()).group(1)
FW_PREFIX = "wrf_bw16-%s-" % FW_VERSION
FW_PARTS = ["imgtool_flashloader_amebad.bin", "km0_boot_all.bin", "km4_boot_all.bin", "km0_km4_image2.bin"]


def entry(src, name):
    data = open(src, "rb").read()
    shutil.copyfile(src, os.path.join(OUT, name))
    return {"file": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def main():
    os.makedirs(OUT, exist_ok=True)
    fw = {}
    for part in FW_PARTS:
        src = os.path.join(DIST, "firmware", FW_PREFIX + part)
        if not os.path.exists(src):
            sys.exit("missing " + src)
        fw[part] = entry(src, FW_PREFIX + part)
    faps = sorted(f for f in os.listdir(DIST) if f.endswith(".fap"))
    if not faps:
        sys.exit("no .fap in dist/")
    fap_list = [dict(entry(os.path.join(DIST, f), f), api=f.rsplit("-api", 1)[-1][:-4]) for f in faps]
    shutil.copyfile(os.path.join(DIST, "firmware", "SHA256SUMS.txt"), os.path.join(OUT, "firmware-SHA256SUMS.txt"))
    manifest = {"firmware": {"version": FW_VERSION, "board": "BW16 / RTL8720DN", "files": fw}, "fap": fap_list}
    with open(os.path.join(OUT, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    print("site/files: %d firmware files, %d FAP" % (len(fw), len(fap_list)))


if __name__ == "__main__":
    main()

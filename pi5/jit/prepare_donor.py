#!/usr/bin/env python3
"""Recreate exact local Emu68 + AGA 1.119 JIT donor without network or touching originals."""
from pathlib import Path
import argparse
import hashlib
import os
import subprocess
import sys
import zipfile

PIN = "0ba3a899341dee958332a4182911861420b03bff"
ZIP_SHA = "3115b2458e83722595e523ae00931c731a3a0640f4d8774e01c66f3ae64d8e02"
PATCH_SHA = "6ca18ac227bd2ad442ab07b32705759e9402025103b5d334ec90e29e17efff5a"
ROOT = Path(__file__).resolve().parents[2]
DONORS = ROOT / ".donors"
ARCHIVE = Path("/home/fff2025/Downloads/AGA-Pistorm_universal_v1.119.7z")
EMU68 = Path("/home/fff2025/Documents/Amiga/Emu68")
DEST = DONORS / "emu68-aga119"
ZIP = DONORS / "AGA-PISTORM-1.119-src.zip"
PATCH = DONORS / "aga119-emu68.patch"

def run(*args):
    print("+", " ".join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), check=True)

def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1048576), b""):
            h.update(b)
    return h.hexdigest()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--emu68", type=Path, default=EMU68,
                        help="EXISTING local Emu68 Git repository; never edited")
    parser.add_argument("--archive", type=Path, default=ARCHIVE,
                        help="EXISTING local AGA-PiStorm 1.119 archive")
    args = parser.parse_args()
    source = args.emu68.resolve()
    package = args.archive.resolve()
    if not (source / ".git").exists():
        sys.exit("ERROR: local Emu68 Git checkout missing")
    if not package.is_file():
        sys.exit("ERROR: 1.119 archive missing; no network fallback")
    if not DONORS.is_dir():
        sys.exit("ERROR: .donors folder must exist inside Pi5 fork")
    if not ZIP.exists():
        run("7z", "e", "-y", "-o" + str(DONORS), package,
            "Source/AGA-PISTORM-1.119-src.zip")
    if sha(ZIP) != ZIP_SHA:
        sys.exit("ERROR: AGA 1.119 source ZIP hash mismatch")
    with zipfile.ZipFile(ZIP) as zf:
        patch = zf.read("AGA-PISTORM/arm/emu68-aga.patch")
    if hashlib.sha256(patch).hexdigest() != PATCH_SHA:
        sys.exit("ERROR: AGA Emu68 patch hash mismatch")
    if PATCH.exists():
        if PATCH.read_bytes() != patch:
            sys.exit("ERROR: existing local patch is different")
    else:
        PATCH.write_bytes(patch)
    resolved_head = subprocess.check_output(
        ["git", "-C", str(source), "cat-file", "-t", PIN], text=True
    ).strip()
    if resolved_head != "commit":
        sys.exit("ERROR: required Emu68 commit absent locally")
    if not DEST.exists():
        run("git", "clone", "--no-hardlinks", "--no-checkout", source, DEST)
        run("git", "-C", DEST, "checkout", "--detach", PIN)
        run("git", "-C", DEST, "apply", "--check", PATCH)
        run("git", "-C", DEST, "apply", PATCH)
    head = subprocess.check_output(["git", "-C", str(DEST), "rev-parse", "HEAD"],
                                   text=True).strip()
    if head != PIN:
        sys.exit("ERROR: Emu68 donor commit is not pinned")
    # A reverse check ensures every patch hunk is actually present.
    run("git", "-C", DEST, "apply", "--reverse", "--check", PATCH)
    print("PASS: Emu68 pinned at", PIN[:8], "with AGA 1.119 patch")
    print("Local-only donor:", DEST)

if __name__ == "__main__":
    main()

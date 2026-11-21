#!/usr/bin/env python3
"""Safely select FRF Emu68 Pi5 v0.41 only on the correct >=100GiB SD card.

Default --check is completely read-only. --install requires an explicit flag.
Source v41 image is already compiled on Studio-Main. Preserves v0.40 rollback.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

UUID="54C5-87DF"
PARENT_MIN_BYTES=100*1024**3
IMG=Path(__file__).resolve().parent/"build41/frf-pi5-emu68-sysinfo-v41.img"
IMAGE_SHA256="bd046d5cf1cc9da83ed023723b97523b1220d6483580e0f1ec10cb3fab5b58fb"
BUNDLE="PRIVATE_FRF_PI5_EMU68_AGA119_IKPLUS_MEDIA.bin"
OLD="frf-pi5-emu68-ikplus-v40.img"
NEW="frf-pi5-emu68-ikplus-v41.img"

def run(*args):
    return subprocess.check_output(list(args),text=True).strip()

def read_num(path):
    return int(Path(path).read_text().strip())

def sha(path):
    hash_obj=hashlib.sha256()
    with open(path,"rb") as f:
        for part in iter(lambda:f.read(1048576),b""):
            hash_obj.update(part)
    return hash_obj.hexdigest()

def checked_device():
    byuuid=Path("/dev/disk/by-uuid")/UUID
    if not byuuid.exists():
        raise RuntimeError("Pi5 boot UUID is not present; no card writes attempted")
    partition=byuuid.resolve()
    pkname=run("lsblk","-nro","PKNAME",str(partition))
    if not pkname or "/" in pkname or "\n" in pkname:
        raise RuntimeError("Could not identify parent disk")
    disk=Path("/dev")/pkname
    sysroot=Path("/sys/class/block")/pkname
    disk_bytes=read_num(sysroot/"size")*512
    if disk_bytes < PARENT_MIN_BYTES:
        raise RuntimeError(
            f"REJECTED: {disk} reports only {disk_bytes/1024**3:.2f}GiB; "
            "expected >=100GiB. A cloned boot UUID alone is not sufficient."
        )
    children=[]
    for child in Path("/sys/class/block").iterdir():
        part=child/"partition"
        if child.name.startswith(pkname) and part.is_file():
            start=read_num(child/"start")
            sectors=read_num(child/"size")
            children.append((child.name,start+sectors))
    if not children:
        raise RuntimeError("No readable partition metadata")
    end_sector=max(end for _,end in children)
    if end_sector*512 > disk_bytes:
        raise RuntimeError("REJECTED: partition table extends beyond physical device")
    if run("blkid","-s","TYPE","-o","value",str(partition))!="vfat":
        raise RuntimeError("Expected vfat boot partition")
    print(f"Physical disk validated: {disk}, {disk_bytes/1024**3:.2f}GiB")
    print("Partitions:",children)
    print("Boot:",str(partition),"UUID:",UUID)
    return partition

def mountpoint_of(partition):
    try:
        out=run("findmnt","-rn","-o","TARGET","--source",str(partition))
        return Path(out)
    except subprocess.CalledProcessError:
        return None

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--check",action="store_true")
    ap.add_argument("--install",action="store_true")
    a=ap.parse_args()
    if a.check and a.install:
        ap.error("Choose --check or --install")
    if not IMG.is_file() or sha(IMG)!=IMAGE_SHA256:
        raise RuntimeError("Refusing: compiled v41 image hash differs")
    print("v41 SHA256:",IMAGE_SHA256)
    partition=checked_device()
    mount=mountpoint_of(partition)
    if not a.install:
        print("PASS: correct physical SD capacity and partition table")
        if mount is None:
            print("Boot volume is unmounted; --install will mount it")
        else:
            print("Boot volume mounted:",mount)
        print("READ ONLY --check: no changes made")
        return
    if mount is None:
        subprocess.run(["udisksctl","mount","-b",str(partition)],check=True)
        mount=mountpoint_of(partition)
    if mount is None or not mount.is_dir():
        raise RuntimeError("Failed to mount boot partition")
    if run("findmnt","-rn","-o","SOURCE","--target",str(mount))!=str(partition):
        raise RuntimeError("Mount source changed; refusing")
    oldconf=(mount/"config.txt").read_text()
    line=f"kernel={OLD}"
    if oldconf.count(line)!=1:
        raise RuntimeError("Unexpected active kernel; refusing automatic config edit")
    assert "kernel_address=0x80000" in oldconf
    assert f"initramfs {BUNDLE} 0x01000000" in oldconf
    if not (mount/OLD).is_file():
        raise RuntimeError("Missing v40 rollback kernel")
    if (mount/BUNDLE).stat().st_size!=1953792:
        raise RuntimeError("Private media not found at expected size")
    free=shutil.disk_usage(mount).free
    if free < IMG.stat().st_size + 6*1024**2:
        raise RuntimeError("Not enough free FAT32 capacity")
    dst=mount/NEW
    tmp=mount/(NEW+".new")
    if tmp.exists():
        raise RuntimeError("Leftover .new file; refusing to overwrite")
    try:
        with IMG.open("rb") as src, tmp.open("xb") as out:
            shutil.copyfileobj(src,out,1024**2)
            out.flush()
            os.fsync(out.fileno())
        if sha(tmp)!=IMAGE_SHA256:
            raise RuntimeError("Copied SD image checksum mismatch")
        os.replace(tmp,dst)
        rollback=mount/"config-v40-rollback.txt"
        if rollback.exists() and rollback.read_text()!=oldconf:
            raise RuntimeError("Existing rollback does not match current config")
        rollback.write_text(oldconf)
        cfgtemp=mount/"config.txt.v41-new"
        cfgtemp.write_text(oldconf.replace(line,f"kernel={NEW}"))
        os.replace(cfgtemp,mount/"config.txt")
        (mount/"ACTIVE_VERSION.txt").write_text(
            "FRF Pi5 Emu68AGA v0.41: IC IALLU after JIT publication A/B experiment\n"
            "Physical Kickstart boot not yet verified. v0.40 rollback preserved.\n"
            "Private Kickstart/ADF bundle unchanged.\n"
        )
        os.sync()
        if sha(dst)!=IMAGE_SHA256:raise RuntimeError("Post-sync image hash mismatch")
        if f"kernel={NEW}" not in (mount/"config.txt").read_text():
            raise RuntimeError("Post-sync config mismatch")
        print("INSTALLED: v0.41 copied, active, hash verified, private ROM/ADF preserved")
    finally:
        if tmp.exists():
            tmp.unlink()
    try:
        subprocess.run(["udisksctl","unmount","-b",str(partition)],check=True)
        print("UNMOUNTED: safe to remove card")
    except subprocess.CalledProcessError:
        print("WARNING: card is still mounted. Another terminal may have its CWD there.")
        print("Close that terminal or cd ~, then run:",
              "udisksctl unmount -b",str(partition))
        raise

if __name__=="__main__":
    try:
        main()
    except Exception as err:
        print("STOPPED SAFELY:",err,file=sys.stderr)
        sys.exit(1)

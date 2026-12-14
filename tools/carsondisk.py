#!/usr/bin/env python3
"""CarsonDisk: create and quick-format FAT32 virtual-disk image files.

This tool intentionally accepts regular image files only. It never opens raw
block devices or physical-drive paths.
"""
from __future__ import annotations

import argparse
import math
import os
import stat
import struct
import sys
from pathlib import Path

SECTOR_SIZE = 512
RESERVED_SECTORS = 32
FAT_COUNT = 2
MIN_FAT32_CLUSTERS = 65525
MIN_IMAGE_MIB = 40


class CarsonDiskError(Exception):
    """A safe, user-facing disk-image operation error."""


def _image_file(path: Path, *, writable: bool = False):
    if path.is_symlink():
        raise CarsonDiskError("Refusing symbolic links; use a direct image-file path.")
    try:
        info = path.stat()
    except OSError as exc:
        raise CarsonDiskError(f"Cannot access image: {exc}") from exc
    if not stat.S_ISREG(info.st_mode):
        raise CarsonDiskError("Only regular virtual-disk image files are supported; raw devices are refused.")
    if info.st_size == 0 or info.st_size % SECTOR_SIZE:
        raise CarsonDiskError("Image size must be non-zero and a multiple of 512 bytes.")
    if info.st_size // SECTOR_SIZE > 0xFFFFFFFF:
        raise CarsonDiskError("Image is too large for this FAT32 formatter.")
    try:
        return path.open("r+b" if writable else "rb")
    except OSError as exc:
        raise CarsonDiskError(f"Cannot open image: {exc}") from exc


def _layout(total_sectors: int) -> tuple[int, int]:
    fat_sectors = 1
    for _ in range(32):
        data_sectors = total_sectors - RESERVED_SECTORS - FAT_COUNT * fat_sectors
        clusters = data_sectors
        needed = math.ceil(((clusters + 2) * 4) / SECTOR_SIZE)
        if needed == fat_sectors:
            break
        fat_sectors = needed
    data_sectors = total_sectors - RESERVED_SECTORS - FAT_COUNT * fat_sectors
    clusters = data_sectors
    if clusters < MIN_FAT32_CLUSTERS:
        minimum = math.ceil(
            (MIN_FAT32_CLUSTERS + RESERVED_SECTORS + 2 * 520) * SECTOR_SIZE
            / (1024 * 1024)
        )
        raise CarsonDiskError(
            f"FAT32 needs at least {MIN_FAT32_CLUSTERS:,} clusters. "
            f"Use an image of at least about {minimum} MiB."
        )
    if fat_sectors > 0xFFFFFFFF or clusters > 0x0FFFFFF5:
        raise CarsonDiskError("Image geometry is outside the supported FAT32 range.")
    return fat_sectors, clusters


def _boot_sector(total_sectors: int, fat_sectors: int) -> bytes:
    b = bytearray(SECTOR_SIZE)
    b[0:3] = b"\xEB\x58\x90"
    b[3:11] = b"CARSONOS"
    struct.pack_into("<H", b, 11, SECTOR_SIZE)
    b[13] = 1
    struct.pack_into("<H", b, 14, RESERVED_SECTORS)
    b[16] = FAT_COUNT
    struct.pack_into("<H", b, 17, 0)
    struct.pack_into("<H", b, 19, 0)
    b[21] = 0xF8
    struct.pack_into("<H", b, 22, 0)
    struct.pack_into("<H", b, 24, 63)
    struct.pack_into("<H", b, 26, 255)
    struct.pack_into("<I", b, 28, 0)
    struct.pack_into("<I", b, 32, total_sectors)
    struct.pack_into("<I", b, 36, fat_sectors)
    struct.pack_into("<H", b, 40, 0)
    struct.pack_into("<H", b, 42, 0)
    struct.pack_into("<I", b, 44, 2)
    struct.pack_into("<H", b, 48, 1)
    struct.pack_into("<H", b, 50, 6)
    b[64] = 0x80
    b[66] = 0x29
    struct.pack_into("<I", b, 67, 0x43415253)
    b[71:82] = b"CARSONOS   "
    b[82:90] = b"FAT32   "
    b[510:512] = b"\x55\xAA"
    return bytes(b)


def _fsinfo(free_clusters: int) -> bytes:
    b = bytearray(SECTOR_SIZE)
    struct.pack_into("<I", b, 0, 0x41615252)
    struct.pack_into("<I", b, 484, 0x61417272)
    struct.pack_into("<I", b, 488, free_clusters)
    struct.pack_into("<I", b, 492, 3)
    struct.pack_into("<I", b, 508, 0xAA550000)
    return bytes(b)


def format_image(path: Path, *, confirmed: bool = False) -> dict[str, int]:
    """Quick-format an entire image as a superfloppy-style FAT32 volume."""
    if not confirmed:
        raise CarsonDiskError("Formatting requires an explicit confirmation.")
    with _image_file(path, writable=True) as image:
        total_sectors = os.fstat(image.fileno()).st_size // SECTOR_SIZE
        fat_sectors, clusters = _layout(total_sectors)
        boot = _boot_sector(total_sectors, fat_sectors)
        fsinfo = _fsinfo(clusters - 1)
        zero = bytes(SECTOR_SIZE)

        # Clear filesystem metadata only. Existing file-data sectors are not
        # securely erased; this is a quick format, not a data-sanitization tool.
        for sector in range(RESERVED_SECTORS):
            image.seek(sector * SECTOR_SIZE)
            image.write(zero)
        image.seek(0)
        image.write(boot)
        image.seek(SECTOR_SIZE)
        image.write(fsinfo)
        image.seek(6 * SECTOR_SIZE)
        image.write(boot)
        image.seek(7 * SECTOR_SIZE)
        image.write(fsinfo)

        fat_start = RESERVED_SECTORS
        first_fat_sector = bytearray(SECTOR_SIZE)
        struct.pack_into("<I", first_fat_sector, 0, 0x0FFFFFF8)
        struct.pack_into("<I", first_fat_sector, 4, 0x0FFFFFFF)
        struct.pack_into("<I", first_fat_sector, 8, 0x0FFFFFFF)
        for copy in range(FAT_COUNT):
            start = fat_start + copy * fat_sectors
            image.seek(start * SECTOR_SIZE)
            image.write(first_fat_sector)
            remaining = fat_sectors - 1
            while remaining:
                count = min(remaining, 128)
                image.write(zero * count)
                remaining -= count

        root_sector = RESERVED_SECTORS + FAT_COUNT * fat_sectors
        image.seek(root_sector * SECTOR_SIZE)
        image.write(zero)
        image.flush()
        os.fsync(image.fileno())

    return {
        "sectors": total_sectors,
        "fat_sectors": fat_sectors,
        "clusters": clusters,
        "root_sector": root_sector,
    }


def create_image(path: Path, size_mib: int) -> dict[str, int]:
    if size_mib < MIN_IMAGE_MIB:
        raise CarsonDiskError(f"New FAT32 images must be at least {MIN_IMAGE_MIB} MiB.")
    if path.exists() or path.is_symlink():
        raise CarsonDiskError("Output already exists; CarsonDisk never overwrites during create.")
    if size_mib * 1024 * 1024 // SECTOR_SIZE > 0xFFFFFFFF:
        raise CarsonDiskError("Requested image is too large.")
    created = False
    try:
        with path.open("xb") as image:
            created = True
            image.truncate(size_mib * 1024 * 1024)
        return format_image(path, confirmed=True)
    except Exception:
        # Never unlink a path unless this invocation successfully created it.
        if created:
            try:
                path.unlink()
            except OSError:
                pass
        raise


def show_info(path: Path) -> None:
    with _image_file(path) as image:
        image.seek(0)
        boot = image.read(SECTOR_SIZE)
    if boot[510:512] != b"\x55\xAA":
        print("No recognized FAT boot-sector signature.")
        return
    bytes_per_sector = struct.unpack_from("<H", boot, 11)[0]
    sectors_per_cluster = boot[13]
    reserved = struct.unpack_from("<H", boot, 14)[0]
    fats = boot[16]
    fat_size = struct.unpack_from("<I", boot, 36)[0]
    total = struct.unpack_from("<I", boot, 32)[0]
    if bytes_per_sector != SECTOR_SIZE or not fat_size or not total:
        print("Boot-sector signature found, but no supported FAT32 layout was detected.")
        return
    print("CarsonDisk image information")
    print(f"  Image: {path}")
    print(f"  Size: {path.stat().st_size / (1024 * 1024):.1f} MiB")
    print(f"  Filesystem: FAT32-compatible boot sector")
    print(f"  Sectors: {total:,}")
    print(f"  Sectors per cluster: {sectors_per_cluster}")
    print(f"  Reserved sectors: {reserved}")
    print(f"  FAT copies: {fats}")
    print(f"  Sectors per FAT: {fat_size:,}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Create, inspect, and quick-format FAT32 virtual-disk image files."
    )
    sub = parser.add_subparsers(dest="command", required=True)
    create = sub.add_parser("create", help="create a new FAT32 image file")
    create.add_argument("--image", required=True, type=Path)
    create.add_argument("--size-mib", required=True, type=int)
    info = sub.add_parser("info", help="inspect an image's boot sector")
    info.add_argument("--image", required=True, type=Path)
    fmt = sub.add_parser("format", help="quick-format an existing image as FAT32")
    fmt.add_argument("--image", required=True, type=Path)
    args = parser.parse_args(argv)

    try:
        if args.command == "create":
            result = create_image(args.image, args.size_mib)
        elif args.command == "info":
            show_info(args.image)
            return 0
        else:
            if args.image.is_symlink():
                raise CarsonDiskError("Refusing symbolic links.")
            if not args.image.exists() or not stat.S_ISREG(args.image.stat().st_mode):
                raise CarsonDiskError("Only an existing regular virtual-disk image file can be formatted.")
            print(f"WARNING: this replaces the filesystem metadata in: {args.image}")
            print("Only the image file is targeted. Raw disks and physical-drive paths are refused.")
            print("This is a quick format; old file data is not securely erased.")
            expected = f"FORMAT {args.image.name}"
            if input(f'Type "{expected}" to continue: ') != expected:
                print("Cancelled; no changes made.")
                return 1
            result = format_image(args.image, confirmed=True)
        print("CarsonDisk: FAT32 image ready")
        print(f"  Sectors: {result['sectors']:,}")
        print(f"  FAT size: {result['fat_sectors']:,} sectors per copy")
        print(f"  Data clusters: {result['clusters']:,}")
        print(f"  Root directory sector: {result['root_sector']:,}")
        return 0
    except (CarsonDiskError, OSError) as exc:
        print(f"CarsonDisk: error: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Read-only host check of the staged PicoMEM protected-mode scratch test."""
import argparse
import struct
import zipfile
from pathlib import Path

SECTOR = 512
NAME = b"PMCHECK DAT"
LENGTH = 4097


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def word(data, offset):
    return struct.unpack_from("<H", data, offset)[0]


def check(reference, boot, scratch):
    with zipfile.ZipFile(reference) as archive:
        selected = "PMSEL1.IMG" in archive.namelist()
        boot_member, data_member = (("PMSEL1.IMG", "PMSELD.IMG") if selected
                                    else ("PMRW1.IMG", "PMRWD.IMG"))
        with archive.open(boot_member) as original, boot.open("rb") as returned:
            while chunk := original.read(65536):
                require(returned.read(len(chunk)) == chunk, "boot disk changed")
            require(not returned.read(1), "boot disk grew")
        original = archive.read(data_member)

    data = scratch.read_bytes()
    require(len(data) == len(original) == 8064 * SECTOR, "wrong scratch image size")
    # Both disposable fixtures use two reserved sectors, two 31-sector
    # FATs and 128 root entries; their partition starts and identities differ.
    start = 32 if selected else 63
    require(struct.unpack_from("<I", original, 454)[0] == start,
            "wrong reference partition start")
    if selected:
        require(struct.unpack_from("<I", original, start * SECTOR + 39)[0] == 0x41A53917,
                "wrong reference selected volume")
    else:
        require(original.startswith(b"PicoMEM disposable data disk v01\x00"),
                "wrong reference scratch disk")
    fat1, fat2, root, payload = (lba * SECTOR for lba in
                                 (start + 2, start + 33, start + 64, start + 72))
    require(data[:fat1] == original[:fat1], "scratch MBR or reserved sectors changed")
    fat = data[fat1:fat2]
    require(fat == data[fat2:root], "scratch FAT copies differ")

    entries = [i for i in range(root, payload, 32) if data[i:i + 11] == NAME]
    require(len(entries) == 1, "expected one PMCHECK.DAT directory entry")
    entry = entries[0]
    require(original[entry] in (0, 0xE5), "test file replaced an existing root entry")
    require(data[root:entry] == original[root:entry] and
            data[entry + 32:payload] == original[entry + 32:payload],
            "unrelated scratch root entries changed")
    require(not data[entry + 11] & 0x18 and
            struct.unpack_from("<I", data, entry + 28)[0] == LENGTH,
            "test file attributes or size incorrect")

    expected_fat = bytearray(original[fat1:fat2])
    cluster = word(data, entry + 26)
    chunks = []
    offsets = []
    cluster_size = SECTOR
    remaining = LENGTH
    while remaining:
        require(2 <= cluster <= 0xFFEF and 2 * cluster + 2 <= len(fat),
                "invalid cluster in test file")
        offset = payload + (cluster - 2) * cluster_size
        require(offset + cluster_size <= len(data) and not word(expected_fat, cluster * 2),
                "test chain overlaps original allocation, loops, or leaves the image")
        chunks.append(data[offset:offset + min(remaining, cluster_size)])
        offsets.append(offset)
        next_cluster = word(fat, cluster * 2)
        struct.pack_into("<H", expected_fat, cluster * 2, next_cluster)
        remaining -= min(remaining, cluster_size)
        cluster = next_cluster
    require(cluster >= 0xFFF8, "test chain has no end marker")
    require(fat == expected_fat, "unrelated scratch FAT entries changed")
    require(b"".join(chunks) == bytes((i * 37 + (i >> 3) + 0x51) & 255
                                      for i in range(LENGTH)), "test payload differs")
    start = payload
    for offset in sorted(offsets):
        require(data[start:offset] == original[start:offset],
                "scratch data outside the test file clusters changed")
        start = offset + cluster_size
    require(data[start:] == original[start:], "scratch data after the test clusters changed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("staged_zip", "returned_boot", "returned_scratch"):
        p.add_argument(key, type=Path)
    a = p.parse_args()
    try:
        check(a.staged_zip, a.returned_boot, a.returned_scratch)
    except (ValueError, OSError, KeyError, zipfile.BadZipFile) as exc:
        p.exit(1, f"PMRW OFFLINE FAIL: {exc}\n")
    print("PMRW OFFLINE PASS: all boot bytes unchanged; both FATs agree; "
          "4,097 payload bytes exact; no unrelated scratch changes")

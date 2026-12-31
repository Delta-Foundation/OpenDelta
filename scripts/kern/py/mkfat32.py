#!/usr/bin/env python3

import os
import struct
import sys

SECTOR = 512
PART_START = 2048
SECTORS_PER_CLUSTER = 1
RESERVED_SECTORS = 32
FAT_COUNT = 2

CLUSTER_BYTES = SECTORS_PER_CLUSTER * SECTOR
ROOT_CLUSTER = 2

README_DATA = (
    b"|==================================================================|\n"
    b"|                      OpenDelta FAT32 volume.                     |\n"
    b"|==================================================================|\n"
    b"| Usage for ls/dir:                                                |\n"
    b"|     ls <path> or dir <path>                                      |\n"
    b"|     LS <path> or DIR <path>                                      |\n"
    b"| NO FLAGS                                                         |\n"
    b"|------------------------------------------------------------------|\n"
    b"| Usage for pwd:                                                   |\n"
    b"|     pwd or PWD                                                   |\n"
    b"| NO ARGUMENTS AND NO FLAGS                                        |\n"
    b"|------------------------------------------------------------------|\n"
    b"| Usage for cat/type:                                              |\n"
    b"|     cat <file name> or type <file name>                          |\n"
    b"|     CAT <file name> or TYPE <file name>                          |\n"
    b"| NO FLAGS                                                         |\n"
    b"|------------------------------------------------------------------|\n"
    b"| Usage for touch/ni/nf:                                           |\n"
    b"|     touch <file name> or ni <file name> or nf <file name>        |\n"
    b"|     TOUCH <file name> or NI <file name> or NF <file name>        |\n"
    b"| NO FLAGS                                                         |\n"
    b"|------------------------------------------------------------------|\n"
)

_README_DATA = (
    b"|================================================|\n"
    b"|          OpenDelta base commands usage.        |\n"
    b"|================================================|\n"
    b"| Editor: dexide. not nano, not vim, not less.   |\n"
    b"|------------------------------------------------|\n"
    b"| Fetch: just `fetch`                            |\n"
    b"|------------------------------------------------|\n"
    b"| Commands can be typed in all caps,             |\n"
    b"|   and you can also use their DOS equivalents.  |\n"
    b"|------------------------------------------------|\n"
    b"| |"
)

PROC_FILES = [
    (b"PROC1   TXT", b"1: CINIT"),
    (b"PROC2   TXT", b"2: TTY"),
    (b"PROC3   TXT", b"3: DLTSH"),
]

class ClusterAllocator:
    def __init__(self, first_cluster=2):
        self.next_cluster = first_cluster
        self.chains = []

    def allocate_clusters(self, count):
        if count <= 0:
            return []

        chain = list(range(self.next_cluster, self.next_cluster + count))
        self.next_cluster += count
        self.chains.append(chain)
        return chain

    def allocate_chain(self, data):
        count = (len(data) + CLUSTER_BYTES - 1) // CLUSTER_BYTES
        return self.allocate_clusters(count)

    def used_clusters(self):
        return sum(len(chain) for chain in self.chains)


def partition_size(total_sectors):
    part_size = total_sectors - PART_START
    if part_size <= 0:
        raise RuntimeError("image is too small for a FAT32 partition")
    return part_size


def fat_layout(total_sectors):
    fat_sectors = 1

    for _ in range(32):
        data_sectors = total_sectors - RESERVED_SECTORS - FAT_COUNT * fat_sectors
        cluster_count = data_sectors // SECTORS_PER_CLUSTER
        needed = ((cluster_count + 2) * 4 + SECTOR - 1) // SECTOR

        if needed == fat_sectors:
            return fat_sectors, cluster_count

        fat_sectors = needed

    raise RuntimeError("could not calculate FAT size")


def write_at(image, offset, data):
    image.seek(offset)
    image.write(data)


def build_boot_sector(total_sectors, fat_sectors, volume_id):
    bpb = b"\xEB\x58\x90" + b"OPENDFAT"
    bpb += struct.pack(
        "<HBHBHHBHHHII",
        SECTOR,
        SECTORS_PER_CLUSTER,
        RESERVED_SECTORS,
        FAT_COUNT,
        0,
        0,
        0xF8,
        0,
        63,
        255,
        PART_START,
        total_sectors,
    )
    bpb += struct.pack(
        "<IHHIHH12sBBBI11s8s",
        fat_sectors,
        0,
        0,
        ROOT_CLUSTER,
        1,
        6,
        b"\x00" * 12,
        0x80,
        0,
        0x29,
        volume_id,
        b"OPEN DELTA ",
        b"FAT32   ",
    )

    if len(bpb) != 90:
        raise RuntimeError("bad FAT32 BPB size")

    sector = bytearray(SECTOR)
    sector[:len(bpb)] = bpb
    sector[510:512] = struct.pack("<H", 0xAA55)
    return bytes(sector)


def build_fsinfo(free_clusters, next_free):
    sector = bytearray(SECTOR)
    struct.pack_into("<I", sector, 0, 0x41615252)
    struct.pack_into("<I", sector, 484, 0x61417272)
    struct.pack_into("<I", sector, 488, free_clusters)
    struct.pack_into("<I", sector, 492, next_free)
    struct.pack_into("<I", sector, 508, 0xAA550000)
    return bytes(sector)


def build_fat(fat_sectors, chains):
    fat = bytearray(fat_sectors * SECTOR)

    struct.pack_into("<I", fat, 0, 0x0FFFFFF8)
    struct.pack_into("<I", fat, 4, 0x0FFFFFFF)

    for chain in chains:
        for index, cluster in enumerate(chain):
            if index + 1 < len(chain):
                value = chain[index + 1]
            else:
                value = 0x0FFFFFFF

            struct.pack_into("<I", fat, cluster * 4, value)

    return bytes(fat)


def build_file_entry(name, cluster, data):
    entry = bytearray(32)
    entry[0:11] = name
    entry[11] = 0x20  # обычный файл
    struct.pack_into("<H", entry, 16, 0x0021)
    struct.pack_into("<H", entry, 18, 0x0021)
    struct.pack_into("<H", entry, 24, 0x0021)
    struct.pack_into("<H", entry, 26, cluster)
    struct.pack_into("<I", entry, 28, len(data))
    return bytes(entry)


def build_directory_entry(name, cluster):
    entry = bytearray(32)
    entry[0:11] = name
    entry[11] = 0x10  # каталог
    struct.pack_into("<H", entry, 26, cluster)
    return bytes(entry)


def build_dot_entry(name, cluster):
    entry = bytearray(32)
    entry[0:11] = name
    entry[11] = 0x10  # каталог
    struct.pack_into("<H", entry, 26, cluster)
    return bytes(entry)


def write_fat32(image, total_sectors):
    fat_sectors, cluster_count = fat_layout(total_sectors)

    allocator = ClusterAllocator()
    root_chain = allocator.allocate_clusters(1)
    readme_chain = allocator.allocate_chain(README_DATA)
    proc_chain = allocator.allocate_clusters(1)
    proc_files = []

    for name, data in PROC_FILES:
        proc_files.append((name, allocator.allocate_chain(data), data))

    free_clusters = cluster_count - allocator.used_clusters()
    next_free = allocator.next_cluster

    part_offset = PART_START * SECTOR
    boot = build_boot_sector(total_sectors, fat_sectors, 0x4F50454E)
    fsinfo = build_fsinfo(free_clusters, next_free)
    fat = build_fat(fat_sectors, allocator.chains)

    write_at(image, part_offset, boot)
    write_at(image, part_offset + 6 * SECTOR, boot)

    write_at(image, part_offset + 1 * SECTOR, fsinfo)
    write_at(image, part_offset + 7 * SECTOR, fsinfo)

    fat_offset = part_offset + RESERVED_SECTORS * SECTOR
    write_at(image, fat_offset, fat)
    write_at(image, fat_offset + fat_sectors * SECTOR, fat)

    data_offset = fat_offset + FAT_COUNT * fat_sectors * SECTOR

    def cluster_offset(cluster):
        return data_offset + (cluster - 2) * CLUSTER_BYTES

    def write_chain(chain, data):
        for index, cluster in enumerate(chain):
            chunk = data[index * CLUSTER_BYTES:(index + 1) * CLUSTER_BYTES]
            chunk = chunk.ljust(CLUSTER_BYTES, b"\x00")
            write_at(image, cluster_offset(cluster), chunk)

    root_entries = (
        build_file_entry(
            b"README  TXT",
            readme_chain[0] if readme_chain else 0,
            README_DATA,
        )
        + build_directory_entry(b"PROC       ", proc_chain[0])
    )
    write_chain(root_chain, root_entries)
    write_chain(readme_chain, README_DATA)

    proc_entries = (
        build_dot_entry(b".          ", proc_chain[0])
        + build_dot_entry(b"..         ", root_chain[0])
    )
    for name, chain, data in proc_files:
        proc_entries += build_file_entry(
            name,
            chain[0] if chain else 0,
            data,
        )
    write_chain(proc_chain, proc_entries)

    for _, chain, data in proc_files:
        write_chain(chain, data)

    return fat_sectors, cluster_count


def main():
    if len(sys.argv) != 2:
        print("usage: mkfat32.py <disk.img>", file=sys.stderr)
        return 1

    path = sys.argv[1]
    total_sectors = os.path.getsize(path) // SECTOR

    if total_sectors <= PART_START:
        print("image is too small", file=sys.stderr)
        return 1

    with open(path, "r+b") as image:
        write_fat32(image, partition_size(total_sectors))

    return 0


if __name__ == "__main__":
    sys.exit(main())

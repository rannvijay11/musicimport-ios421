#!/usr/bin/env python3
"""Replace ld64's modern ad-hoc code signature with a legacy (iOS 4 era)
ad-hoc CodeDirectory (version 0x20001, SHA-1) that old AMFI/codesign parsers
understand.

The input Mach-O must already contain an LC_CODE_SIGNATURE load command with
enough trailing space for the signature (ld64 -adhoc_codesign provides this).
"""

import hashlib
import os
import struct
import sys

MH_MAGIC = 0xFEEDFACE
LC_SEGMENT = 0x1
LC_CODE_SIGNATURE = 0x1D

CSMAGIC_EMBEDDED_SIGNATURE = 0xFADE0CC0
CSMAGIC_CODEDIRECTORY = 0xFADE0C02
CS_ADHOC = 0x2
PAGE_SHIFT = 12
PAGE_SIZE = 1 << PAGE_SHIFT


def align4(n):
    return (n + 3) & ~3


def sign(path):
    with open(path, "rb") as f:
        data = bytearray(f.read())

    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags = struct.unpack_from(
        "<7I", data, 0
    )
    if magic != MH_MAGIC:
        raise SystemExit("%s: not a 32-bit little-endian Mach-O" % path)

    off = 28
    linkedit_off = None  # offset of LC_SEGMENT __LINKEDIT command
    codesig_off = None  # offset of LC_CODE_SIGNATURE command
    linkedit_fileoff = None
    linkedit_filesize_off = None
    linkedit_vmsize_off = None
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == LC_SEGMENT:
            segname = bytes(data[off + 8 : off + 24]).split(b"\0", 1)[0]
            if segname == b"__LINKEDIT":
                linkedit_off = off
                linkedit_vmsize_off = off + 28
                linkedit_fileoff = struct.unpack_from("<I", data, off + 32)[0]
                linkedit_filesize_off = off + 36
        elif cmd == LC_CODE_SIGNATURE:
            codesig_off = off
        off += cmdsize

    if codesig_off is None or linkedit_off is None:
        raise SystemExit("%s: missing LC_CODE_SIGNATURE or __LINKEDIT" % path)

    dataoff, datasize = struct.unpack_from("<II", data, codesig_off + 8)
    if dataoff > len(data):
        raise SystemExit("%s: invalid LC_CODE_SIGNATURE offset" % path)

    code_limit = dataoff
    page_count = (code_limit + PAGE_SIZE - 1) // PAGE_SIZE

    # Fixed CS_CodeDirectory header through spare2 (offset 40) is 44 bytes.
    ident = os.path.basename(path).encode("utf-8") + b"\0"
    ident_offset = 44
    hash_offset = align4(ident_offset + len(ident))
    cd_len = hash_offset + page_count * 20
    superblob_len = 12 + 8 + cd_len
    new_total = dataoff + superblob_len
    if new_total > len(data):
        raise SystemExit("%s: existing signature area is too small" % path)

    # Patch the load commands *before* hashing the code pages.
    struct.pack_into("<I", data, codesig_off + 12, superblob_len)

    if linkedit_fileoff is None or linkedit_fileoff > dataoff:
        raise SystemExit("%s: __LINKEDIT fileoff is invalid" % path)
    new_filesize = new_total - linkedit_fileoff
    struct.pack_into("<I", data, linkedit_filesize_off, new_filesize)
    old_vmsize = struct.unpack_from("<I", data, linkedit_vmsize_off)[0]
    if new_filesize > old_vmsize:
        struct.pack_into("<I", data, linkedit_vmsize_off, align4(new_filesize))

    cd = bytearray(cd_len)
    struct.pack_into(
        ">IIIIIIIIIBBBB I",
        cd,
        0,
        CSMAGIC_CODEDIRECTORY,
        cd_len,
        0x00020001,
        CS_ADHOC,
        hash_offset,
        ident_offset,
        0,
        page_count,
        code_limit,
        20,
        1,
        0,
        PAGE_SHIFT,
        0,  # spare2 (must be zero)
    )
    cd[ident_offset : ident_offset + len(ident)] = ident
    for pg in range(page_count):
        start = pg * PAGE_SIZE
        end = min(start + PAGE_SIZE, code_limit)
        digest = hashlib.sha1(bytes(data[start:end])).digest()
        pos = hash_offset + pg * 20
        cd[pos : pos + 20] = digest

    blob = bytearray(superblob_len)
    struct.pack_into(
        ">IIIII", blob, 0, CSMAGIC_EMBEDDED_SIGNATURE, superblob_len, 1, 0, 20
    )
    blob[20 : 20 + cd_len] = cd

    del data[new_total:]
    data[dataoff:dataoff + len(blob)] = blob

    with open(path, "wb") as f:
        f.write(data)
    print(
        "signed %s: codeLimit=%d pages=%d blob=%d bytes"
        % (path, code_limit, page_count, len(blob))
    )


def main(argv):
    if len(argv) < 2:
        raise SystemExit("usage: adhoc_sign.py <macho>...")
    for p in argv[1:]:
        sign(p)


if __name__ == "__main__":
    main(sys.argv)

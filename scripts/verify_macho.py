#!/usr/bin/env python3
"""Verify MusicImport's armv6/iOS 4.2.1 Mach-O headers and legacy ad-hoc
code signatures.

Checks each Mach-O is a 32-bit little-endian ARMv6 binary whose minimum iOS
version is 4.2.1 and whose LC_CODE_SIGNATURE contains a legacy ad-hoc
CodeDirectory (version 0x20001, SHA-1, 4 KiB pages) with valid page hashes.
When llvm-objdump is available, also rejects common ARMv7-only mnemonics in
the disassembly.
"""

import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys

MH_MAGIC = 0xFEEDFACE
CPU_TYPE_ARM = 12
CPU_SUBTYPE_ARM_V6 = 6
MH_EXECUTE = 2
MH_DYLIB = 6

LC_SEGMENT = 0x1
LC_LOAD_DYLIB = 0xC
LC_VERSION_MIN_IPHONEOS = 0x25
LC_CODE_SIGNATURE = 0x1D
LC_BUILD_VERSION = 0x32
PLATFORM_IOS = 2

CSMAGIC_EMBEDDED_SIGNATURE = 0xFADE0CC0
CSMAGIC_CODEDIRECTORY = 0xFADE0C02
CS_ADHOC = 0x2
CS_HASHTYPE_SHA1 = 1
CS_SHA1_LEN = 20
CS_PAGE_SHIFT = 12
CS_PAGE_SIZE = 1 << CS_PAGE_SHIFT

EXPECTED_IOS_VERSION = (4, 2, 1)
EXPECTED_IOS_VERSION_RAW = (4 << 16) | (2 << 8) | 1

ARMV7_ONLY_MNEMONICS = re.compile(
    r"\b(movw|movt|sdiv|udiv|bfc|bfi|ubfx|sbfx|clrex|dmb|dsb|isb|"
    r"smmul[a-z]*|smuad[a-z]*|smlad[a-z]*|usad8|sel|pkhbt|pkhtb)\b"
)


def version_tuple(v):
    return ((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF)


def fail(path, msg):
    raise SystemExit("%s: FAIL: %s" % (path, msg))


def parse_dylibs(data, ncmds, sizeofcmds):
    dylibs = []
    off = 28
    end = 28 + sizeofcmds
    for _ in range(ncmds):
        if off + 8 > end:
            break
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmdsize < 8 or off + cmdsize > len(data):
            break
        if cmd == LC_LOAD_DYLIB and cmdsize >= 24:
            name_off = struct.unpack_from("<I", data, off + 8)[0]
            if name_off < cmdsize and off + name_off < len(data):
                raw = bytes(data[off + name_off : off + cmdsize])
                name = raw.split(b"\0", 1)[0].decode("utf-8", "replace")
                dylibs.append(name)
        off += cmdsize
    return dylibs


def verify_signature(path, data, dataoff, datasize):
    if dataoff + datasize > len(data):
        fail(path, "LC_CODE_SIGNATURE extends past end of file")
    blob = bytes(data[dataoff : dataoff + datasize])
    if len(blob) < 12:
        fail(path, "signature blob is truncated")
    magic, length, count = struct.unpack_from(">III", blob, 0)
    if magic != CSMAGIC_EMBEDDED_SIGNATURE:
        fail(path, "embedded signature magic is 0x%08x, expected 0xfade0cc0" % magic)
    if length > len(blob) or length < 12 + count * 8:
        fail(path, "invalid embedded signature length/count")

    cd = None
    for i in range(count):
        slot_type, slot_off = struct.unpack_from(">II", blob, 12 + i * 8)
        if slot_type == 0:  # CSSLOT_CODEDIRECTORY
            if slot_off + 44 > length:
                fail(path, "CodeDirectory slot is out of bounds")
            cd = slot_off
            break
    if cd is None:
        fail(path, "no CodeDirectory in embedded signature")

    (
        cd_magic,
        cd_len,
        cd_version,
        cd_flags,
        hash_off,
        ident_off,
        n_special,
        n_code,
        code_limit,
        hash_size,
        hash_type,
        platform,
        page_size,
    ) = struct.unpack_from(">IIIIIIIIIBBBB", blob, cd)
    if cd_magic != CSMAGIC_CODEDIRECTORY:
        fail(path, "CodeDirectory magic is wrong")
    if cd + cd_len > length:
        fail(path, "CodeDirectory extends past superblob")
    if cd_len < 44:
        fail(path, "CodeDirectory header is truncated")
    spare2 = struct.unpack_from(">I", blob, cd + 40)[0]
    if spare2 != 0:
        fail(path, "CodeDirectory spare2 is 0x%x, expected 0" % spare2)
    if cd_version != 0x00020001:
        fail(path, "CodeDirectory version is 0x%x, expected 0x20001" % cd_version)
    if not (cd_flags & CS_ADHOC):
        fail(path, "CodeDirectory is not ad-hoc (flags=0x%x)" % cd_flags)
    if hash_type != CS_HASHTYPE_SHA1 or hash_size != CS_SHA1_LEN:
        fail(path, "CodeDirectory is not SHA-1 (type=%d size=%d)" % (hash_type, hash_size))
    if page_size != CS_PAGE_SHIFT:
        fail(path, "CodeDirectory page size is 2^%d, expected 2^12" % page_size)
    if code_limit != dataoff:
        fail(path, "codeLimit %d != LC_CODE_SIGNATURE dataoff %d" % (code_limit, dataoff))
    expected_pages = (code_limit + CS_PAGE_SIZE - 1) // CS_PAGE_SIZE
    if n_code != expected_pages:
        fail(path, "nCodeSlots %d != expected %d" % (n_code, expected_pages))
    if hash_off + n_code * hash_size > cd_len:
        fail(path, "code page hashes extend past CodeDirectory")
    if ident_off < 44 or ident_off >= cd_len:
        fail(path, "invalid identifier offset %d" % ident_off)

    ident_end = blob.find(b"\0", cd + ident_off, cd + cd_len)
    if ident_end < 0:
        fail(path, "unterminated CodeDirectory identifier")
    identifier = blob[cd + ident_off : ident_end].decode("utf-8", "replace")
    expected_ident = os.path.basename(path)
    if identifier != expected_ident:
        fail(path, "identifier %r != filename %r" % (identifier, expected_ident))
    ident_len = ident_end - (cd + ident_off) + 1
    expected_hash_off = (ident_off + ident_len + 3) & ~3
    if hash_off != expected_hash_off:
        fail(path, "hashOffset %d != expected %d" % (hash_off, expected_hash_off))

    for slot in range(n_code):
        start = slot * CS_PAGE_SIZE
        end = min(start + CS_PAGE_SIZE, code_limit)
        digest = hashlib.sha1(bytes(data[start:end])).digest()
        pos = cd + hash_off + slot * hash_size
        if blob[pos : pos + hash_size] != digest:
            fail(path, "SHA-1 mismatch in code page %d" % slot)

    return {
        "version": cd_version,
        "flags": cd_flags,
        "pages": n_code,
        "identifier": identifier,
        "blob_len": length,
    }


def scan_disassembly(path, binary):
    objdump = shutil.which("llvm-objdump") or shutil.which("objdump")
    if not objdump:
        return None
    try:
        out = subprocess.check_output(
            [objdump, "--macho", "--disassemble", binary],
            stderr=subprocess.STDOUT,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        return "could not run %s: %s" % (objdump, exc)
    hits = []
    instructions = 0
    for line in out.splitlines():
        # Match disassembly lines such as
        # "    4d00:\tf0 40 2d e9\tpush\t{r4, r5, r6, r7, lr}".
        m = re.match(r"^\s*[0-9a-fA-F]+:\s+[0-9a-fA-F ]+\s+([a-z][a-z0-9.]*)\b", line)
        if not m:
            continue
        instructions += 1
        if ARMV7_ONLY_MNEMONICS.search(m.group(1)):
            hits.append(line.strip())
    if instructions == 0:
        fail(path, "disassembly produced no instructions")
    if hits:
        fail(path, "ARMv7-only instruction(s) found: %s" % "; ".join(hits[:5]))
    return objdump, instructions


def verify(path, expect_dylib):
    with open(path, "rb") as f:
        data = bytearray(f.read())
    if len(data) < 28:
        fail(path, "file is too small to be Mach-O")
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags = struct.unpack_from(
        "<7I", data, 0
    )
    if magic != MH_MAGIC:
        fail(path, "not a 32-bit little-endian Mach-O (magic=0x%08x)" % magic)
    if cputype != CPU_TYPE_ARM:
        fail(path, "cputype=%d, expected ARM (12)" % cputype)
    subtype = cpusubtype & 0x00FFFFFF
    if subtype != CPU_SUBTYPE_ARM_V6:
        fail(path, "cpusubtype=%d, expected ARM_V6 (%d)" % (subtype, CPU_SUBTYPE_ARM_V6))
    want_filetype = MH_DYLIB if expect_dylib else MH_EXECUTE
    if filetype != want_filetype:
        fail(path, "filetype=%d, expected %d" % (filetype, want_filetype))

    off = 28
    end = 28 + sizeofcmds
    if end > len(data):
        fail(path, "load commands extend past end of file")
    versions = []
    codesig = None
    linkedit = None
    for _ in range(ncmds):
        if off + 8 > end:
            fail(path, "truncated load command")
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmdsize < 8 or off + cmdsize > end:
            fail(path, "invalid load command size")
        if cmd == LC_VERSION_MIN_IPHONEOS:
            if cmdsize < 16:
                fail(path, "truncated LC_VERSION_MIN_IPHONEOS")
            version, sdk = struct.unpack_from("<II", data, off + 8)
            versions.append(("LC_VERSION_MIN_IPHONEOS", version, sdk))
        elif cmd == LC_BUILD_VERSION:
            if cmdsize < 24:
                fail(path, "truncated LC_BUILD_VERSION")
            platform, minos, sdk = struct.unpack_from("<III", data, off + 8)
            if platform != PLATFORM_IOS:
                fail(path, "LC_BUILD_VERSION platform=%d, expected iOS" % platform)
            versions.append(("LC_BUILD_VERSION", minos, sdk))
        elif cmd == LC_CODE_SIGNATURE:
            if cmdsize < 16:
                fail(path, "truncated LC_CODE_SIGNATURE")
            codesig = struct.unpack_from("<II", data, off + 8)
        elif cmd == LC_SEGMENT:
            if cmdsize < 56:
                fail(path, "truncated LC_SEGMENT")
            segname = bytes(data[off + 8 : off + 24]).split(b"\0", 1)[0]
            if segname == b"__LINKEDIT":
                fileoff, filesize = struct.unpack_from("<II", data, off + 32)
                linkedit = (fileoff, filesize)
        off += cmdsize

    if not versions:
        fail(path, "no iOS minimum-version load command")
    if len(versions) != 1:
        fail(path, "multiple version load commands: %r" % (versions,))
    kind, minos, sdk = versions[0]
    if minos != EXPECTED_IOS_VERSION_RAW:
        fail(
            path,
            "%s minos=%s, expected iOS %s"
            % (kind, ".".join(map(str, version_tuple(minos))), ".".join(map(str, EXPECTED_IOS_VERSION))),
        )

    if codesig is None:
        fail(path, "missing LC_CODE_SIGNATURE")
    if linkedit is None:
        fail(path, "missing __LINKEDIT segment")
    if codesig[0] + codesig[1] > linkedit[0] + linkedit[1]:
        fail(path, "signature lies outside __LINKEDIT")

    sig = verify_signature(path, data, codesig[0], codesig[1])
    scan = scan_disassembly(path, path)
    if scan:
        scan_desc = "clean (%s, %d instructions)" % scan
    else:
        scan_desc = "skipped (no llvm-objdump)"

    print(
        "%s: OK\n"
        "  arch: armv6 (cputype=12 cpusubtype=6)\n"
        "  filetype: %s (flags=0x%x)\n"
        "  %s: minos=%s sdk=%s\n"
        "  signature: version=0x%x flags=0x%x sha1 pages=%d identifier=%s blob=%d bytes\n"
        "  armv7-only scan: %s\n"
        "  linked dylibs: %s"
        % (
            path,
            "dylib" if expect_dylib else "executable",
            flags,
            kind,
            ".".join(map(str, version_tuple(minos))),
            ".".join(map(str, version_tuple(sdk))),
            sig["version"],
            sig["flags"],
            sig["pages"],
            sig["identifier"],
            sig["blob_len"],
            scan_desc,
            ", ".join(parse_dylibs(data, ncmds, sizeofcmds)) or "(none)",
        )
    )


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", help="Mach-O files to verify")
    args = parser.parse_args(argv[1:])
    for path in args.paths:
        expect_dylib = path.endswith(".dylib")
        verify(path, expect_dylib)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

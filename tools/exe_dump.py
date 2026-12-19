#!/usr/bin/env python3
"""exe_dump.py - read data out of silver.exe by virtual address.

    python3 tools/exe_dump.py <addr> [count] [--u32|--str|--hex] [--exe=decomp/silver_unpacked.exe]

  --u32   count little endian dwords (default)
  --hex   count bytes as hex
  --str   the NUL terminated string at addr

Also importable: `Exe(path).read(va, n)`, `.u32(va)`, `.cstr(va)`.
The executable is ours to read, never to commit (see .gitignore).
"""

import struct
import sys


class Exe:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        nsec = struct.unpack_from("<H", self.data, pe + 6)[0]
        optsize = struct.unpack_from("<H", self.data, pe + 20)[0]
        self.base = struct.unpack_from("<I", self.data, pe + 24 + 28)[0]
        self.sections = []
        s = pe + 24 + optsize
        for i in range(nsec):
            name = self.data[s:s + 8].rstrip(b"\0").decode("latin-1")
            vsize, va, rsize, raw = struct.unpack_from("<IIII", self.data, s + 8)
            self.sections.append((name, self.base + va, max(vsize, rsize), raw, rsize))
            s += 40

    def offset(self, va):
        for name, start, size, raw, rsize in self.sections:
            if start <= va < start + size:
                if va - start >= rsize:
                    return None  # uninitialised (.bss)
                return raw + va - start
        raise ValueError("0x%08X is in no section" % va)

    def read(self, va, n):
        off = self.offset(va)
        if off is None:
            return b"\0" * n
        return self.data[off:off + n]

    def u32(self, va):
        return struct.unpack("<I", self.read(va, 4))[0]

    def s32(self, va):
        return struct.unpack("<i", self.read(va, 4))[0]

    def cstr(self, va, limit=512):
        b = self.read(va, limit)
        return b.split(b"\0", 1)[0].decode("latin-1")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    opts = [a for a in sys.argv[1:] if a.startswith("--")]
    path = "decomp/silver_unpacked.exe"
    for o in opts:
        if o.startswith("--exe="):
            path = o[6:]
    exe = Exe(path)
    va = int(args[0], 16)
    count = int(args[1], 0) if len(args) > 1 else 16
    if "--str" in opts:
        print(exe.cstr(va))
    elif "--hex" in opts:
        b = exe.read(va, count)
        for i in range(0, len(b), 16):
            print("%08X  %s" % (va + i, b[i:i + 16].hex(" ")))
    else:
        for i in range(count):
            v = exe.u32(va + 4 * i)
            print("%08X  %08X  %d" % (va + 4 * i, v, struct.unpack("<i", struct.pack("<I", v))[0]))


if __name__ == "__main__":
    main()

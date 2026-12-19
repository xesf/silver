#!/usr/bin/env python3
"""module_map.py - which source file of silver.exe each function came from.

silver.exe keeps the names of many of its source files ("ai_hero.c",
"combat.c", ...), passed with __FILE__ to its assert ("Ensure Failed.
(%s)"). A function that references one of these strings was compiled from
that file. The linker lays each object file out in one piece, so between
two functions of the same file, the untagged functions belong to it too.

Inputs, exported from IDA through ida-mcp into decomp/ida/ (never
committed):

  source_strings.txt    "<string addr> <file name>" per line
  xrefs_modules_*.json  xrefs_to results for those addresses
  funcs.json            list_funcs with count 0

Output: a table of address ranges and their files, on stdout, and with
--idc, an IDC script that prefixes each function in a known range with its
module ("ai_hero__sub_40E4F0"), so IDA's lists sort by module.

    python3 tools/module_map.py decomp/ida > decomp/ida/modules.txt
"""

import glob
import json
import os
import sys


def load(folder):
    strings = {}
    with open(os.path.join(folder, "source_strings.txt")) as f:
        for line in f:
            addr, name = line.split()
            strings[int(addr, 16)] = name
    funcs = []
    with open(os.path.join(folder, "funcs.json")) as f:
        for e in json.load(f)["result"][0]["data"]:
            funcs.append((int(e["addr"], 16), int(e["size"], 16), e["name"]))
    funcs.sort()
    tagged = {}  # function address -> set of files
    for path in sorted(glob.glob(os.path.join(folder, "xrefs_modules_*.json"))):
        with open(path) as f:
            for entry in json.load(f)["result"]:
                name = strings.get(int(entry["addr"], 16))
                if name is None:
                    continue
                for x in entry["xrefs"]:
                    if x.get("fn"):
                        fn = int(x["fn"]["addr"], 16)
                        tagged.setdefault(fn, set()).add(name)
    return strings, funcs, tagged


def ranges(funcs, tagged):
    """Runs of functions: a tagged run spreads over the untagged functions
    between two functions of the same file; a function tagged with two
    files, or between two different files, stays unknown."""
    out = []  # (start, end, file or None, functions, tagged count)
    current = None
    pending = []  # untagged functions since the last tagged one
    for addr, size, name in funcs:
        files = tagged.get(addr)
        if files is None or len(files) != 1:
            pending.append((addr, size, name))
            continue
        (file_name,) = files
        if current is not None and current[2] == file_name:
            current[1] = addr + size
            current[3] += len(pending) + 1
            current[4] += 1
            pending = []
            continue
        if current is not None:
            out.append(tuple(current))
        if pending:
            out.append((pending[0][0], pending[-1][0] + pending[-1][1], None,
                        len(pending), 0))
        current = [addr, addr + size, file_name, 1, 1]
        pending = []
    if current is not None:
        out.append(tuple(current))
    if pending:
        out.append((pending[0][0], pending[-1][0] + pending[-1][1], None,
                    len(pending), 0))
    return out


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    folder = sys.argv[1]
    strings, funcs, tagged = load(folder)
    rs = ranges(funcs, tagged)
    known = sum(r[3] for r in rs if r[2])
    print("%d functions; %d tagged by a file name; %d in a file's range"
          % (len(funcs), len(tagged), known))
    seen = {}
    for start, end, file_name, count, n_tagged in rs:
        label = file_name or "?"
        print("0x%08X-0x%08X  %-12s %4d functions (%d tagged)"
              % (start, end, label, count, n_tagged))
        if file_name:
            seen[file_name] = seen.get(file_name, 0) + 1
    split = [f for f, n in seen.items() if n > 1]
    if split:
        print("files in more than one range: %s" % ", ".join(sorted(split)))
    unused = sorted(set(strings.values()) - set(seen))
    if unused:
        print("files with no tagged function: %s" % ", ".join(unused))

    if "--idc" in sys.argv:
        path = os.path.join(folder, "modules.idc")
        with open(path, "w") as f:
            f.write("#include <idc.idc>\nstatic main() {\n")
            for start, end, file_name, _, _ in rs:
                if not file_name:
                    continue
                prefix = file_name.rsplit(".", 1)[0]
                for addr, size, name in funcs:
                    if start <= addr < end and name.startswith("sub_"):
                        f.write('  set_name(0x%X, "%s__%s", SN_NOWARN);\n'
                                % (addr, prefix, name))
            f.write("}\n")
        print("wrote %s" % path, file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())

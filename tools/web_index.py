#!/usr/bin/env python3
"""Lists a copy of the game for the web build, to play it from your own
server without the import (docs/platforms.md). Never put game files on a
public site.

    python3 tools/web_index.py build/web/game     writes game/index.json
"""
import json
import os
import sys


def main():
    top = sys.argv[1]
    sizes = {}
    for folder, _, names in os.walk(top, followlinks=True):
        for name in names:
            path = os.path.join(folder, name)
            relative = os.path.relpath(path, top).replace(os.sep, "/")
            if not name.startswith(".") and relative != "index.json":
                sizes[relative] = os.path.getsize(path)
    with open(os.path.join(top, "index.json"), "w", encoding="utf-8") as f:
        json.dump(sizes, f)
    print("%d files" % len(sizes))


if __name__ == "__main__":
    main()

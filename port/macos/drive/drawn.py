#!/usr/bin/env python3
"""port/macos/drive/drawn.py: writes port/graphics/vulkan/drawn_shapes.h's numbers from runs of the driver.

    python3 port/macos/drive/drawn.py RUN [RUN ...]

RUN: a folder driven.py made with --env HALO2_PORT_SHAPES_WHY=1, whose log has a line for each pass drawn for the first
time. The numbers that are there stay (--anew: they go), so runs of a few levels add to them. After a change of what a
shape's record holds, begin anew: the old numbers do nothing then."""
import argparse
import re
from pathlib import Path

LIST = Path(__file__).resolve().parents[2] / "graphics/vulkan/drawn_shapes.h"
NUMBERS = re.compile(r"(static uint32_t const port_vk_counted\[\] = \{\n)(.*?)(\n\};)", re.S)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--anew", action="store_true")
    args = parser.parse_args()
    text = LIST.read_text()
    # Old hashes still count if they match, so use --anew when the record changes.
    previous = set() if args.anew else {int(n, 16) for n in re.findall(r"0x[0-9a-f]+", NUMBERS.search(text)[2])}
    drawn = set(previous)
    # Passes that differ only in texture levels can log the same hash (port_vk_drawn_of).
    for run in args.runs:
        found = {int(n, 16) for n in re.findall(r"^shape drawn: ([0-9a-f]{8})$", (run / "game.log").read_text(errors="replace"), re.M)}
        print("%s: %d drawn, %d of them new" % (run.name, len(found), len(found - drawn)))
        drawn |= found
    # port_vk_counted_drawn uses binary search. A bare 0 keeps an empty list out of the hex matches above.
    words = ["0x%08x," % n for n in sorted(drawn)] or ["0"]
    rows = "\n".join("\t" + " ".join(words[i:i + 10]) for i in range(0, len(words), 10))
    LIST.write_text(NUMBERS.sub(lambda m: m[1] + rows + m[3], text))
    print("%d numbers, %d before" % (len(drawn), len(previous)))


if __name__ == "__main__":
    main()

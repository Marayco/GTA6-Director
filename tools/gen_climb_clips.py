#!/usr/bin/env python3
"""Writes src/core/climb_clips.inc: the game's own climbs and vaults (src/core/climbs.h).

The input is what the running game said of each dictionary of gameplay@traversal@generic@ climb_up, climb_over,
vault, jump@climb_up, jump@climb_over, jump@vault and dropdown@wall (loaded with `gta6d cmd anim load <dict>`, listed
with `gta6d cmd anim clips <dict>`; 79 of the names in the game's list are no dictionary it loads): one line each,
dictionary, clip and seconds, apart by tabs. Each row of the output is {"<dictionary after the common part>",
"<clip>", <seconds>}.

    python tools/gen_climb_clips.py <clips.tsv> > src/core/climb_clips.inc
"""
import sys

PREFIX = "gameplay@traversal@generic@"


def main(path):
    sys.stdout.reconfigure(newline="\n")
    rows = []
    for line in open(path, encoding="utf-8"):
        parts = line.rstrip("\n").split("\t")
        if len(parts) != 3 or not parts[0].startswith(PREFIX):
            continue
        rows.append((parts[0][len(PREFIX):], parts[1], float(parts[2])))
    rows.sort()
    out = ["// Made by tools/gen_climb_clips.py from the clips the game listed (Xbox Series 1.0.2.1, 2026-12-18). Do not edit.",
           "// Each: the dictionary after \"gameplay@traversal@generic@\", the clip, its length in seconds."]
    for d, c, s in rows:
        out.append('{"%s", "%s", %.3ff},' % (d, c, s))
    sys.stdout.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main(sys.argv[1])

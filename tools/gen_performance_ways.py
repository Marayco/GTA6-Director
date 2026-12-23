#!/usr/bin/env python3
"""Writes data/performance_ways.txt: where the game's own clips carry the body over the ground (src/core/performance_ways.h).

The lines come out of the game: `anim ways <actor>[,<actor>...] <first> <count>` (src/plugin/clip_ways.h) tells the list's
clips to actors that stand by and answers with a line "<dictionary>|<clip>|<way>" for each that goes somewhere. This puts what
was gathered in the order of data/performances.txt, each clip once. Of a clip in more than one of the files the last counts.
A way no body goes (faster than MOST_METRES_A_SECOND) is a clip of a prop, or was read wrong: it is left out, and named on stderr.

    python tools/gen_performance_ways.py <measured.txt> [<measured.txt>...] > data/performance_ways.txt
"""

import math
import sys

MOST_METRES_A_SECOND = 12.0

HEADER = """\
# Where the game's own clips carry the body over the ground, measured in the game (tools/gen_performance_ways.py;
# src/core/performance_ways.h). A line each for the performances that go anywhere:
#   dictionary|clip|phase:across,ahead,turned;...
# the phase in thousandths of the clip, millimetres to the right and ahead of the place it is told at, and tenths of a
# degree to the left. A clip that does not begin at that place has a phase 0.
"""


def fastest(way: str, seconds: float) -> float:
    """The most metres a second a body goes on it."""
    spots = [(0.0, 0.0, 0.0)]
    for spot in way.split(";"):
        phase, values = spot.split(":")
        across, ahead, _ = values.split(",")
        spots.append((int(phase) / 1000, int(across) / 1000, int(ahead) / 1000))
        if spots[-1][0] == 0:
            del spots[0]
    return max(math.hypot(b[1] - a[1], b[2] - a[2]) / max((b[0] - a[0]) * seconds, 1e-3) for a, b in zip(spots, spots[1:]))


def main() -> int:
    ways = {}
    for path in sys.argv[1:]:
        with open(path, encoding="utf-8") as file:
            for line in file:
                parts = line.strip().split("|")
                if len(parts) == 3:
                    ways[(parts[0], parts[1])] = parts[2]
    if not ways:
        print(__doc__, file=sys.stderr)
        return 1
    out = [HEADER]
    with open("data/performances.txt", encoding="utf-8") as file:
        for line in file:
            parts = line.rstrip("\n").split("|")
            if line.startswith("#") or len(parts) < 5:
                continue
            way = ways.pop((parts[2], parts[3]), None)   # a clip listed twice has one line
            if way and fastest(way, float(parts[4])) > MOST_METRES_A_SECOND:
                print(f"left out: {parts[2]}|{parts[3]}", file=sys.stderr)
            elif way:
                out.append(f"{parts[2]}|{parts[3]}|{way}\n")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    sys.stdout.write("".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())

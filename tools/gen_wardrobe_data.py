"""Makes data/wardrobe.txt: everything a C Actor can wear (src/core/wardrobe_data.h reads it).

What the game has to offer is Kerosene's wardrobe data
(https://github.com/ACDevkit/Kerosene, MIT): the game's clothing and cosmetic catalog as its
src/wardrobe_catalog.inc holds it (with its audit's fixes: names, genders, themes), and the NPC gear its people
wear, from tools/re/wardrobe_audit/*.json. This reads a checkout of it and writes one file, in the format of
wardrobe_data.h's header comment:

    py -3.12 tools/gen_wardrobe_data.py <Kerosene checkout> [--out data/wardrobe.txt]

The order of an NPC piece's alts and of an item's pins is taken from the JSON files, not from the .inc: the .inc
sorts them, and they are best first (Kerosene's tools/re/gen_wardrobe2.py writes sorted(kit_alts)).
"""

from __future__ import annotations

import argparse
import collections
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PACK = 0x44E21C90   # joaat("base"): the pack a catalog piece comes in

# The catalog rows that are not pieces to wear (19): the body item every wardrobe holds (Male, Female; Kerosene's
# wardrobe.cpp isBody), two unnamed pieces in Other, the slots and saved outfits of the game's wardrobe menu, and the
# outfit sets whose real pieces are the story pieces below (Bathrobe, Nightwear, Swimwear, Underwear, Workout Wear).
NOT_WORN = {
    0x28B9713F, 0xF31883A7,                                      # Male, Female
    0x89EFD6A5, 0xC3A5F4C2,                                      # Piece 1, Piece 2
    0x3EAFDE3A, 0x4C28756B, 0x4CD67A87, 0x5B4B9771,              # Outfit Slot 1-4
    0x698933EC, 0x967E0DD5, 0xA518AB0A, 0xB20AC4EE,              # Outfit Slot 5-8
    0x08BD7232, 0x1B501757,                                      # Saved Outfit 1, 2
    0xE3C07CEB, 0x65750FB3, 0x84E508BA, 0x7332AB2E, 0x5A9A00A4,  # the outfit sets
}

# What each category takes the place of on a ped: Kerosene's wardrobe.cpp kParts (the game's MetaPed categories)
# and kPlaces (places on the body: T top, L legs, O outer, V vest, B bra, F feet, S socks, H head; where a piece
# sits, and what it takes the place of: a bra shows over a top, so it replaces it; a top goes over a bra).
PARTS = {
    "T-Shirts & Tops": "tshirts tanktops", "Shirts": "shirts", "Sweatshirts": "sweatshirts",
    "Hoodies": "hoodies sweatshirts", "Jackets & Coats": "jackets coats", "Vests & Gilets": "vests gilets",
    "Bras & Bikini Tops": "bras", "Bodysuits & Swimsuits": "swimsuit lingerie", "Dresses & Jumpsuits": "dress",
    "Coveralls & Unitards": "costume cycling", "Pants": "pants", "Shorts": "shorts cycling", "Skirts": "skirts",
    "Bikini Bottoms & Leggings": "undies", "Leggings": "pants cycling", "Shoes": "shoes boots", "Socks": "socks",
    "Hats & Caps": "hats", "Helmets": "helmets", "Masks": "masks bandanas", "Glasses": "shades goggles",
    "Headphones & Earbuds": "headphones", "Necklaces & Chains": "necklaces neckwear", "Watches": "watches",
    "Bracelets": "bracelets", "Rings": "rings", "Gloves": "gloves",
    "Bags": "backpacks handbags dufflebags bagstraps slings", "Body Armor": "armortorso armorarm armorleg",
    "Piercings & Earrings": "piercings",
}
PLACES = {
    "T-Shirts & Tops": ("T", "T"), "Shirts": ("T", "T"), "Sweatshirts": ("T", "T"), "Hoodies": ("T", "T"),
    "Jackets & Coats": ("O", "O"), "Vests & Gilets": ("V", "V"), "Bras & Bikini Tops": ("B", "BT"),
    "Bodysuits & Swimsuits": ("TLB", "TLB"), "Dresses & Jumpsuits": ("TL", "TL"), "Coveralls & Unitards": ("TL", "TL"),
    "Outfits & Uniforms": ("TLOV", "TLOV"), "Pants": ("L", "L"), "Shorts": ("L", "L"), "Skirts": ("L", "L"),
    "Bikini Bottoms & Leggings": ("L", "L"), "Leggings": ("L", "L"), "Shoes": ("F", "F"), "Socks": ("S", "S"),
    "Hats & Caps": ("H", "H"), "Helmets": ("H", "H"),
}
# A piece that goes into one of the body's layers (Kerosene never takes a body layer off: it leaves a hole).
BODY_LAYERS = {"basetops", "basebottoms", "bodyuppers", "bodylowers"}
# The body an NPC piece was made for (Kerosene's npc_kits.py calls mo1/fo1 "old body", but the models that wear them
# are the XXL ones; mb1/fb1 are the bodybuilders').
BUILDS = {"mr1": "r", "fr1": "r", "mo1": "x", "fo1": "x", "mb1": "b", "fb1": "b"}
OTHER = 30   # the category an extra piece without one is listed in


def name64(text: str) -> int:
    """The game's 64-bit key of a model's name: MurmurHash3 x64 128 (seed 0), its low half (core/model_key.h)."""
    mask = (1 << 64) - 1

    def rotl(x: int, r: int) -> int:
        return ((x << r) | (x >> (64 - r))) & mask

    def fmix(k: int) -> int:
        k ^= k >> 33
        k = (k * 0xFF51AFD7ED558CCD) & mask
        k ^= k >> 33
        k = (k * 0xC4CEB9FE1A85EC53) & mask
        return k ^ (k >> 33)

    data = text.lower().encode("utf-8")
    n = len(data)
    c1, c2 = 0x87C37B91114253D5, 0x4CF5AD432745937F
    h1 = h2 = 0
    for i in range(n // 16):
        k1 = int.from_bytes(data[i * 16:i * 16 + 8], "little")
        k2 = int.from_bytes(data[i * 16 + 8:i * 16 + 16], "little")
        k1 = (rotl((k1 * c1) & mask, 31) * c2) & mask
        h1 ^= k1
        h1 = (((rotl(h1, 27) + h2) & mask) * 5 + 0x52DCE729) & mask
        k2 = (rotl((k2 * c2) & mask, 33) * c1) & mask
        h2 ^= k2
        h2 = (((rotl(h2, 31) + h1) & mask) * 5 + 0x38495AB5) & mask
    tail = data[n // 16 * 16:]
    if len(tail) > 8:
        h2 ^= (rotl((int.from_bytes(tail[8:], "little") * c2) & mask, 33) * c1) & mask
    if tail:
        h1 ^= (rotl((int.from_bytes(tail[:8], "little") * c1) & mask, 31) * c2) & mask
    h1 ^= n
    h2 ^= n
    h1 = (h1 + h2) & mask
    h2 = (h2 + h1) & mask
    h1, h2 = fmix(h1), fmix(h2)
    return (h1 + h2) & mask


def read_catalog(path: str) -> dict:
    """The tables of Kerosene's src/wardrobe_catalog.inc, by name: kCats as tuples, kStr and kThemes as strings,
    the rest as tuples of numbers."""
    tables: dict = collections.defaultdict(list)
    table = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            start = re.match(r"static const .*?(k\w+)\[\] = \{(.*)", line)
            if start:
                table = start.group(1)
                rest = start.group(2)
                if rest.strip().endswith("};"):   # a table on one line (kThemes)
                    tables[table] = [json.loads('"' + s + '"') for s in re.findall(r'"((?:[^"\\]|\\.)*)"', rest)]
                    table = None
                continue
            if line.startswith("};"):
                table = None
                continue
            if table is None:
                continue
            row = line.strip().rstrip(",")
            if not row:
                continue
            if table == "kStr":
                tables[table].append(json.loads(row))
            elif table == "kCats":
                strings = [json.loads('"' + s + '"') for s in re.findall(r'"((?:[^"\\]|\\.)*)"', row)]
                group = int(re.search(r'",\s*(-?\d+)\s*,', row).group(1))
                tables[table].append((strings[0], group, strings[1], strings[2]))
            else:
                tables[table].append(tuple(int(v.rstrip("uUlL"), 0) for v in row.strip("{}").split(",")))
    return tables


def read_peds(path: str) -> list[str]:
    names = []
    if not os.path.exists(path):
        return names
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or "|" not in line:
                continue
            names.append(line.split("|")[1].strip())
    return names


def check_field(text: str, what: str) -> str:
    if "|" in text or "\n" in text or "\r" in text:
        raise SystemExit(f"{what} holds a | or a line break: {text!r}")
    return text


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("kerosene", help="a checkout of https://github.com/ACDevkit/Kerosene")
    parser.add_argument("--out", default=os.path.join(ROOT, "data", "wardrobe.txt"))
    args = parser.parse_args()
    k = args.kerosene
    audit = os.path.join(k, "tools", "re", "wardrobe_audit")

    commit = "unknown"
    try:
        commit = subprocess.run(["git", "-C", k, "rev-parse", "--short", "HEAD"], capture_output=True, text=True,
                                check=True).stdout.strip() or commit
    except (OSError, subprocess.CalledProcessError):
        pass

    inc = read_catalog(os.path.join(k, "src", "wardrobe_catalog.inc"))
    cats, strs, themes = inc["kCats"], inc["kStr"], inc["kThemes"]
    if len(cats) != 43 or len(themes) != 5:
        raise SystemExit(f"unexpected catalog: {len(cats)} categories, {len(themes)} themes")
    with open(os.path.join(audit, "npc_kit_items.json"), encoding="utf-8") as f:
        npc_rows = json.load(f)
    with open(os.path.join(audit, "kit_record_holders.json"), encoding="utf-8") as f:
        holders = json.load(f)
    with open(os.path.join(audit, "kit_pins.json"), encoding="utf-8") as f:
        kit_pins = json.load(f)
    with open(os.path.join(audit, "extra_items.json"), encoding="utf-8") as f:
        extra_items = json.load(f)

    npc = {(int(r["item"], 16), int(r["pack"], 16)): r for r in npc_rows}
    theme_of: dict = collections.defaultdict(set)   # (item, pack or 0, extra) -> themes
    for item, pack, theme, extra in inc["kThemeItems"]:
        theme_of[(item, pack, extra)].add(theme)
    with_of = {(item, pack): (w, wp) for item, pack, w, wp in inc["kKitWith"]}
    catalog_name = {row[0]: strs[row[2]] for row in inc["kItems"]}
    # A story piece's sets: named after the catalog outfit a set is ("89DB5AEC (catalog outfit 7332AB2E)").
    story_sets = {}
    for piece in extra_items.get("story_only_pieces", []):
        names = []
        for outfit_set in piece.get("outfit_sets", []):
            m = re.search(r"catalog outfit ([0-9A-Fa-f]{8})", outfit_set)
            if m and int(m.group(1), 16) in catalog_name:
                names.append(catalog_name[int(m.group(1), 16)])
        story_sets[int(piece["id"], 16)] = sorted(set(names))

    # Garments in the order they first come, each with its pieces; a garment's pieces are all of one source (the kit
    # table and the NPC kits both have a "Helmet 1"), so a list of the catalog's alone has whole garments.
    garments: dict = collections.OrderedDict()
    def garment(category: int, sex: str, build: str, name: str, source: str) -> list:
        key = (category, sex, build, name, source)
        if key not in garments:
            garments[key] = []
        return garments[key]

    counts = collections.Counter()
    seen = set()
    def add(g: list, item: int, pack: int, variant: str, source: str, as_category: str, flags: str, theme: set,
            alts: list, with_piece: str) -> None:
        if (item, pack) in seen:
            counts["twice"] += 1
            return
        seen.add((item, pack))
        g.append("P|%08X|%s|%s|%s|%s|%s|%s|%s|%s" % (
            item, "" if pack == DEFAULT_PACK else "%08X" % pack, check_field(variant, "a variant"), source,
            as_category, flags, "".join(str(t) for t in sorted(theme)), ",".join("%08X" % a for a in alts),
            with_piece))
        counts[source] += 1

    # The catalog, in its order: a garment is one name in one category for one sex, its pieces the colours.
    sex_of = {0: "u", 1: "m", 2: "f"}
    for item, cat, name, variant, gender, _flags, parts in inc["kItems"]:
        if item in NOT_WORN:
            counts["not worn"] += 1
            continue
        text = strs[variant]
        flags = ""
        if gender == 0:
            flags += "U"
        if text == "no name in the game":
            flags += "N"
            text = ""
        g = garment(cat, sex_of.get(gender, "u"), "r", check_field(strs[name], "a name"), "c")
        add(g, item, DEFAULT_PACK, text, "c", "" if parts == cat else str(parts), flags,
            theme_of.get((item, 0, 0), set()), [], "")

    # The pieces outside the catalog: story pieces (1), the kit table's (2), the NPC kits' (4); not the phone cases.
    for item, pack, cat, name, variant, gender, kind in inc["kExtras"]:
        if kind == 3:
            continue
        category = cat if cat >= 0 else OTHER
        sex = "m" if gender == 1 else "f"
        text = strs[variant]
        flags = ""
        alts: list = []
        build = "r"
        if kind == 4:
            row = npc.get((item, pack))
            if row is None:
                raise SystemExit("an NPC piece %08X:%08X is not in npc_kit_items.json" % (item, pack))
            build = BUILDS.get(row["body"], "r")
            text = re.sub(r"^(big|old) body(, )?", "", row["variant"])
            if re.sub(r"^(alt|proxy)", "", row["metaped_category"]) in BODY_LAYERS:
                flags += "L"
            alts = [int(a, 16) for a in row.get("alts", [])]
            source = "n"
        else:
            holder = holders.get("%08X:%08X" % (item, pack))
            if holder:
                alts = [int(holder, 16)]
            if kind == 1:
                sets = story_sets.get(item, [])
                if sets:
                    text = "from the " + (", ".join(sets[:-1]) + " and " + sets[-1] if len(sets) > 1 else sets[0]) + \
                           (" sets" if len(sets) > 1 else " set")
                source = "s"
            else:
                if text.endswith("Left") or text.endswith("Right"):
                    flags += "H"
                source = "k"
        if (item, pack) in with_of:
            w, wp = with_of[(item, pack)]
            with_piece = "%08X:%08X" % (w, wp)
        else:
            with_piece = ""
        g = garment(category, sex, build, check_field(strs[name], "a name"), source)
        add(g, item, pack, text, source, "", flags, theme_of.get((item, pack, 1), set()), alts, with_piece)

    # The pin models, named where a name is known (the director's peds, Kerosene's, the NPC rows' models).
    names = read_peds(os.path.join(ROOT, "data", "peds.txt")) + read_peds(os.path.join(k, "data", "peds.txt"))
    for row in npc_rows:
        names += [m for m in row.get("models", []) if not re.fullmatch(r"[0-9a-fA-F]{16}", m)]
    by_key = {}
    for n in names:
        by_key.setdefault(name64(n), n.lower())
    if by_key.get(0x6B13B6B43F959856) != "player_story000_00":
        raise SystemExit("the model key is not the game's (player_story000_00)")
    pin_index: dict = {}
    pin_lines = []
    pins_lines = []
    for item_hex in sorted(kit_pins, key=lambda h: int(h, 16)):
        numbers = []
        for model_hex in kit_pins[item_hex]:
            model = int(model_hex, 16)
            if model not in pin_index:
                pin_index[model] = len(pin_lines)
                pin_lines.append("M|%d|%s" % (len(pin_lines), by_key.get(model, "0x%016X" % model)))
            numbers.append(str(pin_index[model]))
        pins_lines.append("K|%08X|%s" % (int(item_hex, 16), ",".join(numbers)))
    named = sum(1 for line in pin_lines if not line.split("|")[2].startswith("0x"))

    lines = [
        "# GTA VI's clothing, hair, make-up, tattoos and NPC gear: everything a C Actor can wear (src/core/wardrobe_data.h",
        "# reads it, and its header comment says what each line is). Made by tools/gen_wardrobe_data.py from Kerosene's",
        "# wardrobe data (https://github.com/ACDevkit/Kerosene, commit %s, MIT License, Copyright (c) 2026 ACDevkit and"
        % commit,
        "# the Kerosene contributors): its src/wardrobe_catalog.inc (the game's catalog in build 1.0.2.1, with its",
        "# audit's names, genders and themes) and tools/re/wardrobe_audit (the NPC kits' pieces, the items that hold",
        "# their looks, and the ped models whose kits make them known to the game); see THIRD_PARTY_NOTICES.md. Run the",
        "# generator again rather than editing this by hand.",
        "#   C|category #|key|group (0 clothing, 1 hair & body)|men's title|women's title|MetaPed parts|places|replaces",
        "#   T|theme #|name",
        "#   M|pin #|ped model name, or 0x and 16 hex for one without a known name",
        "#   G|category #|sex m, f, u|build r regular, x XXL, b bodybuilder|garment name",
        "#   P|item|pack (empty: 44E21C90)|variant|source c catalog, s story, k kit table, n NPC kit|as category #|",
        "#     flags U untagged, L body layer, H a display's half pair, N no name in the game|themes|alts best first|with",
        "#   K|item|pin #,pin # best first",
        "# %d categories, %d themes, %d garments, %d catalog pieces, %d story pieces, %d kit table pieces, %d NPC pieces,"
        % (len(cats), len(themes), len(garments), counts["c"], counts["s"], counts["k"], counts["n"]),
        "# %d pin models (%d named), pins for %d items." % (len(pin_lines), named, len(pins_lines)),
    ]
    for i, (key, group, men, women) in enumerate(cats):
        places, replaces = PLACES.get(key, ("", ""))
        lines.append("C|%d|%s|%d|%s|%s|%s|%s|%s" % (i, check_field(key, "a key"), group, check_field(men, "a title"),
                                                    check_field(women, "a title"), PARTS.get(key, ""), places,
                                                    replaces))
    for i, theme in enumerate(themes):
        lines.append("T|%d|%s" % (i, check_field(theme, "a theme")))
    lines += pin_lines
    for (category, sex, build, name, _source), pieces in garments.items():
        lines.append("G|%d|%s|%s|%s" % (category, sex, build, name))
        lines += pieces
    lines += pins_lines

    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    size = os.path.getsize(args.out)
    print(f"{args.out}: {len(lines)} lines, {size} bytes")
    print(f"  {len(cats)} categories, {len(themes)} themes, {len(garments)} garments")
    print(f"  pieces: catalog {counts['c']}, story {counts['s']}, kit table {counts['k']}, NPC {counts['n']}"
          f" ({counts['not worn']} catalog rows not worn, {counts['twice']} twice)")
    print(f"  {len(pin_lines)} pin models ({named} named), pins for {len(pins_lines)} items")
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""parity_compare.py <live.jsonl> <film.jsonl> --live-from <ms> --film-from <ms> [--seconds <s>] [--near <metres>] [--json <file>]

What a film gets wrong of the scene it was recorded from. Both files are written by the plugin's `parity start`
(src/plugin/parity.h): one while the game played the scene, one while the film of it played. --live-from is the clock (`ms`) at
the scene's second 0 in the one, --film-from in the other. Of every moment the two have in common, whoever and whatever was
shown is matched by its model, the nearest first, and what is over is missing or too much.
"""
import argparse
import bisect
import collections
import json
import math
import sys

KINDS = ('people', 'vehicles', 'objects')
FAR = 6.0   # metres: further off than this it is another one


def load(path):
    out = []
    with open(path, encoding='utf-8', errors='replace') as file:
        for line in file:
            try:
                out.append(json.loads(line))
            except ValueError:
                pass   # the last line of a game that ended
    return out


def things(line, kind):
    """The shown ones of a line as dicts."""
    for one in line.get(kind, []):
        if one[5 if kind != 'objects' else 6] == 0:
            continue
        thing = {'number': one[0], 'model': one[1], 'at': tuple(one[2:5])}
        if kind == 'objects':
            thing.update(axes=one[5], of_the_map=one[7], mission=one[8], broken=one[9], on=one[10], on_model=one[11],
                         bone=one[12], weapon=one[13], id=one[14])
        yield thing


def turn_between(a, b):
    """Degrees between two rights/forwards as the lines have them (forward, up), the larger of the two."""
    worst = 0.0
    for k in (0, 3):
        dot = sum(a[k + i] * b[k + i] for i in range(3))
        size = math.sqrt(sum(v * v for v in a[k:k + 3])) * math.sqrt(sum(v * v for v in b[k:k + 3]))
        if size > 1e-6:
            worst = max(worst, math.degrees(math.acos(max(-1.0, min(1.0, dot / size)))))
    return worst


def match(live, film):
    """Pairs of the same model, the nearest first; and who is left of each."""
    by_model = collections.defaultdict(lambda: ([], []))
    for one in live:
        by_model[one['model']][0].append(one)
    for one in film:
        by_model[one['model']][1].append(one)
    pairs, missing, extra = [], [], []
    for left, right in by_model.values():
        ways = sorted((math.dist(a['at'], b['at']), i, j) for i, a in enumerate(left) for j, b in enumerate(right))
        used_a, used_b = set(), set()
        for away, i, j in ways:
            if away > FAR or i in used_a or j in used_b:
                continue
            used_a.add(i)
            used_b.add(j)
            pairs.append((left[i], right[j], away))
        missing += [a for i, a in enumerate(left) if i not in used_a]
        extra += [b for j, b in enumerate(right) if j not in used_b]
    return pairs, missing, extra


def compare(live, film, live_from, film_from, seconds=1e9, near=25.0):
    live = [l for l in live if 0 <= (l['ms'] - live_from) / 1000.0 <= seconds]
    film = [f for f in film if 0 <= (f['ms'] - film_from) / 1000.0 <= seconds]
    if not live or not film:
        return {'moments': 0, 'camera': {}, 'found': []}
    when = [(f['ms'] - film_from) / 1000.0 for f in film]
    seen = {}
    moments, camera = 0, []
    for line in live:
        second = (line['ms'] - live_from) / 1000.0
        i = bisect.bisect_left(when, second)
        i = min((k for k in (i - 1, i) if 0 <= k < len(film)), key=lambda k: abs(when[k] - second))
        if abs(when[i] - second) > 0.25:
            continue
        other = film[i]
        moments += 1
        camera.append(math.dist(line['camera'], other['camera']))
        for kind in KINDS:
            a = [t for t in things(line, kind) if math.dist(t['at'], line['camera']) <= near]
            b = list(things(other, kind))
            pairs, missing, _ = match(a, b)
            _, _, extra = match(list(things(line, kind)), [t for t in b if math.dist(t['at'], line['camera']) <= near])
            for one, twin, away in pairs:
                row = seen.setdefault((kind, 'live', one['number'], one['model']), new_row(kind, one))
                row['seen'] += 1
                row['off'].append(away)
                row['away'].append(math.dist(one['at'], line['camera']))
                if kind == 'objects':
                    row['turn'].append(turn_between(one['axes'], twin['axes']))
                    if one['on'] and (not twin['on'] or twin['bone'] != one['bone']):
                        row['loose'] += 1
            for one in missing:
                row = seen.setdefault((kind, 'live', one['number'], one['model']), new_row(kind, one))
                row['seen'] += 1
                row['missing'] += 1
                row['when'].append(second)
                row['away'].append(math.dist(one['at'], line['camera']))
            for one in extra:
                row = seen.setdefault((kind, 'film', one['number'], one['model']), new_row(kind, one))
                row['seen'] += 1
                row['extra'] += 1
                row['when'].append(second)
                row['away'].append(math.dist(one['at'], line['camera']))
    found = []
    for (kind, side, number, model), row in seen.items():
        off = sorted(row['off'])
        turn = sorted(row['turn'])
        found.append({
            'kind': kind, 'side': side, 'number': number, 'model': model, 'weapon': row['weapon'], 'of_the_map': row['of_the_map'],
            'on_model': row['on_model'], 'bone': row['bone'], 'seen': row['seen'], 'missing': row['missing'], 'extra': row['extra'],
            'loose': row['loose'], 'off': off[len(off) // 2] if off else 0.0, 'off_most': off[-1] if off else 0.0,
            'turn': turn[len(turn) // 2] if turn else 0.0, 'away': min(row['away']), 'when': spans(row['when'])})
    found.sort(key=lambda f: -weight(f, moments))
    camera.sort()
    return {'moments': moments, 'found': found,
            'camera': {'off': camera[len(camera) // 2], 'off_most': camera[-1]} if camera else {}}


def new_row(kind, one):
    return {'seen': 0, 'missing': 0, 'extra': 0, 'loose': 0, 'off': [], 'turn': [], 'away': [], 'when': [],
            'weapon': one.get('weapon', '00000000'), 'of_the_map': one.get('of_the_map', 0), 'on_model': one.get('on_model', ''),
            'bone': one.get('bone', -1)}


def spans(when, gap=1.0):
    out = []
    for second in sorted(when):
        if out and second - out[-1][1] <= gap:
            out[-1][1] = second
        else:
            out.append([second, second])
    return [[round(a, 1), round(b, 1)] for a, b in out[:6]]


def weight(row, moments):
    """How bad: the share of the scene it is wrong for, more the nearer it is to the camera."""
    wrong = row['missing'] + row['extra'] + 0.6 * row['loose']
    present = row['seen'] - row['missing'] - row['extra']
    wrong += present * (min(1.0, row['off'] / 0.5) * 0.8 if row['off'] > 0.03 else 0.0)
    wrong += present * (min(1.0, row['turn'] / 45.0) * 0.4 if row['turn'] > 4.0 else 0.0)
    kind = {'people': 3.0, 'vehicles': 2.0, 'objects': 1.0}[row['kind']]
    return kind * wrong / max(1, moments) * (8.0 / (4.0 + row['away']))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('live')
    parser.add_argument('film')
    parser.add_argument('--live-from', type=float, required=True)
    parser.add_argument('--film-from', type=float, required=True)
    parser.add_argument('--seconds', type=float, default=1e9)
    parser.add_argument('--near', type=float, default=25.0)
    parser.add_argument('--most', type=int, default=40)
    parser.add_argument('--json')
    args = parser.parse_args()
    result = compare(load(args.live), load(args.film), args.live_from, args.film_from, args.seconds, args.near)
    if args.json:
        with open(args.json, 'w', encoding='utf-8') as file:
            json.dump(result, file)
    print(f"{result['moments']} moments in common; the camera {result['camera'].get('off', 0):.2f} m off, at most "
          f"{result['camera'].get('off_most', 0):.2f}")
    for row in result['found'][:args.most]:
        if weight(row, result['moments']) < 0.02:
            break
        what = 'missing' if row['missing'] else 'too much' if row['extra'] else 'loose' if row['loose'] else 'off'
        name = row['model'] + (' weapon ' + row['weapon'] if int(row['weapon'], 16) else '') + (' of the map' if row['of_the_map'] else '')
        print(f"{row['kind'][:-1]:8} {what:8} {name:42} {row['missing'] + row['extra']:4}/{row['seen']:<4} off {row['off']:.2f} m "
              f"(most {row['off_most']:.2f}) turned {row['turn']:.0f} deg, {row['away']:.1f} m from the camera {row['when'][:3]}")
    return 0 if result['moments'] else 1


if __name__ == '__main__':
    sys.exit(main())

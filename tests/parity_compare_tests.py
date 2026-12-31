"""tools/parity_compare.py: what it calls missing, too much, off and loose."""
import importlib.util
import pathlib
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location('parity_compare', HERE.parent / 'tools' / 'parity_compare.py')
parity = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(parity)

UPRIGHT = [0, 1, 0, 0, 0, 1]


def thing(number, model, at, shown=1, on=0, bone=-1, axes=UPRIGHT):
    return [number, model, *at, axes, shown, 0, 1, 0, on, 'aa' if on else '0', bone, '00000000', '0']


def scene(ms, people=(), objects=(), vehicles=(), camera=(0, 0, 0)):
    return {'ms': ms, 'camera': list(camera), 'people': [[n, m, *at, s] for n, m, at, s in people],
            'vehicles': [[n, m, *at, s] for n, m, at, s in vehicles], 'objects': list(objects)}


def run(live, film, **more):
    return parity.compare(live, film, 1000, 5000, **more)


def row(result, model, side='live'):
    return next((r for r in result['found'] if r['model'] == model and r['side'] == side), None)


class ParityCompare(unittest.TestCase):
    def test_the_same_scene_is_the_same(self):
        live = [scene(1000 + 200 * i, [(1, 'jason', (1, 0, 2), 1)], [thing(9, 'bag', (1, 0, 3))]) for i in range(10)]
        film = [scene(5000 + 200 * i, [(71, 'jason', (1, 0, 2), 1)], [thing(99, 'bag', (1, 0, 3))]) for i in range(10)]
        result = run(live, film)
        self.assertEqual(result['moments'], 10)
        for one in result['found']:
            self.assertEqual((one['missing'], one['extra'], one['loose'], round(one['off'], 3)), (0, 0, 0, 0.0))

    def test_what_is_not_there_or_hidden_is_missing(self):
        live = [scene(1000, [], [thing(9, 'bag', (1, 0, 3)), thing(8, 'gun', (0, 0, 3))])]
        film = [scene(5000, [], [thing(99, 'bag', (1, 0, 3), shown=0)])]
        result = run(live, film)
        self.assertEqual(row(result, 'bag')['missing'], 1)
        self.assertEqual(row(result, 'gun')['missing'], 1)

    def test_what_the_scene_had_not_is_too_much(self):
        live = [scene(1000, [], [thing(7, 'barrier', (0, 0, 3), shown=0)])]
        film = [scene(5000, [], [thing(7, 'barrier', (0, 0, 3))])]
        found = row(run(live, film), 'barrier', 'film')
        self.assertEqual((found['extra'], found['missing']), (1, 0))

    def test_two_of_a_model_are_matched_to_the_nearest(self):
        live = [scene(1000, [(1, 'cop', (0, 0, 2), 1), (2, 'cop', (0, 0, 8), 1)])]
        film = [scene(5000, [(6, 'cop', (0, 0, 8.1), 1), (5, 'cop', (0.3, 0, 2), 1)])]
        result = run(live, film)
        off = sorted(round(r['off'], 2) for r in result['found'])
        self.assertEqual(off, [0.1, 0.3])

    def test_a_thing_no_longer_on_its_bone_is_loose(self):
        live = [scene(1000, [], [thing(9, 'gun', (1, 0, 3), on=4, bone=535)])]
        film = [scene(5000, [], [thing(99, 'gun', (1, 0, 3))])]
        self.assertEqual(row(run(live, film), 'gun')['loose'], 1)

    def test_a_turned_thing_is_turned(self):
        live = [scene(1000, [], [thing(9, 'chair', (1, 0, 3))])]
        film = [scene(5000, [], [thing(99, 'chair', (1, 0, 3), axes=[1, 0, 0, 0, 0, 1])])]
        self.assertAlmostEqual(row(run(live, film), 'chair')['turn'], 90.0, places=3)

    def test_what_is_far_from_the_camera_is_not_counted(self):
        live = [scene(1000, [], [thing(9, 'tree', (0, 0, 80))])]
        self.assertIsNone(row(run(live, [scene(5000)]), 'tree'))

    def test_moments_the_film_has_no_look_near_are_left_out(self):
        live = [scene(1000), scene(3000)]
        self.assertEqual(run(live, [scene(5000)])['moments'], 1)


if __name__ == '__main__':
    unittest.main()

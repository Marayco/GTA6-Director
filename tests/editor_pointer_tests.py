"""The editor's pointer work, tried on the editor itself in the UI lab.

Each check starts the lab without a window, has it do what a person does with the mouse and the
keys (its --script), and reads what the film looks like afterwards from the line the lab prints:
the playhead, the keys of the camera in use, how each is eased, and which are picked.

This proves the editor's own code paths with ImGui's real input handling. It does not prove
anything about the game: the lab stands in for it.

    py -3.12 tests/editor_pointer_tests.py

The tests are independent of each other (each lab run is a process of its own, with a fixed time
step a frame), so they run side by side, GTA6_TEST_JOBS at a time (3 when it is not set; the build
passes its -TestJobs on), and what each says is printed in the order of the tests.

Where things are is measured off a shot of the lab at this size and scale (gta6-ui-lab --shot).
When the editor's layout changes, take a new shot and put the numbers below right; the first
checks fail clearly when they are off.
"""

from __future__ import annotations

import json
import math
import os
import subprocess
import sys
import tempfile
import threading
import traceback
import zipfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAB = os.path.join(ROOT, "build", "ui", "gta6-ui-lab.exe")
SIZE = "1551x845"
SCALE = "0.8"

# The outliner's key rows: the middle of the first, and how far apart they are.
ROW_X = 100
ROW_Y = 166
ROW_PITCH = 24
ROW_REMOVE_X = 204          # the row's own remove button
KEYS_HEADER = (60, 142)     # "Keys of Camera 1", which folds the list
# The first camera's track on the timeline: its height, where frame 0 is, and a frame's width.
LANE_Y = 671
LANE_X = 233.6
LANE_FRAME = 2.1753
# The Ease choices on the Camera page, left to right.
EASE_Y = 337
EASE_X = {"smooth": 1312, "ease": 1362, "ease-in": 1399, "ease-out": 1432, "linear": 1474, "hold": 1520}
# Settings > Editor: the number at the end of the row of sizes, and the choice "130%".
SIZE_FIELD = (1028, 124)
SIZE_CHOICE_130 = (934, 124)
# Select your actor: the eye at the right end of the chosen one's name, under six rows of cards.
CATALOG_EYE = "440,472"
# Two places on the road of the stand-in picture, a few metres in front of the camera.
GROUND_A = "700,470"
GROUND_B = "900,520"
# The stand-in's soldier is there four frames after he was asked for: these leave one to spare.
ARRIVE = "wait; wait; wait; wait"
# Enter in Select your actor: the kind chosen goes on to be placed.
SELECT = "enter; enter up"
# The kits of the first kinds the stand-in lists, as the game names them.
KITS = [
    "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random",
    "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random_Flashlight",
    "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random_LowVis",
]

checks = 0
failures = 0
_counting = threading.Lock()
_test = threading.local()


def say(text: str) -> None:
    """A line of the test that runs on this thread, printed with the rest of its lines at its turn."""
    lines = getattr(_test, "lines", None)
    if lines is None:
        print(text)
    else:
        lines.append(text)


def check(name: str, condition) -> None:
    global checks, failures
    with _counting:
        checks += 1
        if not condition:
            failures += 1
    if not condition:
        say(f"FAIL {name}")


def row(index: int) -> str:
    return f"{ROW_X},{ROW_Y + ROW_PITCH * index}"


def at(frame: float) -> str:
    return f"{LANE_X + LANE_FRAME * frame:.1f},{LANE_Y}"


def frame_at(x: float) -> int:
    return round((x - LANE_X) / LANE_FRAME)


def lab(script: str, state: str = "camera", size: str = SIZE, scale: str = SCALE, home: str | None = None, more: tuple = (), pick: str | None = None) -> dict:
    """Runs the lab through a script and returns what it printed. `home`: the editor's home folder, for what is kept in files.
    `pick`: the file chosen where a file of scenes is asked for; none is chosen without it."""
    named_folders = {name: value for name, value in (("GTA6D_HOME", home), ("GTA6D_PICK", pick)) if value}
    with tempfile.TemporaryDirectory() as folder:
        shot = os.path.join(folder, "shot.png")
        done = subprocess.run(
            [LAB, "--size", size, "--scale", scale, "--state", state, "--shot", shot, "--script", script, *more],
            capture_output=True, text=True, timeout=300, encoding="utf-8", env={**os.environ, **named_folders} if named_folders else None)
    if done.returncode != 0:
        say(f"FAIL the lab ended with {done.returncode} for: {script}\n{done.stderr.strip()}")
        return {}
    return json.loads(done.stdout.strip().splitlines()[-1])


# Record's question answered as most tests want it: the editor hidden through the take (record_question.cpp).
HIDE = "run record-hide-director; wait"


def stale() -> bool:
    """True when a source the lab is built from is newer than the lab."""
    built = os.path.getmtime(LAB)
    for folder in ("src/ui", "src/core", "tools/ui-lab"):
        for name in os.listdir(os.path.join(ROOT, folder)):
            if os.path.getmtime(os.path.join(ROOT, folder, name)) > built:
                return True
    return False


def near(value, wanted: int, slack: int = 1) -> bool:
    return isinstance(value, int) and abs(value - wanted) <= slack


def test_the_key_list() -> None:
    # The film of the "camera" state: keys at 0, 150, 330 and 540, the playhead at 240.
    start = lab("wait")
    check("the film starts with four keys", start.get("keys") == [0, 150, 330, 540])
    check("and the playhead between them", start.get("playhead") == 240)
    check("nothing is picked to begin with", start.get("picked") == [])

    one = lab(f"move {row(2)}; down; up")
    check("a click on a key of the list picks it", one.get("picked") == [330])
    check("and goes to the listed key", one.get("playhead") == 330)
    check("and changes nothing in the film", one.get("keys") == [0, 150, 330, 540])

    twice = lab(f"move {row(2)}; down; up; down; up")
    check("a double click on a key goes to it", twice.get("playhead") == 330)

    more = lab(f"move {row(1)}; down; up; ctrl on; move {row(3)}; down; up; ctrl off")
    check("Ctrl+click adds a key to the picked ones", more.get("picked") == [150, 540])
    check("adding to a selection does not seek", more.get("playhead") == 150)

    fewer = lab(f"move {row(1)}; down; up; ctrl on; move {row(3)}; down; up; move {row(1)}; down; up; ctrl off")
    check("Ctrl+click on a picked key lets it go", fewer.get("picked") == [540])

    run = lab(f"move {row(0)}; down; up; shift on; move {row(2)}; down; up; shift off")
    check("Shift+click picks the run from the last one clicked", run.get("picked") == [0, 150, 330])

    swept = lab(f"move {row(1)}; down; move {row(2)}; move {row(3)}; up")
    check("a press dragged down the list picks what it passes", swept.get("picked") == [150, 330, 540])
    check("without moving the playhead", swept.get("playhead") == 240)

    back = lab(f"move {row(1)}; down; move {row(3)}; move {row(2)}; up")
    check("a sweep that comes back lets go of what it left", back.get("picked") == [150, 330])

    removed = lab(f"move {row(1)}; down; move {row(2)}; up; run unkey")
    check("Delete removes the picked keys", removed.get("keys") == [0, 540])
    check("and nothing stays picked", removed.get("picked") == [])

    undone = lab(f"move {row(1)}; down; move {row(2)}; up; run unkey; run undo")
    check("one undo brings them all back", undone.get("keys") == [0, 150, 330, 540])

    button = lab(f"move {row(1)}; down; move {row(2)}; up; move {ROW_REMOVE_X},{ROW_Y + ROW_PITCH * 2}; wait; down; up")
    check("the remove button of a picked row removes the picked keys", button.get("keys") == [0, 540])

    lone = lab(f"move {row(1)}; down; up; move {ROW_REMOVE_X},{ROW_Y + ROW_PITCH * 2}; wait; down; up")
    check("the remove button of a row that is not picked removes that key alone", lone.get("keys") == [0, 150, 540])

    folded = lab(f"move {KEYS_HEADER[0]},{KEYS_HEADER[1]}; down; up; move {row(1)}; down; up")
    check("a folded list has no rows to click", folded.get("picked") == [])


def test_the_timeline() -> None:
    # Drag from the current marker on the ruler. Reverse direction twice,
    # crossing keys on the lane below without picking or moving any of them.
    drag = "move 756,648; down; move 1050,648; move 442,648"
    for script, target in [(drag, 96), (drag + "; move 1104,648", 400)]:
        result = lab(script + "; up; wait")
        check("the ruler follows the last drag position", near(result.get("playhead"), target))
        check("scrubbing leaves all camera keys in place", result.get("keys") == [0, 150, 330, 540])

    one = lab(f"move {at(330)}; down; up")
    check("a click on a key of the track picks it", one.get("picked") == [330])
    check("and seeks to the exact camera frame", one.get("playhead") == 330)

    # A key is caught a few pixels to either side of it, which is a frame or two away.
    beside = lab(f"move {at(152)}; down; up")
    check("a click beside a key picks it", beside.get("picked") == [150])
    check("the playhead snaps to the key, not the mouse", beside.get("playhead") == 150)
    check("and does not move it", beside.get("keys") == [0, 150, 330, 540])

    nudged = lab(f"move {at(152)}; down; move {at(162)}; up")
    check("a key dragged by its side moves as far as the pointer did", (nudged.get("keys") or [0, 0])[1] == 160)

    empty = lab(f"move {at(400)}; down; up")
    check("a click on an empty place of the track brings the playhead there", near(empty.get("playhead"), 400))
    check("and picks nothing", empty.get("picked") == [])

    let_go = lab(f"move {at(330)}; down; up; move {at(400)}; down; up")
    check("which lets go of what was picked", let_go.get("picked") == [])

    swept = lab(f"move {at(100)}; down; move {at(200)}; move {at(400)}; up")
    check("a drag from an empty place picks the keys it passes", swept.get("picked") == [150, 330])
    check("and leaves the playhead alone", swept.get("playhead") == 240)

    left = lab(f"move {at(400)}; down; move {at(300)}; move {at(100)}; up")
    check("to the left as well", left.get("picked") == [150, 330])

    moved = lab(f"move {at(150)}; down; move {at(170)}; move {at(200)}; up")
    keys = moved.get("keys") or []
    check("a drag of a key moves it in time", len(keys) == 4 and near(keys[1], 200) and keys[2:] == [330, 540])
    check("it stays picked where it went", moved.get("picked") == keys[1:2])
    check("and the playhead stays", moved.get("playhead") == 240)

    both = lab(f"move {at(100)}; down; move {at(400)}; up; move {at(330)}; down; move {at(360)}; move {at(380)}; up")
    keys = both.get("keys") or []
    check("a drag of one of several picked keys moves them together",
          len(keys) == 4 and keys[0] == 0 and near(keys[1], 200) and near(keys[2], 380) and keys[3] == 540
          and keys[2] - keys[1] == 180)
    check("and they stay picked", both.get("picked") == keys[1:3])

    undone = lab(f"move {at(100)}; down; move {at(400)}; up; move {at(330)}; down; move {at(360)}; move {at(380)}; up; run undo")
    check("one undo puts them back", undone.get("keys") == [0, 150, 330, 540])

    narrowed = lab(f"move {at(100)}; down; move {at(400)}; up; move {at(330)}; down; up")
    check("a click on one of several picked keys leaves that one picked", narrowed.get("picked") == [330])
    check("and moves nothing", narrowed.get("keys") == [0, 150, 330, 540])

    added = lab(f"move {at(150)}; down; up; ctrl on; move {at(540)}; down; up; ctrl off")
    check("Ctrl+click on the track adds a key", added.get("picked") == [150, 540])

    blocked = lab(f"move {at(150)}; down; move {at(250)}; move {at(330)}; up")
    check("a key is not dropped on another", (blocked.get("keys") or [])[1:3] != [330, 330]
          and len(blocked.get("keys") or []) == 4)


def test_the_ease() -> None:
    held = lab(f"move {at(100)}; down; move {at(400)}; up; move {EASE_X['hold']},{EASE_Y}; down; up")
    check("an ease chosen on the Camera page goes to the picked keys",
          held.get("eases") == ["smooth", "hold", "hold", "smooth"])
    check("and they stay picked", held.get("picked") == [150, 330])

    one = lab(f"move {EASE_X['linear']},{EASE_Y}; down; up", state="onkey")
    check("with nothing picked it goes to the key the playhead stands on",
          one.get("eases") == ["smooth", "linear", "smooth", "smooth"])

    none = lab(f"move {EASE_X['ease']},{EASE_Y}; down; up")
    check("and to no key when the playhead stands on none", none.get("eases") == ["smooth"] * 4)

    undone = lab(f"move {EASE_X['ease-in']},{EASE_Y}; down; up; run undo", state="onkey")
    check("undo takes an ease back", undone.get("eases") == ["smooth"] * 4)

    shown = lab("wait", state="eased")
    check("the film of the eased state", shown.get("eases") == ["smooth", "ease", "hold", "smooth"])


def test_the_editor_size() -> None:
    # Settings > Editor: the number at the end of the row of sizes.
    field = f"move {SIZE_FIELD[0]},{SIZE_FIELD[1]}; down; up"
    typed = lab(f"{field}; type 87; enter; enter up", state="settings-editor")
    check("a size of one's own is typed as a percentage", typed.get("interface_size") == 0.87)

    low = lab(f"{field}; type 20; enter; enter up", state="settings-editor")
    check("a number below the range is brought to its least", low.get("interface_size") == 0.5)

    left = lab(f"{field}; type 87; move 700,450; down; up", state="settings-editor")
    check("a click elsewhere takes the number as well", left.get("interface_size") == 0.87)

    untouched = lab(f"{field}; enter; enter up", state="settings-editor")
    check("a field left as it was changes nothing", untouched.get("interface_size") == 0.9)

    choice = lab(f"move {SIZE_CHOICE_130[0]},{SIZE_CHOICE_130[1]}; down; up", state="settings-editor")
    check("the choices still choose", choice.get("interface_size") == 1.3)


def test_path_overlay_settings() -> None:
    settings = "run settings; wait; wait"
    for state, prefix, item_of in [("actor-walk-keys", "walk-point", actors), ("vehicle-flight", "drive-point", vehicles)]:
        initial = lab(settings, state=state)
        field = named(initial, "settings:path-overlays")
        point = f"{prefix}:{item_of(initial)[0]['id']}:0:0"
        check(f"{prefix} starts hidden with On selected", named(initial, point)[2] == 0)
        left, top, right, bottom = field

        def choose(share: float) -> str:
            return f"move {left + (right - left) * share:.0f},{(top + bottom) / 2:.0f}; down; up; wait"

        always = lab(f"{settings}; {choose(0.42)}", state=state)
        transparent = lab(f"{settings}; {choose(0.84)}", state=state)
        selected = lab(f"{settings}; {choose(0.84)}; {choose(0.10)}", state=state)
        check(f"On always reveals {prefix}", named(always, point)[2] > 0)
        check(f"On always transparent also reveals {prefix}", named(transparent, point)[2] > 0)
        check(f"switching back to On selected hides {prefix}", named(selected, point)[2] == 0)


def test_pause() -> None:
    # Regression: N froze the world and held the film with it.
    going = lab("run pause")
    check("N plays the film and leaves the world running", going.get("playing") is True and going.get("frozen") is False)
    paused = lab("run pause; run pause")
    check("N again pauses it, the world still running", paused.get("playing") is False and paused.get("frozen") is False)
    again = lab("run pause; run pause; run pause")
    check("and a third time plays it on", again.get("playing") is True and again.get("frozen") is False)
    check("resuming normal playback leaves Play Cine available", again.get("cinematic") is False)
    cine = lab("run play; run cinematic")
    check("Play Cine starts the camera path during ordinary playback", cine.get("playing") and cine.get("cinematic"))
    stopped = lab("run cinematic; run cinematic")
    check("Stop Cine exits the cinematic", not stopped.get("playing") and not stopped.get("cinematic"))
    button = lab("run play", state="playing")
    check("the play button pauses a playing film as N does", button.get("playing") is False and button.get("frozen") is False)
    # Freezing the world is a binding of its own, and a film plays through a frozen world.
    frozen = lab("run freeze")
    check("freezing the world starts no film", frozen.get("frozen") is True and frozen.get("playing") is False)
    through = lab("run freeze; run pause")
    check("N plays a film through a frozen world, which stays frozen",
          through.get("frozen") is True and through.get("playing") is True)


def actors(result: dict) -> list:
    return result.get("actors") or []


def feet(actor: dict) -> tuple:
    return (actor.get("x", 0.0), actor.get("y", 0.0), actor.get("z", 0.0))


def apart(a: tuple, b: tuple) -> float:
    return sum((p - q) ** 2 for p, q in zip(a, b)) ** 0.5


def test_the_long_cast_list() -> None:
    # More kinds than Select your actor has cards for (this game's cast is thousands): it is a list with a search.
    start = lab("wait", state="catalog-list")
    total = start.get("catalog_listed")
    check("a long cast opens as a list of them all",
          start.get("catalog") is True and isinstance(total, int) and total > 60)
    some = lab("type extra; wait; wait", state="catalog-list")
    check("typing leaves the ones the word is in", some.get("catalog_listed") == 60 and some.get("catalog_search") == "extra")
    one = lab("type extra 60; wait; wait", state="catalog-list")
    check("every word typed must be there", one.get("catalog_listed") == 1)
    made = lab(f"type extra 60; wait; wait; {SELECT}; {ARRIVE}", state="catalog-list")
    there = actors(made)
    check("Enter selects the one the search left", made.get("catalog") is False and made.get("made") == 1
          and len(there) == 1 and there[0].get("kit") == "Lab/Extras/Extra_60")
    # Regression, 2026-12-15 (seen in the game): opened again, the list still held the last search, and
    # what was typed went after it ("luciaabe": no one by that name).
    again = lab("type extra 60; wait; wait; run catalog-back; wait; run add-actor; wait; wait", state="catalog-list")
    check("opened again, the list is whole and its search is empty",
          again.get("catalog") is True and again.get("catalog_listed") == total and again.get("catalog_search") == "")


def test_starred_people_come_first() -> None:
    # The city's soldiers are starred until
    # the person stars anyone or takes a star away; the starred are listed first, each in the list's order.
    start = lab("wait", state="catalog-list")
    check("the soldiers are starred and listed first",
          start.get("catalog_starred") == 3 and start.get("catalog_first") == "Lab/Extras/Extra_20")
    starred = lab("wait; run catalog-star; wait; wait", state="catalog-list")
    check("starring someone else keeps the soldiers starred and lists them in order",
          starred.get("catalog_starred") == 4 and starred.get("catalog_first") == KITS[0])
    again = lab("wait; run catalog-star; wait; run catalog-star; wait; wait", state="catalog-list")
    check("the star comes off again, the soldiers' stay",
          again.get("catalog_starred") == 3 and again.get("catalog_first") == "Lab/Extras/Extra_20")
    some = lab("type extra 4; wait; wait", state="catalog-list")
    check("the search keeps the starred first among those it leaves",
          some.get("catalog_first") == "Lab/Extras/Extra_40" and some.get("catalog_starred") == 1)


def test_freeze_holds_the_film() -> None:
    start = lab("wait; wait", state="camera")
    freeze = named(start, "timeline-freeze")
    eyes = [box for name, box in (start.get("boxes") or {}).items() if name.startswith("track-visible:")]
    check("Freeze stands at the end of the Tracks' row, over the eyes",
          freeze[2] > freeze[0] and bool(eyes) and freeze[2] >= eyes[0][0] and freeze[3] <= min(e[1] for e in eyes))
    check("the film is not frozen to begin with", start.get("film_frozen") == -1)
    moved = "wait; right; right up; wait; right; right up; wait"
    before = lab(moved, state="camera")
    click = f"wait; move {middle_of(freeze)}; down; up; wait"
    frozen = lab(f"{moved}; {click}", state="camera")
    check("a click freezes it where the playhead was", before.get("playhead", 0) > 0 and
          frozen.get("film_frozen") == float(before.get("playhead", -2)))
    check("and puts the playhead at the start, the film standing",
          frozen.get("playhead") == 0 and frozen.get("playing") is False)
    later = lab(f"{moved}; {click}; right; right up; wait; right; right up; wait", state="camera")
    check("the playhead moves on, the frozen moment stays",
          later.get("playhead", 0) != frozen.get("playhead") and later.get("film_frozen") == frozen.get("film_frozen"))
    again = lab(f"{click}; {click}", state="camera")
    check("a second click lets it go", again.get("film_frozen") == -1)
    # Pressed while the film plays (the "camera" state stands at 240; the lab's film does not move on while a script
    # runs): frozen there, and paused at the start.
    played = lab("run play; wait", state="camera")
    playing = lab(f"run play; wait; wait; wait; move {middle_of(freeze)}; down; up; wait", state="camera")
    check("FAF pressed while the film plays pauses it at the start, frozen where it was",
          played.get("playing") is True and playing.get("playing") is False and playing.get("playhead") == 0 and
          playing.get("film_frozen") == 240.0)


def test_the_pickers_have_filters() -> None:
    # Select your actor shows everyone, the starred, or one group; the city's
    # vehicle picker the tab's vehicles of one of the game's categories.
    start = lab("wait", state="catalog-list")
    check("Select your actor shows everyone at first", start.get("catalog_group") == "" and start.get("catalog_listed", 0) > 60)
    filter_box = box(start, "catalog_filter_at")
    check("its filter stands under the search", filter_box[2] - filter_box[0] > 200 and within(filter_box, box(start, "catalog_at")))
    open_list = f"wait; move {middle_of(filter_box)}; down; up; wait; wait"
    opened = lab(open_list, state="catalog-list")
    soldiers = named(opened, "catalog:group:Military & Coast Guard")
    check("a click opens its list: everyone, the starred and each group",
          soldiers[2] > soldiers[0] and named(opened, "catalog:group:*starred")[2] > 0 and named(opened, "catalog:group:Extras")[2] > 0)
    chosen = lab(f"{open_list}; move {middle_of(soldiers)}; down; up; wait; wait", state="catalog-list")
    check("a group chosen lists its people only",
          chosen.get("catalog_group") == "Military & Coast Guard" and chosen.get("catalog_listed") == 3 and chosen.get("catalog") is True)
    starred = lab(f"{open_list}; move {middle_of(named(opened, 'catalog:group:*starred'))}; down; up; wait; wait", state="catalog-list")
    check("Starred lists the starred only", starred.get("catalog_group") == "*starred" and starred.get("catalog_listed") == 3)
    kept = lab(f"{open_list}; esc; esc up; wait; wait", state="catalog-list")
    check("Esc closes the filter's list, not Select your actor", kept.get("catalog") is True)

    city = lab("wait; wait", state="vehicle-city-picker")
    noted = city.get("boxes") or {}
    check("the city's vehicle picker has a filter", "vehicle:filter" in noted and city.get("vehicle_category") == "")
    cars = city.get("vehicle_listed", 0)
    open_cars = f"wait; move {middle_of(named(city, 'vehicle:filter'))}; down; up; wait; wait"
    listed = lab(open_cars, state="vehicle-city-picker")
    sports = named(listed, "vehicle:category:Sports")
    check("its list has the cars' categories", sports[2] > sports[0] and named(listed, "vehicle:category:Super")[2] > 0)
    narrowed = lab(f"{open_cars}; move {middle_of(sports)}; down; up; wait; wait", state="vehicle-city-picker")
    check("a category chosen lists its vehicles only",
          narrowed.get("vehicle_category") == "Sports" and 0 < narrowed.get("vehicle_listed", 0) < cars and narrowed.get("vehicle_picker") is True)
    boats = lab(f"{open_cars}; move {middle_of(sports)}; down; up; wait; wait; wait; move {middle_of(named(city, 'vehicle:tab:Boats'))}; down; up; "
                "wait; wait", state="vehicle-city-picker")
    check("another tab lists all of its own again", boats.get("vehicle_category") == "" and boats.get("vehicle_listed", 0) > 10)


def test_the_tabs_wear_the_colour_of_the_last_picked() -> None:
    plain = lab("wait; wait", state="catalog-list")
    check("no tint in a film with no actor and no vehicle", plain.get("actor_tab_tint") == -1 and plain.get("vehicle_tab_tint") == -1)
    car = lab("wait; wait", state="vehicle-city")
    check("the Vehicle tab wears the colour of the vehicle its page shows", car.get("vehicle_tab_tint", -1) >= 0)


def test_placing_a_new_actor() -> None:
    # Select your actor is open on its first kind; the stand-in makes the soldiers asked for.
    start = lab("wait", state="catalog")
    check("Select your actor opens on the first kind", start.get("catalog") is True and start.get("chosen") == 0)
    check("with no actor in the film yet", actors(start) == [])

    asked = lab(f"{SELECT}; {ARRIVE}", state="catalog")
    check("selecting a kind asks for its soldier at once", asked.get("made") == 1)
    check("and closes Select your actor", asked.get("catalog") is False)
    there = actors(asked)
    check("he is an actor of the film as soon as he is there", len(there) == 1)
    check("of the kind selected", len(there) == 1 and there[0].get("kit") == KITS[0])
    check("with the soldier made for him", len(there) == 1 and there[0].get("soldier") != "")
    check("and is still being placed", asked.get("placing") is True)

    at_a = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait", state="catalog")
    at_b = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; move {GROUND_B}; wait", state="catalog")
    a, b = actors(at_a), actors(at_b)
    check("he stands where the pointer is on the ground", len(a) == 1 and a[0].get("marked") is True)
    check("and goes where it goes", len(a) == 1 and len(b) == 1 and apart(feet(a[0]), feet(b[0])) > 0.5)
    check("facing the camera", len(b) == 1 and b[0].get("faced") is True)
    check("being placed all the while", at_b.get("placing") is True)

    put = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; move {GROUND_B}; wait; down; up", state="catalog")
    down = actors(put)
    check("a click puts him down where he stands",
          len(down) == 1 and len(b) == 1 and apart(feet(down[0]), feet(b[0])) < 0.001)
    check("and ends the placing", put.get("placing") is False)
    check("as one step", put.get("undo") == "Add actor" and put.get("can_redo") is False)

    undone = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; move {GROUND_B}; wait; down; up; run undo", state="catalog")
    check("that one undo takes away whole", actors(undone) == [] and undone.get("undo") == start.get("undo"))

    third = lab(f"right; right up; right; right up; {SELECT}; {ARRIVE}; move {GROUND_A}; wait; down; up", state="catalog")
    kind = actors(third)
    check("the kind chosen with the arrows is the one made", len(kind) == 1 and kind[0].get("kit") == KITS[2])

    quick = lab(f"{SELECT}; move {GROUND_A}; down; up; {ARRIVE}", state="catalog")
    early = actors(quick)
    check("a click before he is there puts him where the click was",
          len(early) == 1 and len(a) == 1 and apart(feet(early[0]), feet(a[0])) < 0.001)
    check("of the kind selected too", len(early) == 1 and early[0].get("kit") == KITS[0])
    check("and ends the placing", quick.get("placing") is False)

    here = lab(f"run add-actor-here:2; {ARRIVE}; wait", state="makes")
    put_here = actors(here)
    check("an actor added in the middle of the picture is of the kind asked for",
          len(put_here) == 1 and put_here[0].get("kit") == KITS[2] and put_here[0].get("marked") is True)
    check("and is not carried by the pointer", here.get("placing") is False)


def test_giving_a_new_actor_up() -> None:
    start = lab("wait", state="catalog")

    gone = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; esc; esc up", state="catalog")
    check("Esc while he is carried takes him out of the film", actors(gone) == [])
    check("ends the placing", gone.get("placing") is False)
    check("leaves nothing to redo", gone.get("can_redo") is False)
    check("and nothing more to undo than before", gone.get("undo") == start.get("undo"))
    check("his soldier stays the game's", gone.get("made") == 1)

    before = lab(f"{SELECT}; esc; esc up; {ARRIVE}; wait", state="catalog")
    check("Esc before he is there leaves no actor", actors(before) == [] and before.get("placing") is False)
    check("though his soldier was asked for", before.get("made") == 1)
    check("and nothing of it to undo or redo",
          before.get("undo") == start.get("undo") and before.get("can_redo") is False)

    again = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; esc; esc up; run add-actor; wait; {SELECT}; {ARRIVE}; "
                f"move {GROUND_B}; wait; down; up", state="catalog")
    check("the soldier given up is given again to the next actor of his kind",
          again.get("made") == 1 and len(actors(again)) == 1)

    plus = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; run add-actor; wait", state="catalog")
    check("+ while he is carried gives him up as Esc does", actors(plus) == [] and plus.get("placing") is False)

    taken = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait; run undo; wait", state="catalog")
    check("an undo while he is carried ends the placing", actors(taken) == [] and taken.get("placing") is False)

    # An actor carried that Ctrl+Z took away, then more undone, and the next actor carried given up with Esc:
    # what there was to redo when he was picked comes back (2026-12-09 review: the undo's cut of the placing
    # outlived it, and the next actor given up lost the redo).
    redo_camera = lab("run add-camera; wait; run undo; wait", state="catalog")
    cut = lab(f"run add-camera; wait; {SELECT}; {ARRIVE}; move {GROUND_A}; wait; run undo; wait; run undo; wait; "
              f"run add-actor; wait; {SELECT}; {ARRIVE}; move {GROUND_B}; wait; esc; esc up; wait", state="catalog")
    check("the lab has a camera to redo", redo_camera.get("can_redo") is True and redo_camera.get("redo") not in (None, ""))
    check("an actor given up after an undo took the one before away leaves the redo as it was",
          actors(cut) == [] and cut.get("placing") is False and cut.get("can_redo") is True
          and cut.get("redo") == redo_camera.get("redo"))


def test_the_catalogs_eye() -> None:
    start = lab("wait", state="catalog")
    check("the one chosen is not shown in the picture unless asked for",
          start.get("booth") is False and start.get("catalog_preview") is False)

    shown = lab(f"move {CATALOG_EYE}; down; up", state="catalog")
    check("the eye shows him in the picture", shown.get("booth") is True)
    check("and is kept for the next time", shown.get("catalog_preview") is True)
    check("with Select your actor still open", shown.get("catalog") is True)

    hidden = lab(f"move {CATALOG_EYE}; down; up; {ARRIVE}; {ARRIVE}; down; up", state="catalog")
    check("the eye again leaves the picture as it is",
          hidden.get("booth") is False and hidden.get("catalog_preview") is False and hidden.get("catalog") is True)

    kept = lab("wait", state="catalog-preview")
    check("with the eye on, Select your actor opens with him shown",
          kept.get("booth") is True and kept.get("catalog") is True)

    back = lab("esc; esc up", state="catalog-preview")
    check("and the picture is the film's again when it closes",
          back.get("booth") is False and back.get("catalog") is False)


def test_selecting_while_the_game_is_busy() -> None:
    # With the eye on, the stand-in is busy for its first frames, bringing the one chosen into the
    # picture: a kind selected then cannot be asked for at once.
    at_a = lab(f"{SELECT}; {ARRIVE}; move {GROUND_A}; wait", state="catalog")

    waited = lab(f"{SELECT}; {ARRIVE}; {ARRIVE}; wait", state="catalog-preview")
    check("a kind selected while the game is busy is asked for when it is free",
          len(actors(waited)) == 1 and waited.get("placing") is True)
    check("and the one that was shown is the one given", waited.get("made") == 1)

    early = lab(f"{SELECT}; move {GROUND_A}; down; up; {ARRIVE}; {ARRIVE}; wait", state="catalog-preview")
    put, a = actors(early), actors(at_a)
    check("a click before he could be asked for is where he comes to",
          len(put) == 1 and len(a) == 1 and apart(feet(put[0]), feet(a[0])) < 0.001)
    check("and ends the placing", early.get("placing") is False)

    never = lab(f"{SELECT}; esc; esc up; {ARRIVE}; {ARRIVE}; wait", state="catalog-preview")
    check("Esc before he could be asked for leaves no actor", actors(never) == [] and never.get("placing") is False)

    # The game is busy with soldiers of its own for a while (it takes one away that no actor has):
    # + still opens Select your actor, and the kind selected is asked for once the game is free.
    opened = lab("run add-actor; wait", state="makes-busy")
    check("+ opens Select your actor while the game is busy with something of its own", opened.get("catalog") is True)
    later = lab(f"run add-actor; wait; {SELECT}; {ARRIVE}; {ARRIVE}; {ARRIVE}; wait", state="makes-busy")
    check("and the kind selected then is asked for when the game is free",
          len(actors(later)) == 1 and later.get("placing") is True)


def box(result: dict, name: str) -> tuple:
    """A rectangle the lab reported, as (left, top, right, bottom): all zero when it reported none."""
    x, y, w, h = result.get(name) or [0, 0, 0, 0]
    return (x, y, x + w, y + h)


def within(inner: tuple, outer: tuple, slack: float = 0.75) -> bool:
    """Whether a rectangle that has a size lies inside another."""
    return (inner[2] > inner[0] and inner[3] > inner[1] and inner[0] >= outer[0] - slack and inner[1] >= outer[1] - slack
            and inner[2] <= outer[2] + slack and inner[3] <= outer[3] + slack)


def card_in_view(result: dict, column: int, row_from_top: int) -> str:
    """The middle of a card of Select your actor, by its column and its row among those in view."""
    cards, one = box(result, "cards_at"), box(result, "chosen_at")
    wide, high = one[2] - one[0], one[3] - one[1]
    gap = ((cards[2] - cards[0]) - 4 * wide) / 3
    return f"{cards[0] + column * (wide + gap) + wide / 2:.0f},{cards[1] + row_from_top * (high + gap) + high / 2:.0f}"


def rows_in_view(result: dict) -> float:
    cards, one = box(result, "cards_at"), box(result, "chosen_at")
    wide, high = one[2] - one[0], one[3] - one[1]
    if wide <= 0 or high <= 0:
        return 0.0
    gap = ((cards[2] - cards[0]) - 4 * wide) / 3
    return ((cards[3] - cards[1]) + gap) / (high + gap)


def test_the_catalogs_cards() -> None:
    # 22 kinds, four across: six rows. A window with the room shows them all.
    roomy = lab("wait", state="catalog")
    check("with the room for it every row of cards is in view", abs(rows_in_view(roomy) - 6) < 0.05)
    check("above the status line", within(box(roomy, "catalog_at"), (0, 0, 1551, box(roomy, "status_at")[1])))
    last = lab(f"move {card_in_view(roomy, 1, 5)}; down; up", state="catalog")
    check("and a click on the last card chooses the last kind", last.get("chosen") == 21)

    # A small window at a large size of the editor has no room for six rows: the cards scroll.
    small = {"size": "960x540", "scale": "1.0"}
    tight = lab("wait", state="catalog", **small)
    whole, cards = box(tight, "catalog_at"), box(tight, "cards_at")
    status = box(tight, "status_at")
    check("in a small window Select your actor stays above the status line",
          within(whole, (0, 0, 960, status[1])))
    check("its cards inside it", within(cards, whole))
    rows = rows_in_view(tight)
    check("in whole rows, fewer than there are", abs(rows - round(rows)) < 0.05 and 2 <= round(rows) < 6)
    check("the one chosen among them", within(box(tight, "chosen_at"), cards))

    down, up = "arrow-down; arrow-down up", "arrow-up; arrow-up up"
    low = lab("; ".join([down] * 5), state="catalog", **small)
    check("the arrows reach the last row", low.get("chosen") == 20)
    check("which comes into view", within(box(low, "chosen_at"), box(low, "cards_at")))
    high = lab("; ".join([down] * 5 + [up] * 5), state="catalog", **small)
    check("and the first row again", high.get("chosen") == 0 and within(box(high, "chosen_at"), box(high, "cards_at")))

    middle = f"{(cards[0] + cards[2]) / 2:.0f},{(cards[1] + cards[3]) / 2:.0f}"
    lowest = card_in_view(tight, 0, max(0, round(rows) - 1))
    wheeled = lab(f"move {middle}; wheel -20; wait; move {lowest}; down; up", state="catalog", **small)
    check("the wheel brings the last row into view, where a click chooses in it", wheeled.get("chosen") == 20)

    select = f"{whole[2] - 60:.0f},{whole[3] - 28:.0f}"
    picked = lab(f"move {select}; down; up; wait", state="catalog", **small)
    check("Select is under the cards and clear of them", picked.get("catalog") is False and picked.get("made") == 1)
    eye = f"{cards[2] - 11:.0f},{cards[3] + 17:.0f}"
    shown = lab(f"move {eye}; down; up", state="catalog", **small)
    check("and so is the eye", shown.get("booth") is True and shown.get("catalog") is True)

    # Open with room for every row, then the editor is made larger (the window's size or the size
    # in Settings changed): it takes the size it would have opened at.
    grown = lab("scale 1.0; wait; wait", state="catalog", size="960x540", scale="0.7")
    check("it keeps to the room when the editor's size changes while it is open",
          within(box(grown, "catalog_at"), (0, 0, 960, box(grown, "status_at")[1])))
    check("where it would have opened, and as big",
          all(abs(a - b) < 1.5 for a, b in zip(whole, box(grown, "catalog_at")))
          and abs(rows_in_view(grown) - rows) < 0.05)


def test_a_notice_of_the_games() -> None:
    # GTA VI puts a notice over the whole picture now and then ("Couldn't autosave") and stops its scripts,
    # and a film that plays, until a key is pressed. The director answers it; where the person switched that off, a
    # chip over
    # the picture offers to.
    def boxes(result: dict) -> dict:
        return result.get("boxes") or {}

    def rect(result: dict, name: str) -> tuple:
        x, y, w, h = boxes(result).get(name) or [0, 0, 0, 0]
        return (x, y, x + w, y + h)

    plain = lab("wait; wait", state="world")
    check("no chip and no switch where the game shows no such notices",
          "notice:chip" not in boxes(plain) and "notice:switch" not in boxes(plain))

    up = lab("wait; wait", state="world-notice")
    chip, button = rect(up, "notice:chip"), rect(up, "notice:button")
    check("a notice that is up and not answered has its chip over the picture",
          up.get("notice_up") is True and within(chip, box(up, "monitor_at")))
    check("the chip stands in the middle of the picture's width",
          abs((chip[0] + chip[2]) / 2 - (box(up, "monitor_at")[0] + box(up, "monitor_at")[2]) / 2) <= 1.5)
    check("with its button inside it", within(button, chip) and button[2] - button[0] > 40)
    asked = lab(f"wait; move {(button[0] + button[2]) / 2:.0f},{(button[1] + button[3]) / 2:.0f}; down; up; wait; wait",
                state="world-notice")
    check("a click on Answer it asks the game once, and the chip goes with the notice",
          asked.get("notice_asks") == 1 and asked.get("notice_up") is False and "notice:chip" not in boxes(asked))
    check("and the editor says that it was answered", "was answered" in asked.get("said", ""))

    # Answering is on at first: the notice goes without a click, and the editor tells of it once.
    by_itself = lab("wait; wait; wait", state="world-notice-answered")
    check("answered by itself where the person did not switch it off",
          by_itself.get("answer_notices") is True and by_itself.get("notice_up") is False
          and by_itself.get("notice_asks") == 0 and by_itself.get("notices_answered") == 1
          and "notice:chip" not in boxes(by_itself))

    # The switch is on the World page, at its end.
    reach = "move 1400,400; wheel -12; wait; wait"
    page = lab(reach, state="world-notice-answered")
    switch = rect(page, "notice:switch")
    check("the World page has the notices' switch", within(switch, box(page, "properties_at")) and switch[2] - switch[0] > 24)
    off = lab(f"{reach}; move {(switch[0] + switch[2]) / 2:.0f},{(switch[1] + switch[3]) / 2:.0f}; down; up; wait; wait",
              state="world-notice-answered")
    check("a click on it switches answering off, and says so",
          off.get("answer_notices") is False and "left alone" in off.get("said", ""))


def test_going_to_a_place() -> None:
    # The World page has
    # Go to a place right at the top; its window lists the director's presets first, the Military Base the first of them,
    # then the city's places, and a search finds one by its name or its area.
    reach = "wait"
    page = lab(reach, state="world-places")
    button = box(page, "places_button_at")
    check("the World page has Go to a place",
          within(button, box(page, "properties_at")) and button[2] - button[0] > 150)
    check("no button where the host has no places", box(lab(reach, state="world-mission"), "places_button_at")[2] == 0)
    opened = lab(f"{reach}; move {middle_of(button)}; down; up; wait; wait", state="world-places")
    check("a click opens it on the presets, the Military Base first",
          opened.get("places_open") is True and opened.get("places_first") == "Military Base"
          and opened.get("places_listed", 0) > 1400)
    gone = lab(f"{reach}; move {middle_of(button)}; down; up; wait; wait; enter; enter up; wait; wait", state="world-places")
    check("Enter goes to the one chosen, closes the window and says so",
          gone.get("travelled") == "Military Base" and gone.get("places_open") is False
          and "Military Base" in gone.get("said", ""))
    found = lab("run places-open; wait; type coast guard; wait; wait", state="world-places")
    check("the search finds the city's places by name",
          found.get("places_first") == "National Coast Guard" and 0 < found.get("places_listed", 0) < 10)
    starred = lab("run places-open; wait; type coast guard; wait; wait; run places-star; wait; run places-back; wait; "
                  "run places-open; wait; wait", state="world-places")
    check("a starred place comes right after the presets",
          starred.get("places_open") is True and starred.get("places_listed", 0) > 1400
          and starred.get("place_stars") == ["National Coast Guard"])


def test_removing_the_levels_soldiers() -> None:
    # The World page is longer than its panel at this size, and its buttons stand at its end: the
    # wheel brings them up, as a person would (the gate of 2026-12-15 clicked the timeline instead,
    # after the Sky rows had pushed the buttons under the panel's lower edge).
    reach = "move 1400,400; wheel -12; wait; wait"

    def seen(result: dict, name: str) -> bool:
        return within(box(result, name), box(result, "properties_at")) and box(result, name)[2] - box(result, name)[0] > 150

    # A game that cannot take the level's soldiers away has no button for it.
    without = lab(reach, state="world")
    check("no button where the game cannot take them away", box(without, "clear_at")[2] == 0)

    # A game with a mission to hold has that button whether or not its people can be taken away. In
    # GTA VI they cannot, and the button was never drawn there (seen in the game, 2026-12-15).
    check("no mission button where the game has no mission to hold", box(without, "mission_at")[2] == 0)
    mission = lab(reach, state="world-mission")
    hold = box(mission, "mission_at")
    check("the World page has the mission's button without the level's",
          box(mission, "clear_at")[2] == 0 and seen(mission, "mission_at"))
    check("the mission is not held until asked", mission.get("hold_mission") is False)
    held = lab(f"{reach}; move {(hold[0] + hold[2]) / 2:.0f},{(hold[1] + hold[3]) / 2:.0f}; down; up; wait; wait",
               state="world-mission")
    check("a click on it holds the mission, and says so",
          held.get("hold_mission") is True and "mission is held" in held.get("said", ""))

    # The stars from before the editor come back with a recording, unless they are cleared.
    check("no wanted level to clear without stars", named(without, "world:stars-kept")[2] == 0)
    starred = lab(reach, state="world-stars")
    clear = named(starred, "world:stars-kept")
    check("the World page has a button for the stars kept", clear[2] - clear[0] > 150 and starred.get("stars_kept") == 3)
    cleared = lab(f"{reach}; move {(clear[0] + clear[2]) / 2:.0f},{(clear[1] + clear[3]) / 2:.0f}; down; up; wait; wait",
                  state="world-stars")
    check("a click on it clears them, and says so",
          cleared.get("stars_kept") == 0 and "wanted level is cleared" in cleared.get("said", ""))

    # "world-level": the stand-in can, and its level has twelve soldiers.
    shown = lab(reach, state="world-level")
    button = box(shown, "clear_at")
    check("the World page ends with the button, in view after the wheel", seen(shown, "clear_at"))
    check("the level has its soldiers and nothing was asked", shown.get("level_soldiers") == 12 and shown.get("clears") == 0)
    on = f"{(button[0] + button[2]) / 2:.0f},{(button[1] + button[3]) / 2:.0f}"

    once = lab(f"{reach}; move {on}; down; up; wait; wait", state="world-level")
    check("one click takes nobody away: it asks first", once.get("clears") == 0 and once.get("level_soldiers") == 12)

    away = lab(f"{reach}; move {on}; down; up; wait; move {GROUND_A}; wait; move {on}; wait; down; up; wait; wait",
               state="world-level")
    check("the pointer leaving lets go, and the next click asks again", away.get("clears") == 0)

    twice = lab(f"{reach}; move {on}; down; up; wait; down; up; {ARRIVE}; wait; wait", state="world-level")
    check("a second click takes them away", twice.get("clears") == 1 and twice.get("level_soldiers") == 0)
    check("and the editor says how many went", "12 people" in twice.get("said", ""))
    # It is the Calm stage: the second click switches it on.
    check("the stage is calm after the second click", twice.get("calm") is True and once.get("calm") is False)
    stopped = lab(f"{reach}; move {on}; down; up; wait; down; up; {ARRIVE}; wait; wait; down; up; wait; wait", state="world-level")
    check("one click on a calm stage stops it, and asks nothing", stopped.get("calm") is False and stopped.get("clears") == 1
          and "Calm stage is off" in stopped.get("said", ""))

    # Some stay (the stand-in's "world-level-stay": three have no spawner): the editor says so.
    some = lab(f"{reach}; move {on}; down; up; wait; down; up; {ARRIVE}; wait; wait", state="world-level-stay")
    check("soldiers that stay are told of", some.get("level_soldiers") == 3 and "3 people stay" in some.get("said", ""))

    # The game is at work on something else ("world-level-refused"): nothing is asked, and it is said.
    refused = lab(f"{reach}; move {on}; down; up; wait; down; up; {ARRIVE}; wait; wait", state="world-level-refused")
    check("a request the game cannot take is told of, and nobody goes",
          refused.get("level_soldiers") == 12 and "try again" in refused.get("said", ""))
    check("and the stage is not calm", refused.get("calm") is False)

    # Calm switched on without the button (a command, "world-level-calm"): its first clear is the
    # level's soldiers, not ones the mission brought (seen live 2026-12-08: "28 soldiers the mission
    # brought were taken away" right after `stage calm on`).
    commanded = lab(f"{ARRIVE}; wait; wait", state="world-level-calm")
    check("calm by command: the first clear is told of as the level's",
          commanded.get("calm") is True and "12 people of the level were taken away" in commanded.get("said", "")
          and "mission brought" not in commanded.get("said", ""))


def test_the_outfit_choice() -> None:
    def press_on(result: dict, name: str) -> str:
        rect = box(result, name)
        return f"{(rect[0] + rect[2]) / 2:.0f},{(rect[1] + rect[3]) / 2:.0f}"

    def seen(result: dict, name: str) -> bool:
        return within(box(result, name), box(result, "properties_at"))

    # "actor": the stand-in's people have no outfits to choose from, and the page has no choice.
    plain = lab("wait; wait", state="actor")
    check("no outfit choice where the game has none", box(plain, "outfit_at")[2] == 0 and plain.get("outfits") == [0, 0])

    # "actor-outfits": five each. The first actor's page has the list, and nothing else:
    shown = lab("wait; wait", state="actor-outfits")
    check("the Actor page has the outfits' list", seen(shown, "outfit_at"))
    check("and no Previous or Next under it", "outfit_previous_at" not in shown and "outfit_next_at" not in shown)
    check("no actor has an outfit until one is chosen", shown.get("outfits") == [0, 0])
    open_list = f"move {press_on(shown, 'outfit_at')}; down; up; wait; wait"
    listed = lab(open_list, state="actor-outfits")
    own_row, first_row, last_row = (named(listed, f"actor-outfit:{i}") for i in (0, 1, 5))
    check("the list has the game's own and the model's five", own_row[2] > own_row[0] and last_row[1] > first_row[3] > own_row[3]
          and named(listed, "actor-outfit:6")[2] == 0)
    choose_first = f"{open_list}; move {middle_of(first_row)}; down; up; wait; wait"
    once = lab(choose_first, state="actor-outfits")
    check("an outfit chosen from the list is the actor's, in the film", once.get("outfits") == [1, 0])
    check("as a step of its own that can be undone", "outfit" in once.get("undo", ""))
    # With one worn the game's own is not offered any more: the rows are the five outfits.
    again = lab(f"{choose_first}; {open_list}", state="actor-outfits")
    fifth = named(again, "actor-outfit:4")
    check("with one worn the list is the five outfits", fifth[2] > fifth[0] and named(again, "actor-outfit:5")[2] == 0)
    twice = lab(f"{choose_first}; {open_list}; move {middle_of(fifth)}; down; up; wait; wait", state="actor-outfits")
    check("and another chosen after it takes its place", twice.get("outfits") == [5, 0])
    undone = lab(f"{choose_first}; {open_list}; move {middle_of(fifth)}; down; up; wait; run undo; wait; wait", state="actor-outfits")
    check("an undo takes one change back", undone.get("outfits") == [1, 0])

    # "world-outfits": the person's own character has the same choice on the World page, under its
    # switch. The page is longer than its panel at this size: the wheel brings the rows up.
    reach = "move 1400,400; wheel -12; wait; wait"
    without = lab(reach, state="world")
    check("no outfit choice on the World page where the game has none", box(without, "outfit_at")[2] == 0)
    own = lab(reach, state="world-outfits")
    check("the World page has the choice for the person's own character", seen(own, "outfit_at") and own.get("own_outfit") == 0)
    open_own = f"{reach}; move {press_on(own, 'outfit_at')}; down; up; wait; wait"
    own_first = named(lab(open_own, state="world-outfits"), "own-outfit:1")
    worn = lab(f"{open_own}; move {middle_of(own_first)}; down; up; wait; wait", state="world-outfits")
    check("an outfit chosen there puts the person's own character in it, and says so",
          own_first[2] > own_first[0] and worn.get("own_outfit") == 1 and "outfit 1" in worn.get("said", ""))
    check("and no actor's outfit is touched by it", worn.get("outfits") == [])


# The animation browser of "browser-actor": open on 3P/Traversal with A_3P_Vault_High_01 chosen.
# Its two buttons, and Actor 1's row of the timeline under the cameras'.
CLIP_ADD = "609,447"
CLIP_PLAY = "640,447"
ACTOR_LANE_Y = 719


def his_clips(result: dict) -> list:
    return [clip for actor in actors(result) for clip in actor.get("clips", [])]


def clip_rows() -> tuple:
    """The rows of the two vaults in "browser-actor". The chips above them take as many lines as the PC's fonts need."""
    opened = lab("wait; wait", state="browser-actor")
    return tuple(middle_of(named(opened, f"clip:A_3P_Vault_{which}_01")) for which in ("High", "Low"))


def test_the_animation_browser() -> None:
    vault_high, vault_low = clip_rows()
    opened = lab("wait", state="browser-actor")
    check("the browser opens with no clip on his row", opened and his_clips(opened) == [])

    # Dragged out of the list and let go on his row at frame 120: it is his from there, as long as the
    # clip plays (2.07 s, 124 frames at the film's 60).
    to = f"{LANE_X + LANE_FRAME * 120:.1f},{ACTOR_LANE_Y}"
    dropped = lab(f"move {vault_high}; down; move 530,258; move 560,320; move 500,600; move {to}; wait; up; wait; wait",
                  state="browser-actor")
    clips = his_clips(dropped)
    check("a clip dragged onto his row is his", len(clips) == 1 and clips[0]["label"].endswith("/A_3P_Vault_High_01"))
    check("where it was let go, as long as it plays",
          len(clips) == 1 and near(clips[0]["start"], 120) and near(clips[0]["length"], 124))

    # Another chosen, then + : at the playhead (240).
    added = lab(f"move {vault_low}; down; up; wait; move {CLIP_ADD}; down; up; wait; wait", state="browser-actor")
    clips = his_clips(added)
    check("+ puts the chosen clip on his row at the playhead",
          len(clips) == 1 and clips[0]["label"].endswith("/A_3P_Vault_Low_01") and clips[0]["start"] == 240)

    # Play: the actor's soldier plays the chosen clip now, and nothing goes on the timeline.
    played = lab(f"move {CLIP_PLAY}; down; up; wait; wait", state="browser-actor")
    check("Play plays the chosen clip on him", played.get("played", "").endswith("/A_3P_Vault_High_01") and his_clips(played) == [])


def middle_of(rect: tuple) -> str:
    return f"{(rect[0] + rect[2]) / 2:.0f},{(rect[1] + rect[3]) / 2:.0f}"


def along(rect: tuple, t: float) -> str:
    """A point of a slider's well, `t` of the way along it."""
    return f"{rect[0] + (rect[2] - rect[0]) * t:.0f},{(rect[1] + rect[3]) / 2:.0f}"


def first_clip(result: dict) -> dict:
    clips = his_clips(result)
    return clips[0] if clips else {}


def test_a_performances_timing() -> None:
    # "performance-timing": Actor 1's first performance (Front_01: its cue plays 1.5 s; 96 frames on the
    # timeline from 90, the next at 260) is picked, and the Actor page shows how it is performed.
    start = lab("wait", state="performance-timing")
    clip = first_clip(start)
    check("the picked performance plays as the game plays it",
          clip.get("speed") == 1 and clip.get("reverse") is False and clip.get("in") == 0 and clip.get("hold") is False)
    speed, reverse, begins, hold = (box(start, name) for name in ("clip_speed_at", "clip_reverse_at", "clip_in_at", "clip_hold_at"))
    check("its speed, direction, start and freeze frame are on the page, in that order",
          all(r[2] > r[0] for r in (speed, reverse, begins, hold)) and speed[1] < reverse[1] < begins[1] < hold[1])
    check("its rows are on the Actor page", all(r[0] > 1270 for r in (speed, reverse, begins, hold)))

    flipped = lab(f"move {middle_of(reverse)}; down; up; wait; wait", state="performance-timing")
    check("Reverse plays it backward, one undo step", first_clip(flipped).get("reverse") is True
          and flipped.get("undo") == "Reverse performance")

    # Speed: a drag to the slider's left end is the slowest; the whole drag is one undo step.
    left = f"{speed[0] - 30:.0f},{(speed[1] + speed[3]) / 2:.0f}"
    slowest = lab(f"move {along(speed, 0.6)}; down; move {along(speed, 0.3)}; move {left}; wait; up; wait",
                  state="performance-timing")
    check("dragged to the left end it plays at a tenth", first_clip(slowest).get("speed") == 0.1
          and slowest.get("undo") == "Change performance's speed")
    undone = lab(f"move {along(speed, 0.6)}; down; move {along(speed, 0.3)}; move {left}; wait; up; wait; run undo; wait",
                 state="performance-timing")
    check("one undo takes the whole drag back", first_clip(undone).get("speed") == 1)
    # Half speed sits where log2 puts it between a tenth and four times; the slider takes it to 0.5.
    half = (math.log2(0.5) - math.log2(0.1)) / (math.log2(4) - math.log2(0.1))
    halved = lab(f"move {along(speed, 0.6)}; down; move {along(speed, half)}; wait; up; wait", state="performance-timing")
    check("near half speed is half speed", first_clip(halved).get("speed") == 0.5)
    # Fit length: as long as the cue takes once at half speed (180 frames), but no further than the
    # next performance (at 260): 170.
    fitted = lab(f"move {along(speed, 0.6)}; down; move {along(speed, half)}; wait; up; wait; "
                 f"move {middle_of(box(start, 'clip_fit_at'))}; down; up; wait; wait", state="performance-timing")
    check("Fit length makes it as long as its cue at its speed, up to the next one",
          first_clip(fitted).get("length") == 170 and fitted.get("undo") == "Fit performance's length")

    # Starts at: halfway along is halfway through the cue (45 of its 90 60ths).
    later = lab(f"move {along(begins, 0.2)}; down; move {along(begins, 0.5)}; wait; up; wait", state="performance-timing")
    check("Starts at halfway along is halfway into the cue", near(first_clip(later).get("in"), 45, 2))

    frozen = lab(f"move {middle_of(hold)}; down; up; wait; wait", state="performance-timing")
    check("Freeze frame holds it", first_clip(frozen).get("hold") is True and frozen.get("undo") == "Freeze performance")
    check("and the rows stay where they were", box(frozen, "clip_hold_at") == hold)


def test_removing_an_actor_by_its_action() -> None:
    # "Remove this actor", as "Remove this camera": the actor the Actor page shows, by search actions or command
    # (an actor carried across a swap has no undo step that takes him away).
    # "actor-mark": Actor 1 on the Actor page, Actor 2 beside him.
    start = lab("wait", state="actor-mark")
    check("the film has two actors", [a.get("name") for a in actors(start)] == ["Actor 1", "Actor 2"])
    gone = lab("run remove-actor; wait", state="actor-mark")
    check("Remove this actor takes the one the Actor page shows out of the film, one undo step",
          [a.get("name") for a in actors(gone)] == ["Actor 2"] and gone.get("undo") == "Remove Actor 1")
    back = lab("run remove-actor; wait; run undo; wait", state="actor-mark")
    check("and one undo brings him back", [a.get("name") for a in actors(back)] == ["Actor 1", "Actor 2"])
    both = lab("run remove-actor; wait; run remove-actor; wait", state="actor-mark")
    check("again, the page shows the next and that one goes", actors(both) == [] and both.get("undo") == "Remove Actor 2")
    empty = lab("run remove-actor; wait; run remove-actor; wait; run remove-actor; wait", state="actor-mark")
    check("with no actor left it removes nothing more", actors(empty) == [] and empty.get("undo") == "Remove Actor 2")


def in_picture(result: dict, u: float, v: float) -> str:
    """A point of the picture, by how far across and down it is (0 to 1)."""
    left, top, right, bottom = box(result, "monitor_at")
    return f"{left + (right - left) * u:.0f},{top + (bottom - top) * v:.0f}"


def walks(result: dict) -> list:
    """The first actor's walks: start, gait, points and frames of each."""
    found = actors(result)
    return (found[0].get("walks") or []) if found else []


def test_gait_keys() -> None:
    # "actor-walk": Actor 1 with a walk from frame 110, the playhead at 200 (90 frames into it). The diamond before
    # Gait keys the gait there; with keys, a gait
    # chosen at the playhead is keyed there; without, it is the walk's own.
    # Tall: the walk section sits below the fold of the usual window.
    def tall(script: str) -> dict:
        return lab(script, state="actor-walk", size="1551x1300")

    start = tall("wait")
    check("the lab has the walk with no gait keys", len(walks(start)) == 1 and walks(start)[0].get("gait_keys") == [])
    diamond, well = named(start, "walk:gait-key"), named(start, "walk:gait-well")
    check("the Gait row has its diamond, left of its choices", diamond[2] > diamond[0] and diamond[2] <= well[0] + 90)
    x0, x1, y = well[0], well[2], (well[1] + well[3]) / 2

    def at(share: float) -> str:
        return f"{x0 + (x1 - x0) * share:.0f},{y:.0f}"

    plain = tall(f"move {at(0.43)}; down; up; wait")
    check("a gait chosen with no keys is the walk's own", walks(plain)[0].get("gait") == "run" and walks(plain)[0].get("gait_keys") == [])
    keyed = tall(f"move {middle_of(diamond)}; down; up; wait")
    check("the diamond keys the gait at the playhead, 90 frames in",
          walks(keyed)[0].get("gait_keys") == [{"at": 90, "gait": "walk"}] and walks(keyed)[0].get("gait") == "walk")
    crouched = tall(f"move {middle_of(diamond)}; down; up; wait; move {at(0.85)}; down; up; wait")
    check("with a key, a gait chosen is keyed there and the walk's own stays",
          walks(crouched)[0].get("gait_keys") == [{"at": 90, "gait": "crouch"}] and walks(crouched)[0].get("gait") == "walk")
    gone = tall(f"move {middle_of(diamond)}; down; up; wait; move {middle_of(diamond)}; down; up; wait")
    check("the diamond again takes the key away", walks(gone)[0].get("gait_keys") == [])
    undone = tall(f"move {middle_of(diamond)}; down; up; wait; run undo; wait")
    check("and a key is one step of undo", walks(undone)[0].get("gait_keys") == [])
    longer = tall(f"move {middle_of(diamond)}; down; up; wait; move {at(0.85)}; down; up; wait")
    check("a walk that crouches from its middle takes longer", walks(longer)[0].get("frames", 0) > walks(start)[0].get("frames", 0))
    bar_key = named(longer, "walk-gait-key:" + str(actors(longer)[0].get("id")) + ":0:0")
    check("and shows its key as a diamond on its bar", bar_key[2] > bar_key[0])


def test_track_visibility() -> None:
    for state, get_item in (("vehicle-cue", tank_of), ("actor-walk-death", lambda r: actors(r)[0])):
        start = lab("wait", state=state)
        item = get_item(start)
        eye = named(start, f"track-visible:{item['id']}")
        check(f"{state} has a visibility button", eye[2] > eye[0])
        click = f"move {middle_of(eye)}; down; up; wait; wait"
        hidden = lab(click, state=state)
        check(f"{state} hides without seeking or changing keys",
              get_item(hidden) == dict(item, hidden=True) and hidden["playhead"] == start["playhead"])
        if state == "actor-walk-death":
            check("the eye leaves the actor disclosure closed", named(hidden, f"death-row:{item['id']}")[2] == 0)
        check(f"{state} can be shown again", get_item(lab(f"{click}; {click}", state=state)) == item)
        check(f"{state} visibility is undoable", get_item(lab(f"{click}; run undo; wait", state=state)) == item)


def test_shared_actor_dropdown() -> None:
    state = "actor-walk-death"
    start = lab("wait", state=state)
    actor = actors(start)[0]["id"]
    arrow = named(start, f"track-open:{actor}")
    clip = f"death-clip:{actor}:0"
    gait = f"gait-key:{actor}:0:0"
    track = named(start, f"track:{actor}")
    folded = named(start, clip)
    check("one actor arrow controls gait and death rows",
          arrow[2] > arrow[0] and named(start, f"effect-open:{actor}")[2] == 0)
    check("the collapsed actor shows the death clip on the parent track",
          track[1] <= folded[1] < folded[3] <= track[3] and folded[2] > folded[0])
    toggle = f"move {middle_of(arrow)}; down; up; wait; wait"
    opened = lab(toggle, state=state)
    death_row = named(opened, f"death-row:{actor}")
    expanded = named(opened, clip)
    check("the arrow opens both rows and keeps the death timing",
          named(opened, gait)[2] > 0 and death_row[1] <= expanded[1] < expanded[3] <= death_row[3]
          and expanded[::2] == folded[::2])
    closed = lab(f"{toggle}; {toggle}", state=state)
    check("closing both rows returns the clip to the parent",
          named(closed, gait)[2] == named(closed, f"death-row:{actor}")[2] == 0 and named(closed, clip) == folded)
    deleted = lab(f"move {middle_of(folded)}; down; up; wait; key delete; key delete up; wait", state=state)
    check("a folded death clip can be picked independently of the walk",
          not actors(deleted)[0]["clips"] and len(walks(deleted)) == 1)


def test_gait_keys_on_the_timeline() -> None:
    # "actor-walk-keys": Actor 1's walk from frame 110 with a run keyed 90 frames in. The arrow on his track's name
    # opens a row of gait keys under it: a key there is dragged along the walk, given another gait by a right click,
    # taken away by Delete.
    start = lab("wait", state="actor-walk-keys")
    actor = actors(start)[0]
    point = f"walk-point:{actor.get('id')}:0:0"
    check("an unselected actor's path is hidden", named(start, point)[2] == 0)
    track = named(start, f"track:{actor.get('id')}")
    selected = lab(f"move {track[0] + 8:.0f},{(track[1] + track[3]) / 2:.0f}; down; up; wait", state="actor-walk-keys")
    check("selecting the actor reveals the path", named(selected, point)[2] > 0)
    arrow = named(start, "track-open:" + str(actor.get("id")))
    check("his track's name has the arrow", arrow[2] > arrow[0])
    key_box = "gait-key:" + str(actor.get("id")) + ":0:0"
    check("the row is shut to begin with", named(start, key_box)[2] == 0)
    opened = lab(f"move {middle_of(arrow)}; down; up; wait", state="actor-walk-keys")
    key = named(opened, key_box)
    check("the arrow opens it, with the key on it", key[2] > key[0])
    bar_box = "walk-gait-key:" + str(actor.get("id")) + ":0:0"
    closed_marker, open_marker = named(start, bar_box), named(opened, bar_box)
    check("the duplicated marker is smaller with the gait row open",
          0 < open_marker[2] - open_marker[0] < closed_marker[2] - closed_marker[0])
    shut = lab(f"move {middle_of(arrow)}; down; up; wait; move {middle_of(arrow)}; down; up; wait", state="actor-walk-keys")
    check("and shuts it again", named(shut, key_box)[2] == 0)
    open_ = f"move {middle_of(arrow)}; down; up; wait"
    kx, ky = (key[0] + key[2]) / 2, (key[1] + key[3]) / 2
    picked = lab(f"{open_}; move {kx + 3:.0f},{ky:.0f}; down; up; wait", state="actor-walk-keys")
    check("clicking on a gait key takes the playhead to its exact frame",
          picked.get("playhead") == walks(start)[0]["start"] + 90)
    dragged = lab(f"{open_}; move {kx:.0f},{ky:.0f}; down; move {kx + 20:.0f},{ky:.0f}; move {kx + 40:.0f},{ky:.0f}; up; wait",
                  state="actor-walk-keys")
    moved = walks(dragged)[0].get("gait_keys") or [{}]
    check("dragged, it moves along the walk", moved[0].get("at", 0) > 90 and moved[0].get("gait") == "run")
    check("dragging a gait key leaves the playhead where it is", dragged.get("playhead") == start.get("playhead"))
    undone = lab(f"{open_}; move {kx:.0f},{ky:.0f}; down; move {kx + 40:.0f},{ky:.0f}; up; wait; run undo; wait", state="actor-walk-keys")
    check("one undo puts it back", walks(undone)[0].get("gait_keys") == [{"at": 90, "gait": "run"}])
    deleted = lab(f"{open_}; move {kx:.0f},{ky:.0f}; down; up; wait; key delete; key delete up; wait", state="actor-walk-keys")
    check("Delete takes the picked key away", walks(deleted)[0].get("gait_keys") == [])


def test_the_walk_tool() -> None:
    # "actor-mark": Actor 1 stands on a mark a few metres in front of the camera; the Actor page shows him.
    start = lab("wait", state="actor-mark")
    check("the actor has no walk to begin with", walks(start) == [])
    check("the lab says where the picture is", box(start, "monitor_at")[2] > 0)
    a, b, c = in_picture(start, 0.55, 0.80), in_picture(start, 0.72, 0.76), in_picture(start, 0.85, 0.88)
    draw_two = f"run draw-walk; wait; move {a}; down; up; wait; move {b}; down; up; wait"

    plain = lab(f"move {a}; down; up; wait", state="actor-mark")
    check("without the walk tool a click on the ground makes no walk", walks(plain) == [])

    two = lab(draw_two, state="actor-mark")
    drawn = walks(two)
    check("each click on the ground with the walk tool adds a point to one walk",
          len(drawn) == 1 and drawn[0].get("points") == 2 and drawn[0].get("gait") == "walk")
    check("the walk sets off at the playhead", bool(drawn) and drawn[0].get("start") == start.get("playhead"))
    check("and lasts as long as its path takes", bool(drawn) and drawn[0].get("frames", 0) > 1)
    check("the walk is one undo step", two.get("undo") == "Draw walk")
    check("the actor keeps his mark", feet(actors(two)[0]) == feet(actors(start)[0]) if actors(two) else False)

    three = lab(f"{draw_two}; move {c}; down; up; wait", state="actor-mark")
    check("a longer path makes a longer walk",
          bool(drawn) and len(walks(three)) == 1 and walks(three)[0].get("frames", 0) > drawn[0].get("frames", 0))

    run = lab(f"run draw-walk; wait; run toggle-walk-gait; wait; move {a}; down; up; wait; move {b}; down; up; wait",
              state="actor-mark")
    ran = walks(run)
    check("Run makes the walk a run", len(ran) == 1 and ran[0].get("gait") == "run")
    check("a run of the same path is shorter on the timeline",
          bool(drawn) and len(ran) == 1 and 1 <= ran[0].get("frames", 0) < drawn[0].get("frames", 0))
    switched = lab(f"{draw_two}; run toggle-walk-gait; wait", state="actor-mark")
    check("choosing Run while drawing changes the walk drawn",
          len(walks(switched)) == 1 and walks(switched)[0].get("gait") == "run")
    # Crouch: the gait after Run.
    crouched = walks(lab(f"{draw_two}; run toggle-walk-gait; wait; run toggle-walk-gait; wait", state="actor-mark"))
    check("a second turn of the gait crouches him",
          len(crouched) == 1 and crouched[0].get("gait") == "crouch")
    check("a crouched walk lasts as long as its path takes",
          bool(drawn) and len(crouched) == 1 and crouched[0].get("frames", 0) >= drawn[0].get("frames", 0))

    ended = lab(f"run draw-walk; wait; move {a}; down; up; wait; esc; esc up; wait; move {b}; down; up; wait",
                state="actor-mark")
    check("Esc ends the tool, the walk drawn stays, and a click after it adds nothing",
          len(walks(ended)) == 1 and walks(ended)[0].get("points") == 1)
    right = lab(f"run draw-walk; wait; move {a}; down; up; wait; rdown; rup; wait; move {b}; down; up; wait",
                state="actor-mark")
    check("a right click ends it too", len(walks(right)) == 1 and walks(right)[0].get("points") == 1)
    entered = lab(f"run draw-walk; wait; move {a}; down; up; wait; enter; enter up; wait; move {b}; down; up; wait",
                  state="actor-mark")
    check("and Enter", len(walks(entered)) == 1 and walks(entered)[0].get("points") == 1)
    again = lab(f"{draw_two}; esc; esc up; wait; run draw-walk; wait; move {c}; down; up; wait", state="actor-mark")
    check("the tool again draws a second walk, after the first",
          len(walks(again)) == 2 and walks(again)[1].get("start", 0) >= walks(again)[0].get("start", 0) + walks(again)[0].get("frames", 0))

    undone = lab(f"{draw_two}; esc; esc up; wait; run undo; wait", state="actor-mark")
    check("one undo takes the whole walk drawn away", walks(undone) == [])
    # The user's Ctrl+Z of 2026-12-08 while the tool was still drawing: the tool kept the walk's place
    # in his list, read past its end and the game hung.
    mid = lab(f"{draw_two}; run undo; wait; wait", state="actor-mark")
    check("undo while drawing takes the walk away and the editor goes on", bool(mid) and walks(mid) == [])
    fresh = lab(f"{draw_two}; run undo; wait; move {c}; down; up; wait", state="actor-mark")
    check("and the tool's next click starts a new walk", len(walks(fresh)) == 1 and walks(fresh)[0].get("points") == 1)
    redone = lab(f"{draw_two}; run undo; wait; run redo; wait; move {c}; down; up; wait", state="actor-mark")
    check("redo brings the walk back; the next click starts another after it",
          len(walks(redone)) == 2 and walks(redone)[0].get("points") == 2 and walks(redone)[1].get("points") == 1)
    clear = in_picture(start, 0.40, 0.86)   # ground with no walk point on it
    second = lab(f"{draw_two}; esc; esc up; wait; run draw-walk; wait; move {c}; down; up; wait; run undo; wait; "
                 f"move {clear}; down; up; wait", state="actor-mark")
    check("undo of a second walk while drawing it leaves the first as it was",
          len(walks(second)) == 2 and walks(second)[0].get("points") == 2 and walks(second)[1].get("points") == 1)
    # A walk drawn from the start goes before the first one: undone, its place in his list is the other walk's.
    before = lab(f"{draw_two}; esc; esc up; wait; run to-start; wait; run draw-walk; wait; move {clear}; down; up; "
                 f"wait; run undo; wait; move {c}; down; up; wait", state="actor-mark")
    check("undo of a walk drawn before another leaves that other one as it was",
          sorted(w.get("points") for w in walks(before)) == [1, 2])
    deleted = lab(f"{draw_two}; run unkey; wait", state="actor-mark")
    check("Delete while drawing takes the last point back", len(walks(deleted)) == 1 and walks(deleted)[0].get("points") == 1)
    gone = lab(f"{draw_two}; run unkey; wait; run unkey; wait", state="actor-mark")
    check("and again the point before; the last one takes the walk", walks(gone) == [])

    dragged = lab(f"{draw_two}; esc; esc up; wait; move {b}; down; wait; move {c}; wait; up; wait", state="actor-mark")
    check("a point of the picked actor's walk is dragged along the ground",
          len(walks(dragged)) == 1 and walks(dragged)[0].get("points") == 2 and bool(drawn) and
          walks(dragged)[0].get("frames") != drawn[0].get("frames"))
    check("in one undo step", dragged.get("undo") == "Move walk point")

    # Extend adds new points onto the end of a finished walk (tall window so the Walk list is visible).
    tall_start = lab("wait", state="actor-mark", size="1551x1300")
    ta, tb, tc = in_picture(tall_start, 0.55, 0.80), in_picture(tall_start, 0.72, 0.76), in_picture(tall_start, 0.85, 0.88)
    tall_draw_two = f"run draw-walk; wait; move {ta}; down; up; wait; move {tb}; down; up; wait"
    finished_walk = lab(f"{tall_draw_two}; esc; esc up; wait", state="actor-mark", size="1551x1300")
    ext_walk_btn = named(finished_walk, "walk:extend:0")
    check("a walk row has an Extend button", ext_walk_btn[2] > ext_walk_btn[0])
    extended_walk = lab(f"{tall_draw_two}; esc; esc up; wait; move {middle_of(ext_walk_btn)}; down; up; wait; "
                        f"move {tc}; down; up; wait; esc; esc up; wait", state="actor-mark", size="1551x1300")
    check("Extend appends new points to the same walk",
          len(walks(extended_walk)) == 1 and walks(extended_walk)[0].get("points") == 3)

    # From the end of the film the walk makes the film longer: the timeline grows with the path.
    late = lab(f"run to-end; wait; {draw_two}", state="actor-mark")
    late_walks = walks(late)
    check("a walk past the end of the film makes the film long enough for it",
          len(late_walks) == 1 and late.get("length") == late_walks[0].get("start", 0) + late_walks[0].get("frames", 0) and
          late.get("length", 0) > start.get("length", 0))


def test_a_citys_walks() -> None:
    # The city (GTA VI, 2026-12-15): the game walks and runs its people along the path drawn for them, and
    # along a take recorded for them, but has no crouched walk to ask for. The editor offers Walk and Run
    # there, and Record a take.
    def tall(script: str, state: str = "actor-walk-city") -> dict:
        return lab(script, state=state, size="1551x1300")

    start = tall("wait")
    well = named(start, "walk:gait-well")
    check("in the city the walk has its Gait row", well[2] > well[0] and len(walks(start)) == 1 and walks(start)[0].get("gait") == "walk")
    x0, x1, y = well[0], well[2], (well[1] + well[3]) / 2
    # Two choices, half the row each: where Run is among three (43% along) is still Walk, and the row's
    # right end, where Crouch is among three, is Run.
    still = tall(f"move {x0 + (x1 - x0) * 0.43:.0f},{y:.0f}; down; up; wait")
    check("the row is Walk and Run, half each", walks(still)[0].get("gait") == "walk")
    run = tall(f"move {x0 + (x1 - x0) * 0.9:.0f},{y:.0f}; down; up; wait")
    check("its right end is Run: there is no Crouch", walks(run)[0].get("gait") == "run")
    other = tall(f"move {x0 + (x1 - x0) * 0.9:.0f},{y:.0f}; down; up; wait", state="actor-walk")
    check("where the game has a crouched walk that end is Crouch", walks(other)[0].get("gait") == "crouch")
    check("a run of the same path is shorter on the timeline", 1 <= walks(run)[0].get("frames", 0) < walks(start)[0].get("frames", 0))

    # The walk tool's turn of the gait goes from Walk to Run and back.
    mark = lab("wait", state="actor-mark-city")
    a, b = in_picture(mark, 0.55, 0.80), in_picture(mark, 0.72, 0.76)
    draw_two = f"run draw-walk; wait; move {a}; down; up; wait; move {b}; down; up; wait"
    drawn = walks(lab(draw_two, state="actor-mark-city"))
    check("a walk is drawn in the city as anywhere", len(drawn) == 1 and drawn[0].get("points") == 2 and drawn[0].get("gait") == "walk")
    once = walks(lab(f"{draw_two}; run toggle-walk-gait; wait", state="actor-mark-city"))
    check("a turn of the gait makes it a run", len(once) == 1 and once[0].get("gait") == "run")
    twice = walks(lab(f"{draw_two}; run toggle-walk-gait; wait; run toggle-walk-gait; wait", state="actor-mark-city"))
    check("a second turn a walk again, not a crouch", len(twice) == 1 and twice[0].get("gait") == "walk")

    # A take there too (record mode came to the city on 2026-12-15): the button beside Draw a walk, and
    # the action by its name.
    button = box(mark, "record_take_at")
    check("the Actor page has Record a take in the city", button[2] > button[0] and button[3] > button[1])
    him = actors(mark)[0] if actors(mark) else {}
    # The page is longer than its panel at this size: the wheel brings the Walk section's buttons up.
    reach = f"move {middle_of(named(mark, 'weapon'))}; wheel -6; wait; wait"
    button = box(lab(reach, state="actor-mark-city"), "record_take_at")
    clicked = lab(f"{reach}; move {middle_of(button)}; down; up; wait; {HIDE}", state="actor-mark-city")
    check("a click records a take for the actor the page shows", clicked.get("took_for") == him.get("id") and
          len(walks(clicked)) == 1 and walks(clicked)[0].get("take") == "Take 1")
    by_name = lab(f"run record-take; wait; {HIDE}", state="actor-mark-city")
    check("and the action by its name records one", len(walks(by_name)) == 1 and by_name.get("took_for") == him.get("id"))


def lights(result: dict) -> list:
    """The film's lights: what each is, where, and whether the film has it on at the playhead."""
    return result.get("lights") or []


def test_a_citys_lights() -> None:
    # The city (GTA VI, 2026-12-15): the game draws a light where a script asks for one, so the film has
    # lights of its own there. "lights-city-empty": the Light page with none. "lights-city": two of them in
    # front of the camera (-963, 200.9, 177), Light 1 warm and keyed off at 120 and on at 300, Light 2 blue
    # with no keys, the playhead at 200, the page on Light 1.
    empty = lab("wait", state="lights-city-empty")
    flash_click = f"move {middle_of(named(empty, 'light:flash'))}; down; up; wait; wait"
    flashed = lab(flash_click, state="lights-city-empty")
    lamp = (lights(flashed) or [{}])[0]
    cues = lamp.get("keys", [])
    check("camera flash creates one white light with an on and off key",
          lamp.get("colour") == "FFFFFF" and len(cues) == 2 and cues[0][1] == 1 and cues[1][1] == 0)
    check("undo removes the entire flash", not lights(lab(flash_click + "; run undo; wait", state="lights-city-empty")))
    add = named(empty, "light:add")
    check("the Light page offers to add a light", add[2] > add[0] and lights(empty) == [])
    opening = f"move {middle_of(add)}; down; up; wait; wait"
    listed = lab(opening, state="lights-city-empty")
    offered = [named(listed, f"light-preset:{word}") for word in PRESETS]
    check("with the photo mode's six in its order", all(box[2] > box[0] for box in offered)
          and [box[1] for box in offered] == sorted(box[1] for box in offered) and lights(listed) == [])
    added = lab(f"{opening}; move {middle_of(offered[3])}; down; up; wait; wait", state="lights-city-empty")
    one = (lights(added) or [{}])[0]
    check("a click on one adds it", len(lights(added)) == 1 and one.get("kind") == "own" and one.get("name") == "Light 1" and one.get("preset") == "ring")
    check("as the photo mode begins with it", (one.get("bright"), one.get("reach"), one.get("inner"), one.get("cone")) == (0.5, 12.0, 10.0, 80.0)
          and (one.get("hue"), one.get("saturation")) == (197.0, 0.19) and one.get("on") is True and one.get("keys") == [])
    check("in one step of undo", added.get("undo") == "Add light")
    marker = named(added, f"light-marker:{one.get('id')}")
    picture = box(added, "monitor_at")
    check("it stands in the picture, to the left above the middle", picture[0] < marker[0] and marker[2] < centre(picture)[0]
          and picture[1] < marker[1] and marker[3] < centre(picture)[1])
    check("and the editor says which it is", "a Ring Light" in added.get("said", ""))
    by_action = lab("run add-light; wait; wait", state="lights-city")
    check("the action adds a stage light at once, without picking in the picture", len(lights(by_action)) == 3
          and lights(by_action)[-1].get("name") == "Light 3" and lights(by_action)[-1].get("preset") == "stage")

    start = lab("wait", state="lights-city")
    first, second = lights(start)[0], lights(start)[1]
    check("the lab's two lights: one off at the playhead, one on with no keys",
          first.get("on") is False and first.get("keys") == [[120, 0], [300, 1]] and second.get("on") is True and second.get("keys") == [])

    # What it is like: a colour by a click, how bright by a slider whose drag is one step of undo.
    red = lab(f"move {middle_of(named(start, 'light:colour:Red'))}; down; up; wait", state="lights-city")
    check("a click on a colour gives the light that colour", lights(red)[0].get("colour") == "FF3B30" and red.get("undo") == "Light colour")
    check("and the other light keeps its own", lights(red)[1].get("colour") == "2F6BFF")
    bright = named(start, "light:bright")
    drag = f"move {along(bright, 0.3)}; down; move {along(bright, 0.6)}; wait; move {along(bright, 0.8)}; wait; up; wait"
    brighter = lab(drag, state="lights-city")
    check("the slider makes it brighter", abs(lights(brighter)[0].get("bright", 0) - 0.8) < 0.03 and brighter.get("undo") == "Light intensity")
    undone = lab(f"{drag}; run undo; wait", state="lights-city")
    check("and its whole drag is one step of undo", abs(lights(undone)[0].get("bright", 0) - 0.3) < 0.001 and undone.get("redo") == "Light intensity")
    reach = named(start, "light:reach")
    wider = lab(f"move {along(reach, 0.1)}; down; move {along(reach, 0.5)}; wait; up; wait", state="lights-city")
    check("Range is a share of how far it can light at the most", 28 <= lights(wider)[0].get("reach", 0) <= 32
          and wider.get("undo") == "Light range")

    # On and Off at the playhead key it, as a lamp of a level's.
    switch = named(start, "light:switch")
    on = lab(f"move {along(switch, 0.25)}; down; up; wait", state="lights-city")
    check("On at the playhead keys it on there", lights(on)[0].get("keys") == [[120, 0], [200, 1], [300, 1]] and lights(on)[0].get("on") is True)
    second_marker = named(start, "light-marker:" + str(second.get("id")))
    show_second = f"move {middle_of(second_marker)}; down; up; wait; wait"
    shown = lab(show_second, state="lights-city")
    a, b = named(shown, f"light-marker:{first.get('id')}"), named(shown, f"light-marker:{second.get('id')}")
    check("a click on the other light's marker shows that one", (b[2] - b[0]) > (a[2] - a[0]) and lights(shown)[1].get("at") == second.get("at")
          and shown.get("undo") == start.get("undo"))
    off = lab(f"{show_second}; move {along(named(shown, 'light:switch'), 0.75)}; down; up; wait", state="lights-city")
    check("Off keys one that had no keys off from the playhead on", lights(off)[1].get("keys") == [[200, 0]] and lights(off)[1].get("on") is False
          and lights(off)[0].get("keys") == first.get("keys"))

    # Its marker is dragged in the picture: it goes with the pointer and stays as far in front of the camera.
    marker = named(start, f"light-marker:{first.get('id')}")
    cx, cy = centre(marker)
    moved = lab(f"move {cx:.0f},{cy:.0f}; down; move {cx + 60:.0f},{cy - 40:.0f}; wait; move {cx + 120:.0f},{cy - 80:.0f}; wait; up; wait",
                state="lights-city")
    after = centre(named(moved, f"light-marker:{first.get('id')}"))
    check("a drag moves the light with the pointer", screen_apart(after, (cx + 120, cy - 80)) < 2 and moved.get("undo") == "Move light")
    was, now = first.get("at", [0, 0, 0]), lights(moved)[0].get("at", [0, 0, 0])
    check("sideways and up, as far in front of the camera as it was", now[0] - was[0] > 0.5 and now[1] - was[1] > 0.3 and abs(now[2] - was[2]) < 0.15)
    back = lab(f"move {cx:.0f},{cy:.0f}; down; move {cx + 120:.0f},{cy - 80:.0f}; wait; up; wait; run undo; wait", state="lights-city")
    check("and the drag is one step of undo", lights(back)[0].get("at") == was)
    here = lab(f"move {middle_of(named(start, 'light:here'))}; down; up; wait", state="lights-city")
    check("Follow camera puts it at the active lens", lights(here)[0].get("at") == [-963.0, 200.9, 177.0])
    check("following keeps the original switches and starts on", lights(here)[0].get("keys") == [[0, 1], [120, 0], [300, 1]])

    # A level's lamps are still picked in the picture where the game has lamps to take.
    level = lab("run add-light; wait; wait", state="lights-empty")
    check("where the lights are the level's, + still picks one in the picture", lights(level) == [])


def test_focus_pin() -> None:
    def focus(script):
        return lab("wait; wait; wait; " + script, state="look-dof", size="1551x845", scale="0.8")

    start = focus("wait")
    opening = f"move {middle_of(named(start, 'auto-focus'))}; down; up; wait; wait"
    menu = focus(opening)
    select = opening + f"; move {middle_of(named(menu, 'auto-focus:1'))}; down; up; wait; wait; wait"
    pinned = focus(select)
    pin = named(pinned, "focus-pin")
    check("Follow pin puts a handle over the picture", pin[0] > 0 and pin[1] > 0)
    drag = select + f"; move {middle_of(pin)}; down; move 580,280; move 463,301; up; wait; wait"
    moved = named(focus(drag), "focus-pin")
    check("the pin follows the drag", moved[0] < 463 < moved[2] and moved[1] < 301 < moved[3])
    check("one undo restores the pin", named(focus(drag + "; run undo; wait"), "focus-pin") == pin)
    check("the aperture and tracking fields align", named(pinned, "lens-stop")[0] == named(pinned, "auto-focus")[0])


def test_the_aperture_slider() -> None:
    settled = "wait; wait; wait"
    start = lab(settled, state="look-dof")
    x0, y0, x1, y1 = named(start, "lens-stop")
    y, middle = round((y0 + y1) / 2), round((x0 + x1) / 2)
    slid = lab(f"{settled}; move {round(x0 + 12)},{y}; down; move {middle},{y}; up; wait; wait", state="look-dof")
    # Halfway from f/0.7 to f/22 by stops is f/3.9, and a blur of 1 is f/1.4.
    check("halfway along the aperture is f/3.9", abs(1.4 / slid["dof_blur"] - 3.92) < 0.06)
    check("and the shot has it", abs(slid["blur_amount"] - slid["dof_blur"]) < 0.001)
    wide = lab(f"{settled}; move {middle},{y}; down; move {round(x0 - 30)},{y}; up; wait; wait", state="look-dof")
    check("its left end is the most blur there is", abs(wide["dof_blur"] - 2) < 0.001)
    back = lab(f"{settled}; move {round(x0 + 12)},{y}; down; move {middle},{y}; move {round(x1 - 9)},{y}; up; wait; run undo; wait",
               state="look-dof")
    check("one undo takes back the whole slide", abs(back["blur_amount"] - start["blur_amount"]) < 0.001)


def test_the_diagnostic() -> None:
    with tempfile.TemporaryDirectory() as home:
        saved = lab("wait; run save-diagnostic; wait; wait; wait; wait", home=home)
        at = saved.get("diagnostic", "")
        check("a diagnostic is saved beside the films",
              os.path.dirname(at) == os.path.join(home, "Diagnostics") and os.path.isdir(os.path.dirname(at)) and at.endswith(".zip"))
        check("and the editor says where", "The diagnostic is saved" in saved.get("said", "") and "Diagnostics" in saved.get("said", ""))
        asked = subprocess.run([LAB, "--state", "no-launcher", "--shot", os.path.join(home, "shot.png"), "--script", "wait; run save-diagnostic; wait"],
                               capture_output=True, text=True, timeout=300, encoding="utf-8", env={**os.environ, "GTA6D_HOME": home})
        check("where the launcher's scripts are not there it is not offered",
              asked.returncode == 2 and "not an action of the editor: save-diagnostic" in asked.stderr)
        check("and the rest of the editor is", lab("wait; run shortcuts; wait", state="no-launcher", home=home) != {})


def test_the_focus_view() -> None:
    # The lens is on and the shot does not say so ("look-dof-city"), as with focus keys alone: the row was missing, the
    # action said the lens was off, and the window was a row short, so its last switch was cut in half (found by
    # reading, 2026-12-21).
    settled = "wait; wait; wait"
    start = lab(settled, state="look-dof-city")
    window = named(start, "effect-window:Depth of field")
    shows, bokeh = named(start, "look:show-focus"), named(start, "look:depth-bokeh")
    check("the lens's window has the focus view's switch", window[0] < shows[0] < shows[2] < window[2])
    check("and all of its rows are inside it", 0 < shows[3] < bokeh[1] and bokeh[3] + 4 <= window[3])
    clicked = lab(f"{settled}; move {middle_of(shows)}; down; up; wait", state="look-dof-city")
    check("a click shows the focus", start.get("focus_shown") is False and clicked.get("focus_shown") is True)
    again = lab(f"{settled}; run show-focus; wait; run show-focus; wait", state="look-dof-city")
    once = lab(f"{settled}; run show-focus; wait", state="look-dof-city")
    check("so does its action, and a second one stops it", once.get("focus_shown") is True and again.get("focus_shown") is False)
    check("which does not call the lens off while it is on", "Depth of field is off" not in once.get("said", ""))
    off = lab("wait; run show-focus; wait", state="look-city")
    check("with the lens off it says so, and the page has no switch for it",
          "Depth of field is off" in off.get("said", "") and named(off, "look:show-focus")[2] == 0)
    wide = lab(f"{settled}; move {middle_of(bokeh)}; down; up; wait; wait", state="look-dof-city")
    check("with depth bokeh on the window has room for its rows too",
          named(wide, "bokeh-shape")[3] + 60 < named(wide, "effect-window:Depth of field")[3])
    key_it = f"{settled}; {click(middle_of(named(start, 'look:key:dof-blur')))}; wait"
    reset = click(middle_of(named(start, "effect-reset:Depth of field")))
    keyed, gone = lab(key_it, state="look-dof-city"), lab(f"{key_it}; {reset}; wait", state="look-dof-city")
    check("the window's Reset takes the keys away", len(look_keys(keyed, "dof-blur")) == 1 and look_keys(gone, "dof-blur") == [])
    check("and one undo brings them back", look_keys(lab(f"{key_it}; {reset}; wait; run undo; wait", state="look-dof-city"), "dof-blur")
          == look_keys(keyed, "dof-blur"))


def test_a_citys_look() -> None:
    # The city (GTA VI, 2026-12-15): the Look page's vignette, grain and the rest are the editor's own pass
    # over the game's picture, so a preset sets what the pass adds, starting from nothing added. Where the
    # look is the game's own ("look"), the presets are the game's as before.
    start = lab("wait", state="look-city")
    film, natural, game = (named(start, f"look:preset:{name}") for name in ("Film", "Natural", "Game"))
    check("the Look page has its three presets", all(b[2] > b[0] and b[3] > b[1] for b in (film, natural, game)))
    filmed = lab(f"move {middle_of(film)}; down; up; wait", state="look-city").get("look") or {}
    check("Film adds a vignette and a fine grain, a little softer",
          filmed.get("vignette") == 1 and abs(filmed.get("vignette_amount", 0) - 0.9) < 0.001 and filmed.get("grain") == 1
          and filmed.get("grain_amount") == 3 and filmed.get("grain_size") == 1.5 and abs(filmed.get("sharpness", 0) - 0.8) < 0.001)
    plain = lab(f"move {middle_of(natural)}; down; up; wait", state="look-city").get("look") or {}
    check("Natural a light vignette and nothing else", plain.get("vignette") == 1 and abs(plain.get("vignette_amount", 0) - 0.5) < 0.001
          and plain.get("grain") == (start.get("look") or {}).get("grain") and plain.get("sharpness") == (start.get("look") or {}).get("sharpness"))
    back = lab(f"move {middle_of(film)}; down; up; wait; move {middle_of(game)}; down; up; wait", state="look-city").get("look")
    check("Game takes it all away again", back == start.get("look"))
    theirs = lab(f"move {middle_of(named(lab('wait', state='look'), 'look:preset:Film'))}; down; up; wait", state="look").get("look") or {}
    check("where the look is the game's own, Film is the game's as before",
          abs(theirs.get("vignette_amount", 0) - 0.6) < 0.001 and abs(theirs.get("sharpness", 0) - 0.3) < 0.001 and theirs.get("tone") == 3)


def test_the_time_of_day() -> None:
    # "world": the clock at 14:00, no keys. The slider sets the film's hour as one step of undo; its diamond keys it, and from
    # then on what is set is keyed at the playhead. "world-hours": 17:15 at 0, 19:00 at 200, 6:30 at 420, the playhead at 240.
    start = lab("wait", state="world")
    well, mark, sunset = named(start, "world:hour"), named(start, "look:key:hour"), named(start, "world:moment:Sunset")
    check("the World page has the hour, its diamond and the light of a day by name", well[2] > well[0] and mark[2] > mark[0]
          and all(named(start, f"world:moment:{name}")[2] > 0 for name in ("Sunrise", "Golden hour", "Sunset", "Blue hour", "Night")))
    drag = f"move {along(well, 0.2)}; down; move {along(well, 0.4)}; wait; move {along(well, 0.75)}; wait; up; wait"
    evening = lab(drag, state="world")
    check("the slider sets the film's hour", abs(evening.get("hour", 0) - 18) < 0.5 and evening.get("film_hour") == evening.get("hour")
          and evening.get("undo") == "Time of day" and look_keys(evening, "hour") == [])
    undone = lab(f"{drag}; run undo; wait", state="world")
    check("its whole drag is one step of undo, back to the hour it was", undone.get("hour") == 14 and undone.get("redo") == "Time of day"
          and undone.get("undo") == start.get("undo"))
    again = lab(f"{drag}; run undo; wait; run redo; wait", state="world")
    check("and redo brings it again", again.get("hour") == evening.get("hour"))
    click = f"move {middle_of(sunset)}; down; up; wait"
    set_at = lab(click, state="world")
    check("Sunset is a quarter past six in the evening, one step of undo", set_at.get("hour") == 18.25 and set_at.get("undo") == "Time of day"
          and lab(f"{click}; run undo; wait", state="world").get("hour") == 14)
    here = start.get("playhead")
    keyed = lab(f"move {middle_of(mark)}; down; up; wait", state="world")
    check("the diamond keys the hour at the playhead", look_keys(keyed, "hour") == [[here, 14.0]] and keyed.get("undo") == "Key Time of day")
    then = lab(f"move {middle_of(mark)}; down; up; wait; {click}", state="world")
    check("with a key the light of a day is keyed, and the film's own hour stays", look_keys(then, "hour") == [[here, 18.25]]
          and then.get("film_hour") == start.get("film_hour"))

    hours = lab("wait", state="world-hours")
    check("the hour goes on over midnight between two keys", 20 <= hours.get("hour", 0) < 21)
    row = named(hours, "look-keys:hour")
    check("the hours have a row on the timeline", row[2] > row[0] and named(hours, "look-key:hour:2")[2] > 0)
    shown = lab(f"run page-look; wait; move {row[0] + 60:.0f},{(row[1] + row[3]) / 2:.0f}; down; up; wait", state="world-hours")
    check("a click on its name shows the World page", named(shown, "world:hour")[2] > 0)
    mark = named(hours, "look:key:hour")
    between = lab(f"move {middle_of(mark)}; down; up; wait", state="world-hours")
    check("a key put between two keeps the hour it is", len(look_keys(between, "hour")) == 4 and abs(look_keys(between, "hour")[2][1] - hours.get("hour", 0)) < 0.01)
    menu = lab(f"move {middle_of(mark)}; rdown; rup; wait; wait", state="world-hours")
    clear = named(menu, "look:key-menu:clear:hour")
    cleared = lab(f"move {middle_of(mark)}; rdown; rup; wait; wait; move {middle_of(clear)}; down; up; wait", state="world-hours")
    check("its keys taken away, it stays the hour it is", look_keys(cleared, "hour") == [] and abs(cleared.get("hour", 0) - hours.get("hour", 0)) < 0.01)
    back = lab(f"move {middle_of(mark)}; rdown; rup; wait; wait; move {middle_of(clear)}; down; up; wait; run undo; wait", state="world-hours")
    check("one undo brings them all back", look_keys(back, "hour") == look_keys(hours, "hour"))


def test_a_films_lut() -> None:
    # "look-lut": a film with a LUT, its strength keyed from none at 0 to all of it at 300, the playhead at 240.
    without = lab("wait", state="look-city", size="1920x1080")
    check("the Look page offers to load a LUT, and has no strength for none", named(without, "look:lut")[2] > 0
          and named(without, "look:value:lut")[2] == 0 and without.get("lut") == "")
    start = lab("wait", state="look-lut", size="1920x1080")
    check("with one it has its strength, keyed", start.get("lut") == "Warm evening.cube" and named(start, "look:value:lut")[2] > 0
          and [key[0] for key in look_keys(start, "lut")] == [0, 300] and named(start, "look-keys:lut")[2] > 0)
    away = f"move {middle_of(named(start, 'look:lut:remove'))}; down; up; wait"
    gone = lab(away, state="look-lut", size="1920x1080")
    check("the cross takes it out, as a step of undo", gone.get("lut") == "" and gone.get("undo") == "Remove LUT"
          and lab(f"{away}; run undo; wait", state="look-lut", size="1920x1080").get("lut") == "Warm evening.cube")
    plain = lab(f"move {middle_of(named(start, 'look:preset:Game'))}; down; up; wait", state="look-lut", size="1920x1080")
    check("the game's own look has none, nor keys of its strength", plain.get("lut") == "" and look_keys(plain, "lut") == [])
    for name, button in (("the preset", "look:preset:Game"), ("the section's Reset", "section-reset:Picture")):
        gone = lab(f"{click(middle_of(named(start, button)))}; wait", state="look-lut", size="1920x1080")
        back = lab(f"{click(middle_of(named(start, button)))}; wait; run undo; wait", state="look-lut", size="1920x1080")
        check(f"{name} takes both away", gone.get("lut") == "" and look_keys(gone, "lut") == [])
        check(f"{name}: one undo brings both back", back.get("lut") == "Warm evening.cube" and look_keys(back, "lut") == look_keys(start, "lut")
              and back.get("undo") == start.get("undo"))
    missing = lab("wait", state="look-lut-missing", size="1920x1080")
    gap = lambda result: named(result, "look:value:lut")[1] - named(result, "look:lut")[3]
    check("a film whose LUT is not there says so under it", gap(missing) > gap(start) + 10)


def test_a_luts_copy_beside_the_film() -> None:
    def put(file: str, film: str) -> dict:
        done = subprocess.run([LAB, "--put-lut", file, film], capture_output=True, text=True, timeout=60)
        return json.loads(done.stdout) if done.returncode == 0 else {}

    points = "".join(f"{r} {g} {b}\n" for b in (0, 1) for g in (0, 1) for r in (0, 1))
    with tempfile.TemporaryDirectory() as folder:
        def cube(name: str, text: str) -> str:
            path = os.path.join(folder, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="ascii", newline="") as out:
                out.write(text)
            return path
        film = os.path.join(folder, "films", "one.gta6film")
        os.makedirs(os.path.dirname(film))
        mine = cube("a/Dusk.cube", "LUT_3D_SIZE 2\n" + points)
        first = put(mine, film)
        copy = os.path.join(folder, "films", "LUTs", "Dusk.cube")
        with open(mine, "rb") as a:
            same = os.path.exists(copy) and open(copy, "rb").read() == a.read()
        check("a LUT is copied into a LUTs folder beside the film", first.get("ok") is True and first.get("name") == "Dusk.cube" and same)
        check("the same file again is the same copy", put(mine, film).get("name") == "Dusk.cube" and len(os.listdir(os.path.dirname(copy))) == 1)
        other = cube("b/Dusk.cube", "LUT_3D_SIZE 2\nDOMAIN_MAX 2 2 2\n" + points)
        check("another one of that name gets a number", put(other, film).get("name") == "Dusk 2.cube" and len(os.listdir(os.path.dirname(copy))) == 2)
        flat, cut = put(cube("c/Flat.cube", "LUT_1D_SIZE 2\n0 0 0\n1 1 1\n"), film), put(cube("c/Cut.cube", "LUT_3D_SIZE 3\n" + points), film)
        check("a 1D LUT and one cut short are refused in words and not copied", flat.get("ok") is False and "1D" in flat.get("error", "")
              and cut.get("ok") is False and len(cut.get("error", "")) > 10 and len(os.listdir(os.path.dirname(copy))) == 2)


PRESETS = ("stage", "reflector", "flash", "ring", "softbox", "bulb")


def test_the_photo_modes_rows() -> None:
    # The top of the Light page is the photo mode's Lighting menu: its rows, in its order, those a preset does not have left out.
    size = "1920x1080"
    beam, sheet = ("inner", "outer"), ("rotate", "size")
    rows = ("preset", "visible", "rotate", "bright", "size", "inner", "outer", "reach", "hue", "saturation")
    for word in PRESETS:
        shown = lab("wait", state=f"lighting-{word}", size=size)
        left_out = sheet if word in ("stage", "flash", "ring") else beam if word in ("reflector", "softbox") else beam + sheet
        there = [row for row in rows if named(shown, f"light:{row}")[2] > 0]
        tops = [named(shown, f"light:{row}")[1] for row in there]
        check(f"the rows of a {word}", there == [row for row in rows if row not in left_out] and tops == sorted(tops))
        check("and what is the editor's own is under them", named(shown, "light:colour:White")[1] > tops[-1] and named(shown, "light:mode")[2] == 0)
    start = lab("wait", state="lighting-stage", size=size)
    one = lambda result: (lights(result) or [{}])[0]
    # Through all six and round again, with one value changed on the way.
    onward = f"move {middle_of(named(start, 'light:preset:next'))}; " + "down; up; wait; " * 6
    check("next goes round", one(lab(onward, state="lighting-stage", size=size)) == one(start))
    before = lab(f"move {middle_of(named(start, 'light:preset:previous'))}; down; up; wait", state="lighting-stage", size=size)
    check("previous goes the other way", one(before).get("preset") == "bulb" and before.get("undo") == "Light preset")
    intensity = named(start, "light:bright")
    changed = lab(f"move {along(intensity, 0.8)}; down; up; wait; {onward}", state="lighting-stage", size=size)
    check("a value that was changed stays", abs(one(changed).get("bright", 0) - 0.8) < 0.02 and one(changed).get("inner") == 20)
    opening = f"move {middle_of(named(start, 'light:preset'))}; down; up; wait; wait"
    listed = lab(opening, state="lighting-stage", size=size)
    sheeted = lab(f"{opening}; move {middle_of(named(listed, 'light-preset:softbox'))}; down; up; wait; wait", state="lighting-stage", size=size)
    check("the name opens the list", one(sheeted).get("preset") == "softbox" and one(sheeted).get("size") == [0.75, 0.75] and one(sheeted).get("turn") == one(start).get("turn"))
    # Hue and saturation: one colour, neither moving the other.
    hue, saturation = named(start, "light:hue"), named(start, "light:saturation")
    painted = lab(f"move {along(saturation, 0.3)}; down; up; wait; move {along(hue, 0.5)}; down; up; wait; move {along(saturation, 0.01)}; down; "
                  f"move {along(saturation, 0.0)}; wait; up; wait", state="lighting-stage", size=size)
    check("a colour without saturation is white and keeps its hue", one(painted).get("colour") == "FFFFFF" and abs(one(painted).get("hue", 0) - 180) < 3)
    keyed = lab(f"move {middle_of(named(start, 'light:key:saturation'))}; down; up; wait; move {along(hue, 0.5)}; down; up; wait", state="lighting-stage", size=size)
    check("they are keyed together", [key[0] for key in one(keyed).get("colour_keys", [])] == [200] and one(keyed).get("colour") == one(start).get("colour")
          and one(keyed).get("now", {}).get("colour") != one(start).get("colour"))
    # Visibility: off for the whole film without keys, a key at the playhead with some.
    switch = middle_of(named(start, "light:visible"))
    off = lab(f"move {switch}; down; up; wait", state="lighting-stage", size=size)
    check("Visibility switches it off", one(off).get("hidden") is True and one(off).get("on") is False and one(off).get("keys") == [])
    again = lab(f"move {switch}; down; up; wait; down; up; wait", state="lighting-stage", size=size)
    check("and on again", one(again).get("hidden") is False and one(again).get("on") is True and one(again).get("keys") == [])
    shown = lab(f"move {switch}; down; up; wait; move {along(named(off, 'light:switch'), 0.25)}; down; up; wait", state="lighting-stage", size=size)
    check("On at the playhead turns it on from there", one(shown).get("on") is True and one(shown).get("keys") == [[0, 0], [200, 1]] and shown.get("undo") == "Light on")
    city = lab("wait", state="lights-city", size=size)
    on = lab(f"move {middle_of(named(city, 'light:visible'))}; down; up; wait", state="lights-city", size=size)
    check("one with keys is keyed", one(on).get("keys") == [[120, 0], [200, 1], [300, 1]])
    bulb, missing = lab("wait", state="lighting-bulb", size=size), lab("wait", state="lighting-missing", size=size)
    check("a preset the game does not have says so", named(missing, "light:snap")[1] > named(bulb, "light:snap")[1] + 20 and one(missing) == one(bulb))
    mode = lab("wait", state="lighting-mode", size=size)
    check("Mode is there where the game can do it", named(mode, "light:outer")[1] < named(mode, "light:mode")[1] < named(mode, "light:reach")[1])


def test_a_light_flown() -> None:
    # The camera's controls move the shown light while the switch is on Light. The lab flies it with the right button held.
    size, state = "1920x1080", "lighting-placing"
    one = lambda result: (lights(result) or [{}])[0]
    flown = lambda result: named(result, "light:flying")[2] > 0
    run = lambda script, where=state: lab(script, state=where, size=size)
    start = run("wait")
    at, undo = one(start).get("at", [0, 0, 0]), start.get("undo")
    check("the picture and the page say so", flown(start) and named(start, "light:controls")[3] < named(start, "light:preset")[1])
    fly = "move 700,650; rdown; key w; wait; wait; key w up; rup; wait"
    moved = run(fly)
    there = one(moved).get("at", at)
    check("forward takes it away from the camera", there[2] < at[2] - 0.4 and abs(there[0] - at[0]) < 0.02 and one(moved).get("turn") == one(start).get("turn"))
    turned = run(f"{fly}; rdown; move 740,650; wait; key d; wait; key d up; rup; wait")
    check("the mouse turns it", abs(one(turned).get("turn", 0) - one(start).get("turn", 0)) > 3 and turned.get("undo") == "Move light")
    back = run(f"{fly}; rdown; move 740,650; wait; key d; wait; key d up; rup; wait; run undo; wait")
    check("a flight is one step of undo", one(back) == one(start) and back.get("undo") == undo)
    for name, step in (("its key", "key x; key x up"), ("Esc", "esc; esc up"), ("the switch", f"move {along(named(start, 'light:controls'), 0.75)}; down; up"),
                       ("another page", "run page-camera; wait; run page-light"), ("playing", "run play; wait; run play"),
                       ("a new film", f"run new-film; wait; wait; move {middle_of(named(run('run new-film; wait; wait'), 'unsaved:drop'))}; down; up")):
        check(f"{name} gives the camera its controls back", not flown(run(f"wait; {step}; wait; wait")))
    search = "ctrl on; key k; key k up; ctrl off; wait; esc; esc up; wait"
    check("Esc closes the search over it first", flown(run(search)) and not flown(run(f"{search}; esc; esc up; wait")))
    left = run(f"key x; key x up; {fly}")
    check("the light stays from there on", one(left).get("at") == at)
    gone = run("run remove-light; wait; wait")
    check("a light taken away is flown no more", lights(gone) == [] and not flown(gone))
    check("and no other one in its place", not flown(run("run light-camera; wait; run remove-light; wait; wait", "lighting-six")))
    again = run(f"key x; key x up; wait; {fly}", "lighting-stage")
    check("its key is the way there too", flown(again) and one(again).get("at", at)[2] < at[2] - 0.4)
    held = run("run page-camera; wait; key x; key x up; wait", "lighting-stage")
    check("on another page it does nothing", not flown(held) and held.get("undo") == undo)
    before = run("wait", "lighting-six")
    x, y = centre(named(before, f"light-marker:{lights(before)[0].get('id')}"))
    six = run(f"run light-camera; wait; move {x:.0f},{y:.0f}; down; up; wait; {fly}", "lighting-six")
    first, last = lights(six)[0], lights(six)[-1]
    check("another light chosen is the one that moves", flown(six) and first.get("at") != lights(before)[0].get("at") and last.get("at") == lights(before)[-1].get("at"))
    empty = run("wait", "lighting-empty")
    opening = f"move {middle_of(named(empty, 'lights:add'))}; down; up; wait; wait"
    listed = run(opening, "lighting-empty")
    added = run(f"{opening}; move {middle_of(named(listed, 'light-preset:ring'))}; down; up; wait; wait", "lighting-empty")
    check("a new light is moved first, as in the photo mode", one(added).get("preset") == "ring" and flown(added) and added.get("undo") == "Add light")
    snapped = run(f"move {middle_of(named(start, 'light:snap'))}; down; up; wait")
    check("Snap to camera puts it there, looking the same way", all(abs(a - b) < 0.01 for a, b in zip(one(snapped).get("at", at), [-963.0, 200.9, 177.0]))
          and abs(one(snapped).get("turn", 9)) < 0.01 and snapped.get("undo") == "Snap light to camera")
    changed = f"move {along(named(start, 'light:bright'), 0.8)}; down; up; wait; move {along(named(start, 'light:hue'), 0.5)}; down; up; wait"
    restored = run(f"{changed}; move {middle_of(named(start, 'light:restore'))}; down; up; wait")
    check("Restore default is the preset as it begins, where the light stands", one(run(changed)).get("bright", 0) > 0.7 and one(restored) == one(start)
          and restored.get("undo") == "Restore default")
    keyed = run(f"move {middle_of(named(start, 'light:key:bright'))}; down; up; wait; {changed}; move {middle_of(named(start, 'light:restore'))}; down; up; wait")
    check("of a keyed intensity too", abs(one(keyed).get("now", {}).get("bright", 0) - 0.5) < 0.01 and len(one(keyed).get("bright_keys", [])) == 1)
    old = run("wait", "lighting-old")
    check("a light without a preset has no default", named(old, "light:snap")[2] > 0 and named(old, "light:restore")[2] == 0)
    # The search knows the photo mode's words.
    search = lambda words: run(f"ctrl on; key k; key k up; ctrl off; wait; type {words}; wait; enter; enter up; wait; wait", "lighting-stage")
    check("snap to camera", search("snap to camera").get("undo") == "Snap light to camera")
    check("ring light", [light.get("preset") for light in lights(search("ring light"))] == ["stage", "ring"])
    check("delete light", lights(search("delete light")) == [])
    for words in ("lighting", "beam angle", "intensity", "saturation", "visibility", "rotate", "inner beam angle", "outer beam angle"):
        found = run(f"run page-camera; wait; ctrl on; key k; key k up; ctrl off; wait; type {words}; wait; enter; enter up; wait; wait", "lighting-stage")
        check(words, named(found, "light:preset")[2] > 0)


def test_lights_with_a_shape() -> None:
    # "lights-spot": Light 2, a spot, goes with Actor 1 and turns with him. "lights-city": the same light, a point, and nobody
    # to go with.
    def two(result: dict) -> dict:
        return next((light for light in lights(result) if light.get("name") == "Light 2"), {})

    size = "1920x1080"
    plain = lab("wait", state="lights-city", size=size)
    row = named(plain, "light:preset")
    check("a point light of an older film is none of the presets, and has no angles", lights(plain)[0].get("preset") == "" and row[2] > row[0]
          and named(plain, "light:outer")[2] == 0 and named(plain, "light:size")[2] == 0 and named(plain, "light-with")[2] == 0)
    spot = lab(f"move {middle_of(named(plain, 'light:preset:next'))}; down; up; wait; wait", state="lights-city", size=size)
    check("the next one is a stage light that shines the way the camera looks", lights(spot)[0].get("preset") == "stage" and spot.get("undo") == "Light preset"
          and abs(lights(spot)[0].get("turn", 9)) < 0.01 and abs(lights(spot)[0].get("tilt", 0) - 4.58) < 0.05 and named(spot, "light:outer")[2] > 0)
    check("where it was, with a new one's values", lights(spot)[0].get("at") == lights(plain)[0].get("at") and lights(spot)[0].get("bright") == 0.5)

    start = lab("wait", state="lights-spot", size=size)
    light = two(start)
    check("the lab's spot goes with the actor", light.get("shape") == 1 and light.get("follow", 0) > 0 and light.get("turns") is True)
    cone = named(start, "light:outer")
    drag = f"move {along(cone, 0.3)}; down; move {along(cone, 0.5)}; wait; move {along(cone, 1.0)}; wait; up; wait"
    wide = lab(drag, state="lights-spot", size=size)
    check("Outer Beam Angle is how wide it is, a whole drag one step of undo", two(wide).get("cone", 0) > 145 and wide.get("undo") == "Outer beam angle"
          and abs(two(wide).get("inner", 0) - light.get("inner", 9)) < 0.1
          and two(lab(f"{drag}; run undo; wait", state="lights-spot", size=size)).get("cone") == light.get("cone"))
    marker = named(start, f"light-marker:{light.get('id')}")
    cx, cy = centre(marker)
    moved = lab(f"move {cx:.0f},{cy:.0f}; down; move {cx + 40:.0f},{cy - 30:.0f}; wait; move {cx + 80:.0f},{cy - 60:.0f}; wait; up; wait",
                state="lights-spot", size=size)
    after = centre(named(moved, f"light-marker:{light.get('id')}"))
    check("dragged in the picture it goes with the pointer and still with him", screen_apart(after, (cx + 80, cy - 60)) < 2
          and two(moved).get("follow") == light.get("follow") and moved.get("undo") == "Move light")
    turns = lab(f"move {middle_of(named(start, 'light:turns'))}; down; up; wait", state="lights-spot", size=size)
    kept = centre(named(turns, f"light-marker:{light.get('id')}"))
    check("told not to turn with him it stays where it is", two(turns).get("turns") is False and screen_apart(kept, (cx, cy)) < 2)
    chosen = lab(f"move {middle_of(named(start, 'light-with'))}; down; up; wait; wait", state="lights-spot", size=size)
    alone = lab(f"move {middle_of(named(start, 'light-with'))}; down; up; wait; wait; move {middle_of(named(chosen, 'light-with:0'))}; down; up; wait",
                state="lights-spot", size=size)
    kept = centre(named(alone, f"light-marker:{light.get('id')}"))
    check("left alone it stays where it is", two(alone).get("follow") == 0 and screen_apart(kept, (cx, cy)) < 2)
    camera = lab(f"move {middle_of(named(start, 'light:snap'))}; down; up; wait", state="lights-spot", size=size)
    check("Snap to camera is one step", two(camera).get("follow") == light.get("follow") and camera.get("undo") == "Snap light to camera"
          and all(abs(a - b) < 0.01 for a, b in zip(two(camera).get("at", [0, 0, 0]), [-963.0, 200.9, 177.0])))
    aimed = lab("wait", state="lights-softbox", size=size)
    check("a softbox that shines at him has no turn and tilt of its own", two(aimed).get("shape") == 2 and named(aimed, "light:Turn")[2] == 0
          and named(aimed, "light:Width")[2] > 0 and named(start, "light:Turn")[2] > 0)
    room = lambda result: named(result, "light:shadows")[1] - named(result, "light:saturation")[3]
    full, refused = lab("wait", state="lights-full", size=size), lab("wait", state="lights-refused", size=size)
    check("one more than the game has says so, and so does a game without them", room(full) > room(start) + 10 and room(refused) > room(start) + 10)


def look_keys(result: dict, channel: str) -> list:
    """The keys of one of the look's values: each a frame and its value."""
    return (result.get("look_keys") or {}).get(channel) or []


def test_a_key_diamond_before_a_looks_name() -> None:
    # Each value of the Look page that can change over the film has its key
    # diamond before its name; the buttons that keyed four of them at the page's end are gone.
    start = lab("wait", state="look-city")
    boxes = start.get("boxes") or {}
    check("the four values of the page have their diamonds",
          all(f"look:key:{name}" in boxes for name in ("brightness", "sharpness", "fade", "exposure")))
    fade, value, bright = named(start, "look:key:fade"), named(start, "look:value:fade"), named(start, "look:value:brightness")
    check("a diamond stands before its row's name, on its line",
          0 < fade[2] <= value[0] and fade[0] < value[0] - 60 and abs((fade[1] + fade[3]) - (value[1] + value[3])) <= 4)
    check("the names start in one line: every well does too", value[0] == bright[0])
    check("nothing is keyed at first", not any((start.get("look_keys") or {}).values()))
    here = start.get("playhead")
    keyed = lab(f"move {middle_of(fade)}; down; up; wait", state="look-city")
    check("a click on the diamond keys the value at the playhead", [k[0] for k in look_keys(keyed, "fade")] == [here]
          and look_keys(keyed, "exposure") == [])
    check("as one step that says what it was", keyed.get("undo") == "Key Fade to black")
    # Set while it has keys, the value is keyed where the playhead is; a whole drag is one step.
    drag = f"move {along(value, 0.2)}; down; move {along(value, 0.8)}; wait; up; wait"
    dragged = lab(f"move {middle_of(fade)}; down; up; wait; {drag}; ctrl on; key z; key z up; ctrl off; wait", state="look-city")
    again = lab(f"move {middle_of(fade)}; down; up; wait; {drag}", state="look-city")
    check("a keyed value set by its slider is keyed there", len(look_keys(again, "fade")) == 1 and abs(look_keys(again, "fade")[0][1] - 0.8) < 0.05)
    check("and the drag is undone in one go, back to the key as it was made",
          len(look_keys(dragged, "fade")) == 1 and abs(look_keys(dragged, "fade")[0][1]) < 0.001)
    plain = lab(drag, state="look-city")
    check("a value without keys is set without one", look_keys(plain, "fade") == [] and plain.get("undo") == start.get("undo"))
    twice = lab(f"move {middle_of(fade)}; down; up; wait; down; up; wait", state="look-city")
    check("a click on a key's diamond takes the key away", look_keys(twice, "fade") == [])
    # Right-click: its keys.
    menu = lab(f"move {middle_of(fade)}; down; up; wait; rdown; rup; wait; wait", state="look-city")
    clear = named(menu, "look:key-menu:clear:fade")
    check("a right-click on a keyed value's diamond opens its menu", clear[2] > clear[0])
    cleared = lab(f"move {middle_of(fade)}; down; up; wait; rdown; rup; wait; wait; move {middle_of(clear)}; down; up; wait", state="look-city")
    check("which takes all its keys away", look_keys(cleared, "fade") == [])
    none = lab(f"move {middle_of(fade)}; rdown; rup; wait; wait", state="look-city")
    check("a value without keys has no such menu", named(none, "look:key-menu:clear:fade")[2] == 0)
    # Its keys stand on the timeline too, on a row of their own under the cameras' tracks.
    row, on_row = named(keyed, "look-keys:fade"), named(keyed, "look-key:fade:0")
    check("a keyed value has a row with its keys on the timeline, and one without has none",
          row[2] > row[0] and on_row[2] > on_row[0] and named(start, "look-keys:fade")[2] == 0 and named(keyed, "look-keys:exposure")[2] == 0)
    # Under the cameras, before the lights: at the foot of the list "Focus distance" read as the last car's.
    at_look = lab("run page-look; wait; wait", state="lights-city")
    among = lab(f"run page-look; wait; move {middle_of(named(at_look, 'look:key:fade'))}; down; up; wait", state="lights-city")
    lamps = [named(among, f"track-visible:{light['id']}") for light in lights(among)]
    cameras = [box for name, box in (among.get("boxes") or {}).items()
               if name.startswith("track-visible:") and int(name.split(":")[1]) not in [light["id"] for light in lights(among)]]
    look_row = named(among, "look-keys:fade")
    check("the look's rows stand under the cameras, before the lights",
          len(lamps) > 0 and look_row[3] > look_row[1] and all(lamp[1] >= look_row[3] - 1 for lamp in lamps)
          and len(cameras) == 2 and all(y + h <= look_row[1] + 1 for _, y, _, h in cameras))
    x, y = (on_row[0] + on_row[2]) / 2, (on_row[1] + on_row[3]) / 2
    key_it = f"move {middle_of(fade)}; down; up; wait"
    moved = lab(f"{key_it}; move {x:.0f},{y:.0f}; down; move {x - 100:.0f},{y:.0f}; wait; move {x - 200:.0f},{y:.0f}; wait; up; wait", state="look-city")
    check("a key dragged along its row moves in time, in one step",
          len(look_keys(moved, "fade")) == 1 and look_keys(moved, "fade")[0][0] < here - 20 and moved.get("undo") == "Move key of Fade to black")
    went = lab(f"{key_it}; move {x - 200:.0f},{y:.0f}; down; up; wait", state="look-city")
    check("a click beside the keys moves the playhead and no key", went.get("playhead") < here - 20 and [k[0] for k in look_keys(went, "fade")] == [here])
    gone = lab(f"{key_it}; move {x:.0f},{y:.0f}; rdown; rup; wait", state="look-city")
    check("a right-click on a key of the row takes it away", look_keys(gone, "fade") == [])
    # Where the look is the game's own, the four the film always keyed have diamonds, and the rest none.
    theirs = (lab("wait", state="look").get("boxes") or {})
    check("where the look is the game's own, fade and exposure have diamonds",
          "look:key:fade" in theirs and "look:key:exposure" in theirs and "look:key:brightness" not in theirs)
    # A light's switch has one too.
    lit = lab("wait", state="lights-city")
    mark = named(lit, "light:key")
    switch = named(lit, "light:visible")
    check("the Light page's Visibility has its diamond before its name", mark[2] > mark[0] and mark[2] <= switch[0]
          and abs(mark[1] + mark[3] - switch[1] - switch[3]) < 6)
    before = lights(lit)[0] if lights(lit) else {}   # the page is on Light 1
    after_click = lab(f"move {middle_of(mark)}; down; up; wait", state="lights-city")
    after = next((light for light in lights(after_click) if light.get("name") == before.get("name")), {})
    check("a click on it keys the light as it is at the playhead",
          len(after.get("keys") or []) == len(before.get("keys") or []) + 1
          and after_click.get("playhead") in [key[0] for key in after.get("keys") or []])
    back = lab(f"move {middle_of(mark)}; down; up; wait; down; up; wait", state="lights-city")
    back_light = next((light for light in lights(back) if light.get("name") == before.get("name")), {})
    check("and a second click takes that key away", len(back_light.get("keys") or []) == len(before.get("keys") or []))
    # What a light is like has them as well: its colour, how bright it is and how far it reaches.
    key_bright, well, key_colour, key_reach = (named(lit, name) for name in ("light:key:bright", "light:bright", "light:key:colour", "light:key:reach"))
    check("the light's intensity, range, hue and saturation have their diamonds before their rows",
          all(box[2] > box[0] for box in (key_bright, key_colour, key_reach, named(lit, "light:key:saturation"))) and key_bright[2] <= well[0]
          and key_colour[2] <= named(lit, "light:hue")[0])
    at = lit.get("playhead")
    one = lambda result: lights(result)[0] if lights(result) else {}
    keyed_light = lab(f"move {middle_of(key_bright)}; down; up; wait", state="lights-city")
    check("a click keys the brightness as it is at the playhead",
          [k[0] for k in one(keyed_light).get("bright_keys") or []] == [at] and abs(one(keyed_light)["bright_keys"][0][1] - 0.3) < 0.001
          and keyed_light.get("undo") == "Key light intensity")
    slide = f"move {along(well, 0.2)}; down; move {along(well, 0.9)}; wait; up; wait"
    slid = lab(f"move {middle_of(key_bright)}; down; up; wait; {slide}", state="lights-city")
    check("a keyed brightness set by its slider is keyed there, and the light's own stays",
          len(one(slid).get("bright_keys") or []) == 1 and abs(one(slid)["bright_keys"][0][1] - 0.9) < 0.03
          and abs(one(slid).get("bright", 0) - 0.3) < 0.001 and abs((one(slid).get("now") or {}).get("bright", 0) - 0.9) < 0.03)
    plain_slide = lab(slide, state="lights-city")
    check("without keys the slider sets the light's own, as before",
          one(plain_slide).get("bright_keys") == [] and abs(one(plain_slide).get("bright", 0) - 0.9) < 0.03 and plain_slide.get("undo") == "Light intensity")
    red = named(lit, "light:colour:Red")
    coloured = lab(f"move {middle_of(key_colour)}; down; up; wait; move {middle_of(red)}; down; up; wait; move {middle_of(key_reach)}; down; up; wait",
                   state="lights-city")
    check("a keyed colour chosen from the row is keyed there",
          [k[0] for k in one(coloured).get("colour_keys") or []] == [at] and (one(coloured).get("now") or {}).get("colour") == "FF3B30"
          and one(coloured).get("colour") == "FFD6A5")
    rows_of = coloured.get("boxes") or {}
    light_id = one(coloured).get("id")
    check("the keyed values have rows of their keys under the light's track",
          f"light-keys:{light_id}:colour" in rows_of and f"light-keys:{light_id}:reach" in rows_of and f"light-keys:{light_id}:bright" not in rows_of
          and named(coloured, f"light-keys:{light_id}:reach")[1] > named(coloured, f"track:{light_id}")[1])
    unkeyed = lab(f"move {middle_of(key_bright)}; down; up; wait; down; up; wait", state="lights-city")
    check("a second click on the diamond takes the key away", one(unkeyed).get("bright_keys") == [])



def test_the_speed_ramp_row_is_gone() -> None:
    # The World page keys no
    # speed ramp any more; a film that has one from before still says so there, and it can be cleared.
    world = lab("wait", state="world")
    check("the World page has no speed ramp section in a film without one", named(world, "speed-ramp:clear")[2] <= named(world, "speed-ramp:clear")[0])
    reach = "move 1400,400; wheel -40; wait; wait"   # the section is at the page's end
    ramp = lab(reach, state="world-ramp")
    clear = named(ramp, "speed-ramp:clear")
    check("a film that has a ramp shows the way to clear it", clear[2] > clear[0] and clear[3] > clear[1])
    cleared = lab(f"{reach}; move {middle_of(clear)}; down; up; wait; wait", state="world-ramp")
    check("Clear ramp takes its keys away, in one step", cleared.get("undo") == "Clear speed ramp")
    check("and the section goes with them", named(cleared, "speed-ramp:clear")[2] <= named(cleared, "speed-ramp:clear")[0])


def test_recording_an_actors_take() -> None:
    # "Record a take" beside "Draw a walk": the person walks in first person and their moves become the actor's,
    # from the playhead. The lab's host ends every take as a 3 m walk straight on, two seconds long.
    start = lab("wait", state="actor-mark")
    button = box(start, "record_take_at")
    check("the Actor page has Record a take", button[2] > button[0] and button[3] > button[1])
    check("nothing is recorded to begin with", start.get("took_for") == 0 and walks(start) == [])
    him = actors(start)[0] if actors(start) else {}

    # With the Weapon row (2026-12-14) the page is longer than its panel at this size, and the Walk
    # section's buttons stand at its lower edge: the wheel brings them up, as a person would.
    reach = f"move {middle_of(named(start, 'weapon'))}; wheel -6; wait; wait"
    button = box(lab(reach, state="actor-mark"), "record_take_at")
    clicked = lab(f"{reach}; move {middle_of(button)}; down; up; wait; {HIDE}", state="actor-mark")
    check("a click records a take for the actor the page shows", clicked.get("took_for") == him.get("id")
          and clicked.get("recorded") is False)
    took = walks(clicked)
    check("his take lands on his track as one walk named Take 1",
          len(took) == 1 and took[0].get("take") == "Take 1" and took[0].get("points") == 0)
    check("from the playhead", bool(took) and took[0].get("start") == start.get("playhead"))
    check("as long as it was recorded (two seconds of the lab's 60 fps film)", bool(took) and took[0].get("frames") == 120)
    check("he keeps his mark", feet(actors(clicked)[0]) == feet(him) if actors(clicked) else False)
    check("in one undo step", clicked.get("undo") == "Record a take")

    by_name = lab(f"run record-take; wait; {HIDE}", state="actor-mark")
    check("search actions records one too", len(walks(by_name)) == 1 and walks(by_name)[0].get("take") == "Take 1")
    second = lab(f"run record-take; wait; {HIDE}; run record-take; wait; {HIDE}", state="actor-mark")
    check("a second take follows the first and is named Take 2",
          [w.get("take") for w in walks(second)] == ["Take 1", "Take 2"] and
          walks(second)[1].get("start", 0) >= walks(second)[0].get("start", 0) + walks(second)[0].get("frames", 0))
    undone = lab(f"run record-take; wait; {HIDE}; run undo; wait", state="actor-mark")
    check("one undo takes the take away", walks(undone) == [])


def test_a_game_without_cues() -> None:
    # "actor-scenes": the stand-in's game has no cues of its own (GTA VI: every scene is in the
    # animation browser). The Actor page lists none, and has no Perform section to fold.
    quiet = lab("wait; wait", state="actor-scenes")
    check("no Perform section where the game has no cues",
          box(quiet, "perform_at") == (0, 0, 0, 0) and box(quiet, "cues_at") == (0, 0, 0, 0))
    # While the actor performs, the button that ends it is all there is of the section.
    playing = lab("wait; wait", state="actor-scenes-playing")
    stop = box(playing, "perform_at")
    check("while he performs, the button that stops him is on his page",
          within(stop, box(playing, "properties_at")) and stop[2] - stop[0] > 150 and playing.get("performing") == 0x1001)
    stopped = lab(f"move {(stop[0] + stop[2]) / 2:.0f},{(stop[1] + stop[3]) / 2:.0f}; down; up; wait; wait",
                  state="actor-scenes-playing")
    check("a click on it stops him, and the button goes",
          stopped.get("performing") == 0 and box(stopped, "perform_at") == (0, 0, 0, 0))
    # The browser of such a game ("browser-scenes"): scenes are not made for a rig, so there is no
    # choice of fit, and the chips are words of scenes (in the game it offered Crouch, Prone, Reload,
    # Explosion: the sibling game's words, 2026-12-15).
    def boxes(result: dict) -> dict:
        return result.get("boxes") or {}
    clips = boxes(lab("wait; wait", state="browser-all"))
    scenes = boxes(lab("wait; wait", state="browser-scenes"))
    check("a level's clips have the choice of fit and the words of clips",
          "browser:fit" in clips and "chip:Prone" in clips and "chip:Sofa" not in clips)
    check("scenes have no choice of fit, and words of their own",
          "browser:fit" not in scenes and "chip:Sit" in scenes and "chip:Sofa" in scenes and "chip:Prone" not in scenes)


def test_folding_perform() -> None:
    # The performance section folds away.
    start = lab("wait", state="actor-mark")
    title = box(start, "perform_at")
    cues = box(start, "cues_at")
    check("Perform is open at first, its cues listed",
          start.get("perform_open") is True and title[2] > title[0] and cues[3] > cues[1])
    folded = lab(f"move {middle_of(title)}; down; up; wait; wait", state="actor-mark")
    after = box(folded, "record_take_at")
    check("a click on its title folds it away: no list of cues",
          folded.get("perform_open") is False and box(folded, "cues_at") == (0, 0, 0, 0))
    check("and what comes after it moves up", after[1] < box(start, "record_take_at")[1] - 50)
    unfolded = lab(f"move {middle_of(title)}; down; up; wait; move {middle_of(title)}; down; up; wait; wait",
                   state="actor-mark")
    check("another click brings it back", unfolded.get("perform_open") is True and box(unfolded, "cues_at")[3] > 0)


def vehicles(result: dict) -> list:
    return result.get("vehicles") or []


def vehicle(result: dict, name: str) -> dict:
    for one in vehicles(result):
        if one.get("name") == name:
            return one
    return {}


def where(one: dict) -> tuple:
    return (one.get("x", 0.0), one.get("y", 0.0), one.get("z", 0.0))


def on_screen(one: dict, dx: float = 0.0, dy: float = 0.0) -> str:
    """The middle of a vehicle's ground in the picture, `dx` and `dy` pixels off it."""
    x, y = one.get("at") or [-1, -1]
    return f"{x + dx:.0f},{y + dy:.0f}"


def props(result: dict) -> list:
    return result.get("props") or []


def test_props() -> None:
    # "props": a table, two chairs and a street light. A search, one placed with a click, given up with Esc.
    found = lab("wait; type streetlight 02b; wait; wait", state="prop-picker")
    check("the search finds the object by its words", found.get("props_found") == 1)
    enter = "wait; type streetlight 02b; wait; wait; enter; enter up; wait"
    carried = lab(f"{enter}; move {GROUND_A}; wait; wait", state="prop-picker")
    check("Enter has the pointer carry it",
          carried.get("placing_prop", 0) > 0 and [one["model"] for one in props(carried)] == ["prop_am_streetlight_02b"])
    placed = lab(f"{enter}; move {GROUND_A}; wait; down; up; wait; wait", state="prop-picker")
    check("a click puts it down there",
          placed.get("placing_prop") == 0 and len(props(placed)) == 1 and same_place(props(placed)[0], props(carried)[0]))
    undone = lab(f"{enter}; move {GROUND_A}; wait; down; up; wait; run undo; wait", state="prop-picker")
    check("which is one step to undo", props(undone) == [])
    given_up = lab(f"{enter}; move {GROUND_A}; wait; esc; esc up; wait; wait", state="prop-picker")
    check("Esc gives it up and leaves nothing to redo", props(given_up) == [] and given_up.get("can_redo") is False)
    own = lab("wait; type my_own_model; wait; wait; enter; enter up; wait", state="prop-picker")
    check("a model the list does not have can be typed", [one["model"] for one in props(own)] == ["my_own_model"])

    start = lab("wait; wait", state="props")
    table = props(start)[0]
    on_table = middle_of(named(start, f"prop:{table['id']}"))
    x, y = (float(part) for part in on_table.split(","))
    beside = f"{x + 120:.0f},{y + 10:.0f}"
    dragged = lab(f"wait; move {on_table}; wait; down; wait; move {beside}; wait; up; wait; wait", state="props")
    moved = props(dragged)[0]
    check("a drag moves it along the ground",
          moved["x"] > table["x"] + 0.3 and abs(moved["y"] - table["y"]) < 0.25 and dragged.get("undo") == "Move prop")
    check("and nothing else", props(dragged)[1:] == props(start)[1:])
    turned = lab(f"wait; move {on_table}; wait; down; up; wait; key r; key r up; wait; move {beside}; wait; key r; key r up; wait; wait",
                 state="props")
    check("R turns the one taken last with the mouse",
          props(turned)[0]["heading"] != table["heading"] and same_place(props(turned)[0], table) and turned.get("undo") == "Turn prop")
    copied = lab(f"wait; move {on_table}; wait; down; up; wait; ctrl on; key d; key d up; ctrl off; wait; wait", state="props")
    check("Ctrl+D puts a copy beside it",
          len(props(copied)) == len(props(start)) + 1 and props(copied)[-1]["model"] == table["model"]
          and apart(where(props(copied)[-1]), where(table)) > 1.0)
    pasted = lab(f"wait; move {on_table}; wait; down; up; wait; ctrl on; key c; key c up; wait; key v; key v up; ctrl off; wait; wait",
                 state="props")
    check("Ctrl+C and Ctrl+V put one in the picture", len(props(pasted)) == len(props(start)) + 1 and pasted.get("undo") == "Paste prop")
    removed = lab(f"wait; move {on_table}; wait; down; up; wait; key delete; key delete up; wait; wait", state="props")
    check("Delete removes it", [one["id"] for one in props(removed)] == [one["id"] for one in props(start)[1:]])
    off = lab(f"wait; move {middle_of(named(start, 'prop:collision'))}; down; up; wait; "
              f"move {middle_of(named(start, 'prop:visible'))}; down; up; wait; wait", state="props")
    check("its page hides it and takes its collision away", props(off)[0]["solid"] is False and props(off)[0]["hidden"] is True)


def overlays(result: dict) -> list:
    return result.get("overlays") or []


def looks_offered(result: dict) -> list:
    return sorted(name for name in result.get("boxes") or {} if name.startswith("overlay-look:"))


def press_on(result: dict, name: str) -> str:
    return f"move {middle_of(named(result, name))}; wait; down; up; wait; "


def test_overlays() -> None:
    # Where a person finds them at two sizes of screen: the + on the Look page, a kind, one of its looks.
    for size in ("1280x720", "1920x1080"):
        def at(script: str, state: str = "overlays", more: tuple = ()) -> dict:
            return lab(f"wait; wait; {script}wait; wait", state=state, size=size, scale="0", more=more)

        def drag(result: dict, name: str, across: float, down: float = 0) -> str:
            left, top, right, bottom = named(result, name)
            x, y = (left + right) / 2, (top + bottom) / 2
            return f"move {x:.0f},{y:.0f}; wait; down; wait; move {x + across / 2:.0f},{y + down:.0f}; wait; move {x + across:.0f},{y + down:.0f}; wait; up; wait; "

        none = at("", "overlays-none")
        check(f"{size}: the Look page has the +", named(none, "overlay:add") != (0, 0, 0, 0))
        check(f"{size}: a film without overlays has no row of them", "overlay-track:0" not in none.get("boxes", {}) and none.get("overlays_drawn") == 0)
        to_plus = press_on(none, "overlay:add")
        opened = at(to_plus, "overlays-none")
        kinds = [name for name in opened.get("boxes", {}) if name.startswith("overlay-kind:")]
        check(f"{size}: it lists the nine kinds", len(kinds) == 9)
        to_kind = to_plus + press_on(opened, "overlay-kind:light-leak")
        listed = at(to_kind, "overlays-none")
        offered = looks_offered(listed)
        check(f"{size}: and a kind its ready-made looks", 3 <= len(offered) <= 6)
        if not offered:
            continue
        added = at(to_kind + press_on(listed, offered[0]), "overlays-none")
        check(f"{size}: a click lays it over the picture at the playhead",
              [one["kind"] for one in overlays(added)] == ["light-leak"] and overlays(added)[0]["first"] <= added.get("playhead", -1)
              and added.get("undo") == "Add overlay" and added.get("overlay_taken") == overlays(added)[0]["id"])
        check(f"{size}: which is one step to undo",
              overlays(at(to_kind + press_on(listed, offered[0]) + "run undo; wait; ", "overlays-none")) == [])

        # The bars on the timeline.
        one = at("", "overlays-one")
        check(f"{size}: one overlay is one row and one bar", overlays(one) == overlays(at(""))[:1] and one.get("overlays_drawn") == 1
              and "overlay-track:0" in one.get("boxes", {}) and "overlay-track:1" not in one.get("boxes", {}))
        start = at("")
        leak = overlays(start)[0]
        width = named(start, "overlay-bar:1")[2] - named(start, "overlay-bar:1")[0]
        frames = lambda by: round(by * leak["length"] / width)
        check(f"{size}: three overlays, of which the leak and the dust show", len(overlays(start)) == 3 and start.get("overlays_drawn") == 2)
        moved = overlays(at(drag(start, "overlay-bar:1", 90)))[0]
        check(f"{size}: a drag moves a bar", abs(moved["first"] - leak["first"] - frames(90)) <= 8 and moved["length"] == leak["length"])
        left, top, right, bottom = named(start, "overlay-bar:1")
        low = bottom - 3
        pull = lambda x, by: f"move {x:.0f},{low:.0f}; wait; down; wait; move {x + by / 2:.0f},{low:.0f}; wait; move {x + by:.0f},{low:.0f}; wait; up; wait; "
        longer = overlays(at(pull(right - 2, 40)))[0]
        check(f"{size}: its end makes it longer", longer["first"] == leak["first"] and longer["length"] > leak["length"])
        shorter = overlays(at(pull(left + 2, 40)))[0]
        check(f"{size}: and its start shorter", shorter["first"] > leak["first"] and shorter["first"] + shorter["length"] == leak["first"] + leak["length"])
        picked = at(press_on(start, "overlay-bar:1"))
        check(f"{size}: a click takes it", picked.get("overlay_taken") == 1 and picked.get("undo") == start.get("undo"))
        faded = at(press_on(start, "overlay-bar:1") + drag(picked, "overlay-fade-in", 30))
        check(f"{size}: its corner fades it", overlays(faded)[0].get("fade_in", 0) > leak.get("fade_in", 0) and overlays(faded)[0]["length"] == leak["length"]
              and faded.get("undo") == "Fade overlay")
        gone = at(press_on(start, "overlay-bar:1") + "key delete; key delete up; wait; ")
        check(f"{size}: Delete takes it out", [one["id"] for one in overlays(gone)] == [2, 3])
        twice = at(press_on(start, "overlay-bar:1") + "ctrl on; key d; key d up; ctrl off; wait; ")
        check(f"{size}: Ctrl+D puts a copy after it",
              len(overlays(twice)) == 4 and overlays(twice)[-1]["first"] == leak["first"] + leak["length"] and overlays(twice)[-1]["kind"] == "light-leak")
        pasted = at(press_on(start, "overlay-bar:3") + "ctrl on; key c; key c up; wait; key v; key v up; ctrl off; wait; ")
        check(f"{size}: Ctrl+C and Ctrl+V put one at the playhead",
              len(overlays(pasted)) == 4 and overlays(pasted)[-1]["kind"] == "film-burn" and overlays(pasted)[-1]["first"] == start.get("playhead"))
        halves = [one for one in overlays(at(press_on(start, "overlay-bar:1") + "run split-overlay; wait; ")) if one["kind"] == "light-leak"]
        check(f"{size}: it is split at the playhead",
              len(halves) == 2 and halves[0]["first"] + halves[0]["length"] == halves[1]["first"] == start.get("playhead")
              and halves[0]["length"] + halves[1]["length"] == leak["length"])

        # The one taken, on the Look page.
        page = at("", "overlays-picked")
        shown = overlays(page)[0]
        keyed = at(press_on(page, "overlay:key"), "overlays-picked")
        check(f"{size}: the diamond keys its amount", overlays(keyed)[0]["keys"] == [[page.get("playhead"), 100]] and "overlay-keys:1" in keyed.get("boxes", {}))
        well = named(page, "overlay:amount")
        less = at(f"move {along(well, 0.5)}; wait; down; wait; move {along(well, 0.3)}; wait; up; wait; ", "overlays-picked")
        check(f"{size}: its amount slides", 20 <= overlays(less)[0]["amount"] <= 40)
        check(f"{size}: which is one step to undo",
              overlays(at(f"move {along(well, 0.5)}; wait; down; wait; move {along(well, 0.3)}; wait; up; wait; run undo; wait; ", "overlays-picked")) == overlays(page))
        anew = at("run shuffle-overlay; wait; ", "overlays-picked")
        check(f"{size}: Shuffle takes another variation",
              overlays(anew)[0]["variation"] != shown["variation"] and overlays(anew)[0]["values"] == shown["values"])
        refused = at("", "overlays-refused")
        check(f"{size}: it says why none is drawn", "overlay:note" in refused.get("boxes", {}) and "overlay:note" not in page.get("boxes", {}))

        many = at("", "overlays-many")
        bars = [named(many, f"overlay-bar:{i}") for i in range(1, 13)]
        check(f"{size}: twelve bars, none over another", all(b[2] > b[0] for b in bars) and not any(
            a is not b and a[0] < b[2] - 1 and b[0] < a[2] - 1 and a[1] < b[3] and b[1] < a[3] for a in bars for b in bars))
        check(f"{size}: of which four show at once at the most", 0 < many.get("overlays_drawn", 0) <= 4)
        five = at("seek 340; wait; ", "overlays-many")
        check(f"{size}: and it says so where there are more", five.get("overlays_drawn") == 4 and "overlay:waiting" in five.get("boxes", {})
              and "overlay:waiting" not in start.get("boxes", {}))

    # A look kept under a name is there in the next film; a file nobody can read is put aside, not lost.
    with tempfile.TemporaryDirectory() as folder:
        own = ("--own-folder", folder)
        page = lab("wait; wait", state="overlays-picked", size="1920x1080", scale="0")
        to_foot = f"wait; wait; move {middle_of(named(page, 'overlay:amount'))}; wait; wheel -30; wait; wait; wait; "
        foot = lab(to_foot + "wait", state="overlays-picked", size="1920x1080", scale="0")
        naming = f"{to_foot}{press_on(foot, 'overlay:save')}wait; type Night drive; wait; enter; enter up; wait; wait"
        kept = lab(naming, state="overlays-picked", size="1920x1080", scale="0", more=own)
        file = os.path.join(folder, "overlays.json")
        check("a look can be kept under a name", os.path.exists(file) and overlays(kept)[0].get("own") == "Night drive")
        plus = f"wait; wait; {press_on(lab('wait; wait', state='overlays-none', size='1920x1080', scale='0'), 'overlay:add')}wait"
        check("and is offered in another film", "overlay-kind:own" in lab(plus, state="overlays-none", size="1920x1080", scale="0", more=own).get("boxes", {}))
        with open(file, "w", encoding="utf-8") as out:
            out.write("not a list of looks")
        broken = lab(plus, state="overlays-none", size="1920x1080", scale="0", more=own)
        check("a broken file offers none, and all the rest", len([n for n in broken.get("boxes", {}) if n.startswith("overlay-kind:")]) == 9)
        lab(naming, state="overlays-picked", size="1920x1080", scale="0", more=own)
        aside = os.path.join(folder, "overlays-unread-1.json")
        check("and is put aside when a look is kept", os.path.exists(aside) and open(aside, encoding="utf-8").read() == "not a list of looks" and os.path.exists(file))


def row_of(one: dict) -> str:
    x, y, w, h = one.get("row") or [0, 0, 0, 0]
    return f"{x + w / 2:.0f},{y + h / 2:.0f}"


def same_place(a: dict, b: dict) -> bool:
    return bool(a) and bool(b) and apart(where(a), where(b)) < 0.001


def test_vehicles_and_walks() -> None:
    # "vehicle-walk": Actor 1 on his mark, an M1 Abrams ahead to his right (2026-12-09 review: a click on a
    # vehicle's ground was taken by the vehicle while the walk tool was on, and from a walk point on it).
    start = lab("wait", state="vehicle-walk")
    tank = vehicle(start, "M1 Abrams")
    check("the lab shows the tank in the picture", (tank.get("at") or [-1])[0] > box(start, "monitor_at")[0])
    on_tank = on_screen(tank)
    clear = in_picture(start, 0.40, 0.86)   # ground with nothing on it, before him
    beside = in_picture(start, 0.55, 0.80)
    drawn = lab(f"run draw-walk; wait; move {on_tank}; down; up; wait; move {clear}; down; up; wait", state="vehicle-walk")
    check("with the walk tool a click on a vehicle's ground adds a point to the walk",
          len(walks(drawn)) == 1 and walks(drawn)[0].get("points") == 2)
    check("and leaves the vehicle where it stands", same_place(vehicle(drawn, "M1 Abrams"), tank))

    dragged = lab(f"run draw-walk; wait; move {on_tank}; down; up; wait; move {clear}; down; up; wait; esc; esc up; wait; "
                  f"move {on_tank}; down; wait; move {beside}; wait; up; wait", state="vehicle-walk")
    check("a walk point on a vehicle's ground is dragged, not the vehicle",
          same_place(vehicle(dragged, "M1 Abrams"), tank) and dragged.get("undo") == "Move walk point")

    # Delete goes to what the last click took (2026-12-09 review: a walk point picked before a vehicle was
    # taken was removed, and the vehicle stayed).
    removed = lab(f"run draw-walk; wait; move {clear}; down; up; wait; move {beside}; down; up; wait; esc; esc up; wait; "
                  f"move {clear}; down; up; wait; move {on_tank}; down; up; wait; run unkey; wait", state="vehicle-walk")
    check("Delete after a click on a vehicle removes the vehicle",
          vehicles(removed) == [] and "Removed M1 Abrams" in removed.get("said", ""))
    check("and not the walk point picked before it", len(walks(removed)) == 1 and walks(removed)[0].get("points") == 2)


def test_turning_a_vehicle() -> None:
    # "vehicles-apart": an M1 Abrams (heading 300) and a UH-60 (heading 30) farther off, the Vehicle page on the tank.
    start = lab("wait", state="vehicles-apart")
    tank, heli = vehicle(start, "M1 Abrams"), vehicle(start, "UH-60 Black Hawk")
    check("the lab shows both vehicles", tank.get("heading") == 300 and heli.get("heading") == 30)
    take_tank = f"move {on_screen(tank)}; down; up; wait"
    follow = f"{take_tank}; run rotate-actors; wait; move {on_screen(tank, 60)}; wait"

    turned = lab(follow, state="vehicles-apart")
    check("R turns the vehicle taken last with the mouse",
          turned.get("vehicle_following") is True and vehicle(turned, "M1 Abrams").get("heading") != 300)

    # Esc gives the turn up whole, with nothing to redo (2026-12-09 review: Esc ran Undo, leaving the turn
    # to redo and undoing only the last part of a turn split by another edit).
    given_up = lab(f"{follow}; esc; esc up; wait", state="vehicles-apart")
    check("Esc gives the turn up: it faces as before",
          given_up.get("vehicle_following") is False and vehicle(given_up, "M1 Abrams").get("heading") == 300)
    check("with nothing of it to undo or redo",
          given_up.get("can_redo") is False and given_up.get("undo") == start.get("undo"))
    split = lab(f"{follow}; run add-camera; wait; move {on_screen(tank, 120)}; wait; esc; esc up; wait", state="vehicles-apart")
    check("a turn split by another edit is given up whole",
          vehicle(split, "M1 Abrams").get("heading") == 300 and split.get("can_redo") is False)
    # With something to redo first, Esc gives it back (2026-12-09 review: the turn given up took it).
    undone = "run add-camera; wait; run undo; wait"
    redo = lab(undone, state="vehicles-apart")
    going = lab(f"{undone}; {follow}", state="vehicles-apart")
    check("a turn with something to redo turns, and ends the redo while it goes",
          vehicle(going, "M1 Abrams").get("heading") != 300 and going.get("can_redo") is False)
    kept = lab(f"{undone}; {follow}; esc; esc up; wait", state="vehicles-apart")
    check("Esc gives a turn up with something to redo: it faces as before",
          kept.get("vehicle_following") is False and vehicle(kept, "M1 Abrams").get("heading") == 300)
    check("and what there was to redo is there still",
          redo.get("can_redo") is True and kept.get("can_redo") is True and kept.get("redo") == redo.get("redo"))
    # Ctrl+Z while it turns: the next frame turns it again, in a step of its own. Esc then leaves nothing of the
    # turn to redo (2026-12-09 review: the turn's own step, undone, was given back, and Ctrl+Y turned it again).
    cut = f"{follow}; run undo; wait; move {on_screen(tank, 90)}; wait"
    going_on = lab(cut, state="vehicles-apart")
    check("a turn goes on after Ctrl+Z", going_on.get("vehicle_following") is True
          and vehicle(going_on, "M1 Abrams").get("heading") != 300 and going_on.get("can_redo") is False)
    cut_up = lab(f"{cut}; esc; esc up; wait; run redo; wait", state="vehicles-apart")
    check("Esc after Ctrl+Z gives it up, and Ctrl+Y cannot turn it again",
          cut_up.get("vehicle_following") is False and vehicle(cut_up, "M1 Abrams").get("heading") == 300
          and cut_up.get("undo") == start.get("undo") and cut_up.get("can_redo") is False)

    # The turn is the vehicle's it began on (2026-12-09 review: R turned whichever vehicle the page showed).
    other = lab(f"{follow}; move {row_of(heli)}; wait; down; up; wait; move {on_screen(tank, 200)}; wait", state="vehicles-apart")
    check("the lab lays out the vehicles' rows", (heli.get("row") or [0, 0, 0, 0])[2] > 0)
    check("showing another vehicle ends the turn, kept",
          other.get("vehicle_following") is False and vehicle(other, "M1 Abrams").get("heading") != 300)
    check("and leaves the other one as it faced", vehicle(other, "UH-60 Black Hawk").get("heading") == 30)

    clear = in_picture(start, 0.85, 0.85)
    farther = in_picture(start, 0.95, 0.85)
    undone = lab(f"run place-vehicle; wait; move {clear}; wait; down; up; wait; run rotate-actors; wait; run undo; wait; "
                 f"move {farther}; wait; move {clear}; wait", state="vehicles-apart")
    check("an undo that takes the turned vehicle away ends the turn",
          len(vehicles(undone)) == 2 and undone.get("vehicle_following") is False)
    check("and turns no other", vehicle(undone, "M1 Abrams").get("heading") == 300
          and vehicle(undone, "UH-60 Black Hawk").get("heading") == 30)

    carried = lab(f"run place-vehicle; wait; move {clear}; wait; run rotate-actors; wait; esc; esc up; wait; "
                  f"move {farther}; wait; move {clear}; wait", state="vehicles-apart")
    check("R while a new vehicle is carried does not turn, and Esc gives it up",
          len(vehicles(carried)) == 2 and carried.get("vehicle_following") is False and carried.get("placing_vehicle") == 0)
    check("leaving the others as they faced", vehicle(carried, "M1 Abrams").get("heading") == 300
          and vehicle(carried, "UH-60 Black Hawk").get("heading") == 30)
    # Another vehicle shown while one is carried: R names the one carried (2026-12-09 review: it named the
    # one the page showed).
    shown = lab(f"run place-vehicle; wait; move {clear}; wait; move {row_of(heli)}; wait; down; up; wait; run rotate-actors; wait",
                state="vehicles-apart")
    new_one = [one for one in vehicles(shown) if one.get("id") == shown.get("placing_vehicle")]
    check("a vehicle carried while another is shown is carried still",
          len(new_one) == 1 and shown.get("shown_vehicle") == heli.get("id") and shown.get("vehicle_following") is False)
    check("and R says to put that one down", len(new_one) == 1 and
          f"Click to put {new_one[0].get('name')} down first" in shown.get("said", "") and "UH-60" not in shown.get("said", ""))

    # A vehicle carried that Ctrl+Z took away, then more undone, and the next vehicle carried given up with Esc:
    # what there was to redo when it was picked comes back (2026-12-09 review: the undo's cut of the placing
    # outlived it, and the next one given up lost the redo).
    redo_camera = lab("run add-camera; wait; run undo; wait", state="vehicles-apart")
    again = lab(f"run add-camera; wait; run place-vehicle; wait; move {clear}; wait; run undo; wait; run undo; wait; "
                f"run place-vehicle; wait; move {clear}; wait; esc; esc up; wait", state="vehicles-apart")
    check("a vehicle given up after an undo took the one before away leaves the redo as it was",
          len(vehicles(again)) == 2 and again.get("placing_vehicle") == 0 and again.get("can_redo") is True
          and again.get("redo") == redo_camera.get("redo"))


def test_dragging_a_vehicle() -> None:
    start = lab("wait", state="vehicles-drag-turn")
    tank, heli = vehicle(start, "M1 Abrams"), vehicle(start, "UH-60 Black Hawk")
    # Settings > Editor: R switches a drag to turning. Esc while the drag turns it (2026-12-09 review: Esc
    # switched the drag to moving halfway, from a place the grab never wrote, and it jumped).
    turning = (f"move {on_screen(tank)}; down; up; wait; run rotate-actors; wait; move {on_screen(tank)}; down; wait; "
               f"move {on_screen(tank, 40)}; wait")
    escaped = lab(f"{turning}; esc; esc up; wait; move {on_screen(tank, 80)}; wait; up; wait", state="vehicles-drag-turn")
    turned = vehicle(escaped, "M1 Abrams")
    check("a vehicle turned by a drag is turned", turned.get("heading") not in (None, 300))
    check("and Esc while the drag is held leaves it where it stands", same_place(turned, tank))
    # The same with the turning grab the first of the session (2026-12-09 review: the check above had a
    # moving grab at the same pixel first, which noted the place the turning grab was to note).
    moved_grab = lab(f"move {on_screen(tank)}; down; wait; up; wait", state="vehicles-drag-turn")
    first = lab(f"run rotate-actors; wait; move {on_screen(tank)}; down; wait; move {on_screen(tank, 40)}; wait; esc; esc up; "
                f"wait; move {on_screen(tank, 80)}; wait; up; wait", state="vehicles-drag-turn")
    turned_first = vehicle(first, "M1 Abrams")
    check("a first grab that turns turns", turned_first.get("heading") not in (None, 300))
    check("and Esc while it is held leaves it where it stands", same_place(turned_first, tank))
    grab, noted = moved_grab.get("vehicle_grab") or [0, 0, 0], first.get("vehicle_grab") or [0, 0, 0]
    check("a grab notes where on the ground it took the vehicle", apart(grab, where(tank)) < 3)
    check("and one that turns notes it too", apart(noted, grab) < 0.001)

    # Let go inside another vehicle: back where it was, with no step left of it (2026-12-09 review: an undo step
    # that changed nothing). "vehicles" has the helicopter near the tank.
    near = lab("wait", state="vehicles")
    tank, heli = vehicle(near, "M1 Abrams"), vehicle(near, "UH-60 Black Hawk")
    into = lab(f"move {on_screen(tank)}; down; wait; move {on_screen(tank, -40, -10)}; wait; move {on_screen(heli)}; wait; "
               f"up; wait", state="vehicles")
    check("a vehicle let go inside another goes back", same_place(vehicle(into, "M1 Abrams"), tank)
          and vehicle(into, "M1 Abrams").get("heading") == 300)
    check("and leaves nothing to undo", into.get("undo") == near.get("undo") and into.get("can_redo") is False)
    # With something to redo first (2026-12-09 review: the drag given up took Ctrl+Y's step with it).
    undone = "run add-camera; wait; run undo; wait"
    redo = lab(undone, state="vehicles")
    check("the lab has something to redo", redo.get("can_redo") is True and redo.get("redo") not in (None, ""))
    into_heli = f"{undone}; move {on_screen(tank)}; down; wait; move {on_screen(tank, -40, -10)}; wait; move {on_screen(heli)}; wait"
    held = lab(into_heli, state="vehicles")
    check("a drag with something to redo moves it, and ends the redo while it goes",
          not same_place(vehicle(held, "M1 Abrams"), tank) and held.get("can_redo") is False)
    kept = lab(f"{into_heli}; up; wait", state="vehicles")
    check("a vehicle let go inside another goes back with something to redo", same_place(vehicle(kept, "M1 Abrams"), tank))
    check("and what there was to redo is there still",
          kept.get("can_redo") is True and kept.get("redo") == redo.get("redo") and kept.get("undo") == redo.get("undo"))
    # Ctrl+Z while the tank is held inside the helicopter: the next frame puts it there again, in a step of its
    # own. Let go, it goes back, and Ctrl+Y cannot put it inside (2026-12-09 review: the drag's own step, undone,
    # was given back to redo: the placement the let-go refuses).
    inside = (f"move {on_screen(tank)}; down; wait; move {on_screen(tank, -40, -10)}; wait; move {on_screen(heli)}; wait; "
              f"run undo; wait")
    still_held = lab(inside, state="vehicles")
    check("a drag goes on after Ctrl+Z", not same_place(vehicle(still_held, "M1 Abrams"), tank)
          and still_held.get("can_redo") is False)
    cut_up = lab(f"{inside}; up; wait; run redo; wait", state="vehicles")
    check("let go inside another after Ctrl+Z, it goes back, and Ctrl+Y cannot put it inside",
          same_place(vehicle(cut_up, "M1 Abrams"), tank) and cut_up.get("undo") == near.get("undo")
          and cut_up.get("can_redo") is False)
    moved = lab(f"move {on_screen(tank)}; down; wait; move {on_screen(tank, 40, 15)}; wait; up; wait", state="vehicles")
    check("a vehicle let go where it is clear stays there, one step",
          not same_place(vehicle(moved, "M1 Abrams"), tank) and moved.get("undo") == "Move vehicle")


def test_the_vehicle_pickers_list() -> None:
    # "vehicle-picker-many": eleven tanks, seven rows shown (2026-12-09 review: the chosen one was scrolled back
    # into view every frame, so the wheel and the scrollbar could not reach the rows past it).
    start = lab("wait", state="vehicle-picker-many")
    models = box(start, "vehicle_models_at")
    check("the picker opens on the first tank", start.get("vehicle_picker") is True and start.get("vehicle_model") == 0)
    check("its list is laid out", models[2] > models[0] and models[3] > models[1])
    middle = middle_of(models)
    wheeled = lab(f"move {middle}; wheel -10; wait; wait", state="vehicle-picker-many")
    check("the wheel scrolls the list of models", wheeled.get("vehicle_models_scroll", 0) > 0)
    last = lab(f"move {middle}; wheel -10; wait; wait; move {(models[0] + models[2]) / 2:.0f},{models[3] - 6:.0f}; down; up; wait",
               state="vehicle-picker-many")
    check("and a click on its last row chooses the last tank", last.get("vehicle_model") == 10)
    keys = lab("; ".join(["arrow-down; arrow-down up"] * 10), state="vehicle-picker-many")
    check("Down to the last tank brings it into view",
          keys.get("vehicle_model") == 10 and keys.get("vehicle_models_scroll", 0) > 0)
    back = lab("; ".join(["arrow-down; arrow-down up"] * 10 + ["arrow-up; arrow-up up"] * 10), state="vehicle-picker-many")
    check("and Up back to the first", back.get("vehicle_model") == 0 and back.get("vehicle_models_scroll", 1) == 0)


def test_the_citys_vehicles() -> None:
    # The city (GTA VI) lists hundreds of models. Its picker is wider, has the city's eight tabs and a search that
    # looks through all of them; a vehicle of the city's has no drives and no explosion on its page.
    # "vehicle-city-picker": the picker open; "vehicle-city": a police Lowline on the Vehicle page.
    tabs = ("Cars", "Trucks", "Service", "Bikes", "Boats", "Helis", "Planes", "Other")
    start = lab("wait; wait", state="vehicle-city-picker")
    noted = start.get("boxes") or {}
    check("the city's picker opens on its cars, nothing searched",
          start.get("vehicle_picker") is True and start.get("vehicle_listed", 0) > 50 and start.get("vehicle_search") == ""
          and start.get("vehicle_tab") == 3)
    check("it has a search and the city's eight tabs",
          "vehicle:search" in noted and all("vehicle:tab:" + tab in noted for tab in tabs) and "vehicle:tab:Tanks" not in noted)
    # 2026-12-15, in the game: with the search and eight tabs it reached past the picture into the timeline, and its
    # buttons were cut off.
    picker = box(start, "vehicle_picker_at")
    picture = box(start, "picture_at")
    check("it stands over the picture, all of it", picker[3] > picker[1] and picker[3] <= picture[3] + 1 and picker[1] >= picture[1] - 1)
    check("each tab has room for its word", all(named(start, "vehicle:tab:" + tab)[2] - named(start, "vehicle:tab:" + tab)[0] >= 30 for tab in tabs))
    typed = lab("wait; type lowl; wait; wait", state="vehicle-city-picker")
    check("what is typed is searched for in every tab", typed.get("vehicle_search") == "lowl" and typed.get("vehicle_listed") == 1
          and typed.get("vehicle_model") == 0)
    other = lab("wait; type dinghy; wait; wait", state="vehicle-city-picker")
    check("a boat is found from the cars' tab", other.get("vehicle_listed", 0) >= 1 and other.get("vehicle_tab") == 3)
    none = lab("wait; type qqqq; wait; wait", state="vehicle-city-picker")
    check("a name no vehicle has lists nothing", none.get("vehicle_listed") == 0 and none.get("vehicle_picker") is True)
    boats = lab(f"wait; type lowl; wait; wait; move {middle_of(named(start, 'vehicle:tab:Boats'))}; down; up; wait; wait",
                state="vehicle-city-picker")
    check("a tab clicked ends the search and lists its own", boats.get("vehicle_search") == "" and boats.get("vehicle_tab") == 9
          and boats.get("vehicle_listed", 0) > 10)
    placed = lab("wait; type lowl; wait; wait; enter; enter up; wait; wait", state="vehicle-city-picker")
    made = placed.get("vehicles") or []
    check("Enter places the one found", placed.get("placing_vehicle", 0) != 0 and len(made) == 1
          and made[0].get("kit") == "Vehicles/Coupes & Sedans/lowline/Lowline" and placed.get("vehicle_picker") is False)
    down = lab("wait; arrow-down; arrow-down up; wait; arrow-down; arrow-down up; wait", state="vehicle-city-picker")
    check("Down goes through the list while the search has the keyboard", down.get("vehicle_model") == 2)
    closed = lab("wait; type lowl; wait; esc; esc up; wait", state="vehicle-city-picker")
    check("Esc closes it", closed.get("vehicle_picker") is False)

    page = lab("wait; wait", state="vehicle-city")
    on_page = page.get("boxes") or {}
    check("a vehicle of the city's is shown on its page", page.get("shown_vehicle", 0) != 0 and len(page.get("vehicles") or []) == 1)
    check("with a drive, which the city's physics give what goes on wheels, and no explosion, which it does not have yet",
          "vehicle:drive" in on_page and "vehicle:explosion" not in on_page)
    drawing = lab("wait; run draw-drive; wait; wait", state="vehicle-city")
    check("and the drive tool is the car's", drawing.get("drive_tool", 0) != 0 and "wheels" not in (drawing.get("said") or ""))
    boat = lab("wait; wait", state="vehicle-city-boat")
    check("a boat of the city's has no drive on its page", boat.get("shown_vehicle", 0) != 0
          and "vehicle:drive" not in (boat.get("boxes") or {}))
    refused = lab("wait; run draw-drive; wait; wait", state="vehicle-city-boat")
    check("and the drive tool says why", "on wheels" in (refused.get("said") or "") and refused.get("drive_tool", 0) == 0)
    war = lab("wait; wait", state="vehicle-drive").get("boxes") or {}
    check("the war game's vehicles keep both", "vehicle:drive" in war and "vehicle:explosion" in war)
    old = lab("wait; wait", state="vehicle-picker").get("boxes") or {}
    check("and its picker its six tabs and no search",
          "vehicle:search" not in old and "vehicle:tab:Tanks" in old and "vehicle:tab:Trucks" not in old)


def test_vehicles_give_way() -> None:
    # "vehicles-apart": the stand-in makes soldiers and has lights. Select your actor and picking a light end a
    # vehicle's turn with the mouse and put down one carried (2026-12-09 review: the turn went on under them).
    start = lab("wait", state="vehicles-apart")
    tank = vehicle(start, "M1 Abrams")
    follow = f"move {on_screen(tank)}; down; up; wait; run rotate-actors; wait; move {on_screen(tank, 60)}; wait"
    opened = lab(f"{follow}; run add-actor; wait", state="vehicles-apart")
    later = lab(f"{follow}; run add-actor; wait; move {on_screen(tank, 160)}; wait; move {on_screen(tank, 260)}; wait",
                state="vehicles-apart")
    check("Select your actor ends a vehicle's turn with the mouse",
          opened.get("catalog") is True and opened.get("vehicle_following") is False)
    check("which keeps the turn it had", vehicle(opened, "M1 Abrams").get("heading") != 300
          and vehicle(later, "M1 Abrams").get("heading") == vehicle(opened, "M1 Abrams").get("heading"))
    lit = lab(f"{follow}; run add-light; wait; move {on_screen(tank, 160)}; wait", state="vehicles-apart")
    check("so does picking a light", lit.get("vehicle_following") is False
          and vehicle(lit, "M1 Abrams").get("heading") == vehicle(opened, "M1 Abrams").get("heading"))
    clear = in_picture(start, 0.85, 0.85)
    carried = lab(f"run place-vehicle; wait; move {clear}; wait; run add-light; wait; move {in_picture(start, 0.95, 0.85)}; wait",
                  state="vehicles-apart")
    check("picking a light puts down the vehicle carried", carried.get("placing_vehicle") == 0 and len(vehicles(carried)) == 3)


# --- Record in the city. The lab's city ends Record as the game does: the person drove a Banshee for eight seconds.

def test_a_citys_recording() -> None:
    start = lab("wait; wait", state="vehicle-city")
    check("the city's film starts with the Lowline, and is not eight seconds long",
          len(vehicles(start)) == 1 and start.get("length") != 480 and start.get("recorded") is False)
    done = lab(f"run record; wait; {HIDE}; wait", state="vehicle-city")
    car = vehicle(done, "Banshee")
    check("Record brings back the vehicle the person drove", done.get("recorded") is True and bool(car) and len(vehicles(done)) == 2)
    drives = drives_of(car)
    check("with the recording as one bar on its row, from the film's start, as long as the recording",
          len(drives) == 1 and drives[0].get("name") == "Recording 1" and drives[0].get("start") == 0 and
          drives[0].get("frames") == 480 and drives[0].get("points") == 0 and drives[0].get("take", 0) >= 2)
    check("the film is as long as the recording", done.get("length") == 480)
    check("it stands where the drive began", bool(car) and abs(car.get("x", 0) + 972.0) < 0.01 and abs(car.get("z", 0) - 167.0) < 0.01)
    check("no camera came with it", done.get("cameras") == start.get("cameras") and start.get("cameras", 0) >= 1)
    check("and no key: the camera's keys are as they were", done.get("keys") == start.get("keys"))
    check("the playhead is at the recording's start", done.get("playhead") == 0)
    check("in one undo step", done.get("undo") == "Record")
    undone = lab(f"run record; wait; {HIDE}; run undo; wait", state="vehicle-city")
    check("which undo takes back whole", len(vehicles(undone)) == 1 and undone.get("length") == start.get("length"))
    again = lab(f"run record; wait; {HIDE}; run record; wait; {HIDE}; wait", state="vehicle-city")
    names = sorted(d.get("name") for one in vehicles(again) for d in drives_of(one))
    check("a second recording is its own bar, Recording 2, on a vehicle of its own",
          len(vehicles(again)) == 3 and names == ["Recording 1", "Recording 2"] and again.get("cameras") == start.get("cameras"))


# --- Vehicles' drives. The lab bakes the drives on flat ground with nobody in the
# way (Host::DriveTracksNow); a test reads what the editor drew from the boxes it noted, and holds it to
# what the lab works out on its own (VehiclesJson: each drive's points, where its track has the vehicle).

def drives_of(one: dict) -> list:
    return one.get("drives") or []


# --- Record's two questions.

def test_records_question() -> None:
    asked = lab("run record; wait", state="vehicle-city")
    check("Record asks Hide or Show director before it records", asked.get("record_question") is True and
          asked.get("recorded") is False and asked.get("record_director") == "ask")
    show, hide, remember = named(asked, "record:show"), named(asked, "record:hide"), named(asked, "record:remember")
    check("the question has Show director, Hide director and Always remember this option",
          all(r[2] > r[0] and r[3] > r[1] for r in (show, hide, remember)))
    check("side by side, none over another", remember[2] <= show[0] and show[2] <= hide[0])
    check("inside the question", all(within(r, named(asked, "record:question")) for r in (show, hide, remember)))

    hidden = lab(f"run record; wait; move {middle_of(hide)}; down; up; wait; wait", state="vehicle-city")
    check("Hide director records with the editor hidden", hidden.get("recorded") is True and
          hidden.get("record_shown") is False and hidden.get("record_question") is False)
    check("and asks again next time (nothing remembered)", hidden.get("record_director") == "ask")
    shown = lab(f"run record; wait; move {middle_of(show)}; down; up; wait; wait", state="vehicle-city")
    check("Show director records with the editor on screen", shown.get("recorded") is True and shown.get("record_shown") is True)
    entered = lab("run record; wait; enter; wait; enter up; wait; wait", state="vehicle-city")
    check("Enter is Hide director", entered.get("recorded") is True and entered.get("record_shown") is False)
    kept = lab(f"run record; wait; move {middle_of(remember)}; down; up; wait; move {middle_of(show)}; down; up; wait; wait",
               state="vehicle-city")
    check("Always remember this option keeps the answer in Settings", kept.get("recorded") is True and
          kept.get("record_director") == "show")
    again = lab(f"run record; wait; move {middle_of(remember)}; down; up; wait; move {middle_of(show)}; down; up; wait; "
                f"run take-keep; wait; run record; wait; wait", state="vehicle-city")
    check("then Record asks no more", again.get("record_question") is False and len(vehicles(again)) == 3)

    # Record chosen in Search actions with Enter: that Enter is not also the question's answer (the review, 2026-12-16:
    # it answered Hide director in the frame the question came up).
    palette = lab("ctrl on; key k; key k up; ctrl off; wait; type Record yourself; wait; enter; enter up; wait; wait",
                  state="vehicle-city")
    check("Record from Search actions with Enter puts the question up", palette.get("record_question") is True and
          palette.get("recorded") is False)
    escaped = lab("run record; wait; esc; wait; esc up; wait", state="vehicle-city")
    check("Esc records nothing", escaped.get("record_question") is False and escaped.get("recorded") is False)
    outside = lab(f"run record; wait; move 100,700; down; up; wait", state="vehicle-city")
    check("nor does a click outside it", outside.get("record_question") is False and outside.get("recorded") is False)
    take = lab("run record-take; wait", state="actor-mark")
    check("an actor's Record a take asks too", take.get("record_question") is True and take.get("took_for") == 0)

    # Settings, Editor, While recording: Ask, Hide director or Show director.
    page = lab("wait; wait", state="settings-editor")
    row = named(page, "settings:record-director")
    check("Settings has While recording on the Editor page", row[2] > row[0] and row[3] > row[1])
    if row[2] > row[0]:
        picked = lab(f"wait; wait; move {row[0] + (row[2] - row[0]) * 5 / 6:.0f},{(row[1] + row[3]) / 2:.0f}; down; up; wait",
                     state="settings-editor")
        check("where Show director can be chosen", picked.get("record_director") == "show")
    check("the police and enemies are the game's in a recording until asked", page.get("ignore_while_recording") is False)
    # The page is longer than its window at this size: the wheel brings its last row up.
    reach = f"wait; wait; move {(row[0] + row[2]) / 2:.0f},{(row[1] + row[3]) / 2:.0f}; wheel -12; wait; wait"
    enemies = named(lab(reach, state="settings-editor"), "settings:ignore-while-recording")
    check("Settings has Police and enemies on the Editor page", enemies[2] > enemies[0] and enemies[3] > enemies[1])
    if enemies[2] > enemies[0]:
        picked = lab(f"{reach}; move {enemies[0] + (enemies[2] - enemies[0]) * 3 / 4:.0f},{(enemies[1] + enemies[3]) / 2:.0f}; down; up; wait",
                     state="settings-editor")
        check("where Ignore you can be chosen", picked.get("ignore_while_recording") is True)


def test_keeping_or_discarding_a_take() -> None:
    start = lab("wait; wait", state="vehicle-city")
    asked = lab("wait; wait", state="take-question")
    chip = named(asked, "take:question")
    check("a take that comes back asks Keep or Discard", asked.get("take_asking") is True and
          asked.get("take_name") == "Recording 1" and chip[2] > chip[0])
    check("over the picture", within(chip, box(asked, "monitor_at")))
    check("the take is in the film already, to be played first", len(vehicles(asked)) == 2 and asked.get("length") == 480)
    discard, keep = named(asked, "take:discard"), named(asked, "take:keep")
    thrown = lab(f"wait; move {middle_of(discard)}; down; up; wait; wait", state="take-question")
    check("Discard takes the recording out of the film", thrown.get("take_answered") == "discard" and
          len(vehicles(thrown)) == 1 and thrown.get("length") == start.get("length"))
    check("with nothing to redo, and the question gone", thrown.get("can_redo") is False and thrown.get("take_asking") is False)
    check("the playhead back where the take began", thrown.get("playhead") == start.get("playhead"))
    kept = lab(f"wait; move {middle_of(keep)}; down; up; wait; wait", state="take-question")
    check("Keep leaves it as it is", kept.get("take_answered") == "keep" and len(vehicles(kept)) == 2 and
          kept.get("take_asking") is False and kept.get("undo") == "Record")
    undone = lab("wait; run undo; wait; wait", state="take-question")
    check("an undo of the take ends the question too", undone.get("take_asking") is False and len(vehicles(undone)) == 1)
    edited = lab("wait; run take-discard; wait", state="take-question")
    check("take-discard is the same as the button", edited.get("take_answered") == "discard")
    actor = lab(f"run record-take; wait; {HIDE}; run take-discard; wait", state="actor-mark")
    check("an actor's take is discarded whole", actor.get("take_answered") == "discard" and walks(actor) == [] and
          actor.get("can_redo") is False)

    # While a take is recorded with the editor shown: a red edge and the timer over the picture, the Record
    # button down, nothing of the editor's listening.
    taking = lab("wait; wait", state="recording-shown")
    badge = named(taking, "recording:badge")
    check("Show director's take keeps the editor up, the take's timer over its picture",
          badge[2] > badge[0] and within(badge, box(taking, "monitor_at")) and bool(named(taking, "timeline-freeze")[2]))
    keyed = lab("wait; key k; key k up; wait; wait", state="recording-shown")
    check("and its keys do nothing (K keys no view of the take)", keyed.get("keys") == taking.get("keys") and
          keyed.get("undo") == taking.get("undo"))
    unheld = lab("wait; key k; key k up; wait; wait", state="camera")
    check("where K keys a view when no take is recorded", unheld.get("keys") != taking.get("keys"))


def test_picking_the_player_view_looks_through_it() -> None:
    # It takes no keys: picked, the view goes through it; another camera picked gives the view back.
    start = lab("wait; wait", state="player-view")
    rows = sorted((int(name.split(":")[1]), name) for name in (start.get("boxes") or {}) if name.startswith("outliner-camera:"))
    check("the outliner has the cameras and the Player view", len(rows) == 3)
    if len(rows) != 3:
        return
    (first, first_row), (view, view_row) = rows[0], rows[-1]   # the Player view came last
    check("the director's own camera in the picture first", start.get("looking_through") is False)
    picked = lab(f"wait; move {middle_of(named(start, view_row))}; down; up; wait; wait", state="player-view")
    check("picking the Player view looks through it", picked.get("selected") == view and picked.get("looking_through") is True)
    back = lab(f"wait; move {middle_of(named(start, view_row))}; down; up; wait; wait; "
               f"move {middle_of(named(start, first_row))}; down; up; wait; wait", state="player-view")
    check("and picking the other camera after it gives the view back", back.get("selected") == first and
          back.get("looking_through") is False)
    keyed = lab(f"wait; move {middle_of(named(start, first_row))}; down; up; wait; wait", state="player-view")
    check("a keyed camera picked leaves the view as it was", keyed.get("selected") == first and keyed.get("looking_through") is False)
    chosen = lab(f"wait; move {middle_of(named(start, view_row))}; down; up; wait; run camera-view; wait; run camera-view; wait; "
                 f"move {middle_of(named(start, first_row))}; down; up; wait; wait", state="player-view")
    check("looking through chosen by hand (V) stays when another camera is picked", chosen.get("looking_through") is True)
    # The review, 2026-12-17: the look began by the pick ends whichever way the Player view stops being the camera in use.
    removed = lab(f"wait; move {middle_of(named(start, view_row))}; down; up; wait; run remove-camera; wait; wait", state="player-view")
    check("the Player view removed ends the look it began", removed.get("looking_through") is False)


def tank_of(result: dict) -> dict:
    return vehicle(result, "M1 Abrams")


def point_at(drive: dict, index: int) -> str:
    """A point of a drive where the picture shows it."""
    x, y = (drive.get("at") or [])[index]
    return f"{x:.0f},{y:.0f}"


def centre(rect: tuple) -> tuple:
    return ((rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2)


def screen_apart(a, b) -> float:
    return math.hypot(a[0] - b[0], a[1] - b[1])


def moved_by(before: dict, after: dict) -> tuple:
    return tuple(a - b for a, b in zip(where(after), where(before)))


def test_drawing_a_drive() -> None:
    # "vehicles-apart": the M1 Abrams ahead to the right, a UH-60 far off to the left, the Vehicle page on the tank;
    # the playhead at 240.
    start = lab("wait", state="vehicles-apart")
    tank, heli = tank_of(start), vehicle(start, "UH-60 Black Hawk")
    check("the tank has no drive to begin with", drives_of(tank) == [] and start.get("drive_tool") == 0)
    a, b, c = in_picture(start, 0.35, 0.62), in_picture(start, 0.25, 0.55), in_picture(start, 0.15, 0.58)
    draw_two = f"run draw-drive; wait; move {a}; down; up; wait; move {b}; down; up; wait"

    on = lab("run draw-drive; wait", state="vehicles-apart")
    check("Draw a drive turns the tool on for the vehicle shown", on.get("drive_tool") == tank.get("id"))
    plain = lab(f"move {a}; down; up; wait", state="vehicles-apart")
    check("without the tool a click on the ground makes no drive", drives_of(tank_of(plain)) == [])

    two = lab(draw_two, state="vehicles-apart")
    drawn = drives_of(tank_of(two))
    check("each click on the ground adds a point to one drive", len(drawn) == 1 and drawn[0].get("points") == 2)
    check("the drive sets off at the playhead", bool(drawn) and drawn[0].get("start") == start.get("playhead"))
    check("it lasts as long as its path takes at the tank's own speed",
          bool(drawn) and drawn[0].get("frames", 0) > 60 and drawn[0].get("speed") == 0)
    check("the drive is one undo step", two.get("undo") == "Draw drive")
    check("the tank keeps its mark", same_place(tank_of(two), tank))
    check("and the tool stays on", two.get("drive_tool") == tank.get("id"))

    # With the tool on, a press on a vehicle's own ground is a point of the drive: nothing is taken or dragged.
    pressed = lab(f"run draw-drive; wait; move {on_screen(tank)}; down; wait; move {on_screen(tank, 40)}; wait; up; wait",
                  state="vehicles-apart")
    check("with the tool a press on the tank's ground adds a point", len(drives_of(tank_of(pressed))) == 1 and
          drives_of(tank_of(pressed))[0].get("points") == 1)
    check("and does not drag the tank", same_place(tank_of(pressed), tank))
    other = lab(f"run draw-drive; wait; move {on_screen(heli)}; down; up; wait", state="vehicles-apart")
    check("a click on another vehicle adds a point too, and does not show that one",
          len(drives_of(tank_of(other))) == 1 and other.get("shown_vehicle") == tank.get("id")
          and same_place(vehicle(other, "UH-60 Black Hawk"), heli))

    entered = lab(f"{draw_two}; enter; enter up; wait; move {c}; down; up; wait", state="vehicles-apart")
    check("Enter ends the drawing: the drive stays, the next click adds nothing",
          len(drives_of(tank_of(entered))) == 1 and drives_of(tank_of(entered))[0].get("points") == 2
          and entered.get("drive_tool") == 0)
    twice = lab(f"run draw-drive; wait; move {a}; down; up; wait; move {b}; down; up; down; up; wait; move {c}; down; up; wait",
                state="vehicles-apart")
    check("so does a double click, which adds no point of its own",
          len(drives_of(tank_of(twice))) == 1 and drives_of(tank_of(twice))[0].get("points") == 2
          and twice.get("drive_tool") == 0)
    right = lab(f"run draw-drive; wait; move {a}; down; up; wait; rdown; rup; wait; move {b}; down; up; wait",
                state="vehicles-apart")
    check("and a right click", len(drives_of(tank_of(right))) == 1 and drives_of(tank_of(right))[0].get("points") == 1
          and right.get("drive_tool") == 0)
    # The right button held and moved flies the camera (MGSV Director's keys): the drawing goes on after it.
    flown = lab(f"run draw-drive; wait; move {a}; down; up; wait; rdown; move {b}; wait; move {c}; wait; rup; wait; "
                f"move {b}; down; up; wait", state="vehicles-apart")
    check("but a right drag, flying the camera, does not: the next click is the drive's next point",
          flown.get("drive_tool") == tank.get("id") and len(drives_of(tank_of(flown))) == 1
          and drives_of(tank_of(flown))[0].get("points") == 2)

    # The right button held still while the camera is flown with the keys is no click either: the mouse does not
    # move, but the button was down half a second.
    held = lab("run draw-drive; wait; move " + a + "; down; up; wait; rdown; " + "wait; " * 10 + "rup; wait; move " + b +
               "; down; up; wait", state="vehicles-apart")
    check("nor is the right button held still to fly with the keys: the next click is the drive's next point",
          held.get("drive_tool") == tank.get("id") and len(drives_of(tank_of(held))) == 1
          and drives_of(tank_of(held))[0].get("points") == 2)

    given_up = lab(f"{draw_two}; esc; esc up; wait", state="vehicles-apart")
    check("Esc gives the drive being drawn up whole", drives_of(tank_of(given_up)) == [] and given_up.get("drive_tool") == 0)
    check("with nothing of it to undo or redo",
          given_up.get("undo") == start.get("undo") and given_up.get("can_redo") == start.get("can_redo"))
    undone = "run add-camera; wait; run undo; wait"
    redo = lab(undone, state="vehicles-apart")
    kept = lab(f"{undone}; {draw_two}; esc; esc up; wait", state="vehicles-apart")
    check("Esc gives back what there was to redo before the drive",
          redo.get("can_redo") is True and kept.get("can_redo") is True and kept.get("redo") == redo.get("redo"))
    back = "key backspace; key backspace up; wait"
    one_back = lab(f"{draw_two}; {back}", state="vehicles-apart")
    check("Backspace takes the last point back, and the tool stays on",
          len(drives_of(tank_of(one_back))) == 1 and drives_of(tank_of(one_back))[0].get("points") == 1
          and one_back.get("drive_tool") == tank.get("id"))
    all_back = lab(f"{draw_two}; {back}; {back}; move {c}; down; up; wait", state="vehicles-apart")
    check("Backspace on the last point takes the drive; the next click starts it again",
          len(drives_of(tank_of(all_back))) == 1 and drives_of(tank_of(all_back))[0].get("points") == 1)
    deleted = lab(f"{draw_two}; run unkey; wait", state="vehicles-apart")
    check("Delete while drawing takes the last point back too",
          len(drives_of(tank_of(deleted))) == 1 and drives_of(tank_of(deleted))[0].get("points") == 1)

    # Extend appends points onto the end of a finished drive; Esc while extending keeps the original drive.
    finished_drive = lab(f"{draw_two}; enter; enter up; wait", state="vehicles-apart")
    ext_drive_btn = named(finished_drive, "drive:extend:0")
    check("a drive row has an Extend button", ext_drive_btn[2] > ext_drive_btn[0])
    extended_drive = lab(f"{draw_two}; enter; enter up; wait; move {middle_of(ext_drive_btn)}; down; up; wait; "
                         f"move {c}; down; up; wait; enter; enter up; wait", state="vehicles-apart")
    check("Extend appends new points to the same drive",
          len(drives_of(tank_of(extended_drive))) == 1 and drives_of(tank_of(extended_drive))[0].get("points") == 3)
    cancelled_ext = lab(f"{draw_two}; enter; enter up; wait; move {middle_of(ext_drive_btn)}; down; up; wait; "
                        f"move {c}; down; up; wait; esc; esc up; wait", state="vehicles-apart")
    check("Esc while extending rolls back only the added points and keeps the drive",
          len(drives_of(tank_of(cancelled_ext))) == 1 and drives_of(tank_of(cancelled_ext))[0].get("points") == 2)

    # The user's Ctrl+Z of 2026-12-08 with the walk tool (it read past the end of his walks): the same for drives.
    mid = lab(f"{draw_two}; run undo; wait; wait", state="vehicles-apart")
    check("undo while drawing takes the drive away and the editor goes on", bool(mid) and drives_of(tank_of(mid)) == [])
    fresh = lab(f"{draw_two}; run undo; wait; move {c}; down; up; wait", state="vehicles-apart")
    check("and the tool's next click starts a new drive",
          len(drives_of(tank_of(fresh))) == 1 and drives_of(tank_of(fresh))[0].get("points") == 1)
    again = lab(f"{draw_two}; enter; enter up; wait; run draw-drive; wait; move {c}; down; up; wait", state="vehicles-apart")
    first, second = (drives_of(tank_of(again)) + [{}, {}])[:2]
    check("the tool again draws a second drive, after the first",
          len(drives_of(tank_of(again))) == 2 and second.get("start", 0) >= first.get("start", 0) + first.get("frames", 0))

    late = lab(f"run to-end; wait; {draw_two}", state="vehicles-apart")
    late_drives = drives_of(tank_of(late))
    check("a drive past the end of the film makes the film long enough for it",
          len(late_drives) == 1 and late.get("length") == late_drives[0].get("start", 0) + late_drives[0].get("frames", 0)
          and late.get("length", 0) > start.get("length", 0))

    point = lab(f"{draw_two}; enter; enter up; wait", state="vehicles-apart")
    drive = (drives_of(tank_of(point)) or [{}])[0]
    dragged = lab(f"{draw_two}; enter; enter up; wait; move {point_at(drive, 1)}; down; wait; move {c}; wait; up; wait",
                  state="vehicles-apart")
    moved = (drives_of(tank_of(dragged)) or [{}])[0]
    check("a point of the shown vehicle's drive is dragged along the ground",
          moved.get("points") == 2 and apart(moved.get("where", [[0, 0, 0]] * 2)[1], drive.get("where", [[0, 0, 0]] * 2)[1]) > 1
          and apart(moved.get("where", [[0, 0, 0]])[0], drive.get("where", [[0, 0, 0]])[0]) < 0.001)
    check("in one undo step, the tank left where it stands",
          dragged.get("undo") == "Move drive point" and same_place(tank_of(dragged), tank))
    picked = lab(f"{draw_two}; enter; enter up; wait; move {point_at(drive, 1)}; down; up; wait; run unkey; wait",
                 state="vehicles-apart")
    check("Delete after a click on a point removes that point, and leaves the tank",
          len(drives_of(tank_of(picked))) == 1 and drives_of(tank_of(picked))[0].get("points") == 1
          and len(vehicles(picked)) == 2)


def test_drawing_a_flight() -> None:
    # "vehicle-flight": a UH-60 with a flight of three points 20 m up, from frame 60; the camera looks a little up.
    start = lab("wait", state="vehicle-flight")
    heli = vehicle(start, "UH-60 Black Hawk")
    flight = (drives_of(heli) or [{}])[0]
    check("the lab's helicopter has its flight", flight.get("points") == 3)
    ground = heli.get("y", 0.0)
    a, b = in_picture(start, 0.30, 0.82), in_picture(start, 0.20, 0.76)

    def new_points(result: dict) -> list:
        found = drives_of(vehicle(result, "UH-60 Black Hawk"))
        return found[1].get("where", []) if len(found) == 2 else []

    one = lab(f"run draw-drive; wait; move {a}; down; up; wait", state="vehicle-flight")
    points = new_points(one)
    check("a flight's new point is 30 m over the ground under the pointer, a helicopter's height",
          len(points) == 1 and abs(points[0][1] - (ground + 30)) < 0.01)
    chip = lab("run draw-drive; wait", state="vehicle-flight")
    plus, minus = named(chip, "drive:height+"), named(chip, "drive:height-")
    check("the tool's chip has a height's - and +", plus[2] > plus[0] and minus[2] > minus[0]
          and within(plus, box(chip, "monitor_at")))
    higher = new_points(lab(f"run draw-drive; wait; move {middle_of(plus)}; down; up; wait; move {a}; down; up; wait",
                            state="vehicle-flight"))
    check("+ puts the next point 5 m higher", len(higher) == 1 and abs(higher[0][1] - (ground + 35)) < 0.01)
    lower = new_points(lab(f"run draw-drive; wait; move {middle_of(minus)}; down; up; wait; move {a}; down; up; wait",
                           state="vehicle-flight"))
    check("- 5 m lower", len(lower) == 1 and abs(lower[0][1] - (ground + 25)) < 0.01)
    wheeled = new_points(lab(f"run draw-drive; wait; move {a}; wheel 2; wait; down; up; wait", state="vehicle-flight"))
    check("the wheel over the picture changes the height too", len(wheeled) == 1 and abs(wheeled[0][1] - (ground + 40)) < 0.01)
    both = new_points(lab(f"run draw-drive; wait; move {a}; down; up; wait; move {middle_of(plus)}; down; up; wait; "
                          f"move {b}; down; up; wait", state="vehicle-flight"))
    check("a height changed while drawing is the next point's; the one put down keeps its own",
          len(both) == 2 and abs(both[0][1] - (ground + 30)) < 0.01 and abs(both[1][1] - (ground + 35)) < 0.01)

    # Each point of a flight is drawn up in the air with a stalk down to its shadow on the ground.
    heli_id = heli.get("id")
    point = f"drive-point:{heli_id}:0:0"
    check("opening the vehicle page leaves an unselected flight hidden", named(start, point)[2] == 0)
    track = named(start, f"track:{heli_id}")
    select = f"move {track[0] + 8:.0f},{(track[1] + track[3]) / 2:.0f}; down; up; wait"
    selected = lab(select, state="vehicle-flight")
    lifted, shadow = named(selected, point), named(selected, f"drive-shadow:{heli_id}:0:0")
    check("a flight's point is drawn where it flies", lifted[2] > lifted[0] and
          screen_apart(centre(lifted), flight.get("at", [[0, 0]])[0]) < 2)
    check("with its shadow below it on the ground", shadow[2] > shadow[0] and centre(shadow)[1] > centre(lifted)[1] + 10)
    empty = in_picture(start, 0.18, 0.60)
    deselected = lab(f"{select}; move {empty}; down; up; wait", state="vehicle-flight")
    check("clicking empty ground hides the flight again", named(deselected, point)[2] == 0)

    raise_button, lower_button = named(start, "drive:raise"), named(start, "drive:lower")
    check("the page raises and lowers a flight", within(raise_button, box(start, "properties_at"))
          and within(lower_button, box(start, "properties_at")))
    raised = (drives_of(vehicle(lab(f"move {middle_of(raise_button)}; down; up; wait", state="vehicle-flight"),
                                "UH-60 Black Hawk")) or [{}])[0]
    check("Raise lifts every point of it 5 m", [round(p[1] - q[1], 3) for p, q in zip(raised.get("where", []), flight.get("where", []))]
          == [5.0, 5.0, 5.0])
    lowered = (drives_of(vehicle(lab(f"move {middle_of(lower_button)}; down; up; wait", state="vehicle-flight"),
                                 "UH-60 Black Hawk")) or [{}])[0]
    check("Lower brings them 5 m down", [round(p[1] - q[1], 3) for p, q in zip(lowered.get("where", []), flight.get("where", []))]
          == [-5.0, -5.0, -5.0])
    rolling = named(start, "drive:rolling-start")
    rolled = (drives_of(vehicle(lab(f"move {middle_of(rolling)}; down; up; wait", state="vehicle-flight"),
                                "UH-60 Black Hawk")) or [{}])[0]
    check("Rolling start sets it off at speed", flight.get("rolling_start") is False and rolled.get("rolling_start") is True
          and rolled.get("frames", 0) < flight.get("frames", 0))


def test_a_vehicle_on_its_drive() -> None:
    # "vehicle-drive": the M1 Abrams with a drive of three points from frame 60 (29 m), the playhead at 340.
    start = lab("wait", state="vehicle-drive")
    tank = tank_of(start)
    drive = (drives_of(tank) or [{}])[0]
    track_at, mark_at = tank.get("track_at") or [-1, -1], tank.get("at") or [-1, -1]
    check("the lab has the tank on its drive at the playhead", tank.get("tracked") is True and screen_apart(track_at, mark_at) > 20)
    check("away from the drive's points (the test presses on it there)",
          all(screen_apart(track_at, p) > 14 for p in drive.get("at", [])))
    drawn = named(start, f"vehicle:{tank.get('id')}")
    check("the editor draws it where its track has it, not on its mark", screen_apart(centre(drawn), track_at) < 2)
    mark = named(start, f"vehicle-mark:{tank.get('id')}")
    check("and its mark dim where it set off", screen_apart(centre(mark), mark_at) < 2)
    home = lab("run to-start; wait", state="vehicle-drive")
    check("before its drive it stands on its mark", screen_apart(centre(named(home, f"vehicle:{tank.get('id')}")), mark_at) < 2)

    press = f"{track_at[0]:.0f},{track_at[1]:.0f}"
    to = f"{track_at[0] + 40:.0f},{track_at[1] + 12:.0f}"
    dragged = lab(f"move {press}; down; wait; move {to}; wait; up; wait", state="vehicle-drive")
    after = tank_of(dragged)
    shift = moved_by(tank, after)
    check("a drag of a vehicle with a drive moves it", math.hypot(shift[0], shift[2]) > 0.5 and dragged.get("undo") == "Move vehicle")
    new_points = (drives_of(after) or [{}])[0].get("where", [])
    check("and every point of its drive with it, by as much",
          len(new_points) == 3 and all(apart(tuple(q[i] - p[i] for i in range(3)), shift) < 0.001
                                       for p, q in zip(drive.get("where", []), new_points)))
    check("its drive starts when it did", (drives_of(after) or [{}])[0].get("start") == drive.get("start"))
    alone = lab(f"alt on; move {press}; down; wait; move {to}; wait; up; wait; alt off", state="vehicle-drive")
    check("with Alt held the mark moves alone",
          math.hypot(*moved_by(tank, tank_of(alone))[::2]) > 0.5
          and (drives_of(tank_of(alone)) or [{}])[0].get("where") == drive.get("where"))
    undone = lab(f"move {press}; down; wait; move {to}; wait; up; wait; run undo; wait", state="vehicle-drive")
    check("one undo puts the mark and the drive back", same_place(tank_of(undone), tank)
          and (drives_of(tank_of(undone)) or [{}])[0].get("where") == drive.get("where"))

    # Its speed on its page: the slider's ends are the slowest and the fastest a tank goes.
    speed = named(start, "drive:speed")
    check("the page has the drive's speed", within(speed, box(start, "properties_at")))
    slow = lab(f"move {speed[0] + 1:.0f},{(speed[1] + speed[3]) / 2:.0f}; down; up; wait", state="vehicle-drive")
    fast = lab(f"move {speed[2] - 1:.0f},{(speed[1] + speed[3]) / 2:.0f}; down; up; wait", state="vehicle-drive")
    slow_drive, fast_drive = (drives_of(tank_of(slow)) or [{}])[0], (drives_of(tank_of(fast)) or [{}])[0]
    check("the slowest makes it longer", 0 < slow_drive.get("speed", 0) < 1.5 and slow_drive.get("frames", 0) > drive.get("frames", 0))
    # 29 m is too short for a tank to gather its own 8 m/s (core/drive_plan.h DriveSeconds): asked to go faster
    # it still takes as long, as a real one would. A drive long enough is made quicker (test_drive_lanes).
    check("the fastest is kept, and a drive too short to reach it takes as long as before",
          fast_drive.get("speed", 0) > 18 and fast_drive.get("frames", 0) == drive.get("frames", 0))
    check("each one undo step", slow.get("undo") == "Change drive speed")
    removed = lab(f"move {middle_of(named(start, 'drive:remove'))}; down; up; wait", state="vehicle-drive")
    check("Remove takes the drive away and leaves the tank", drives_of(tank_of(removed)) == [] and same_place(tank_of(removed), tank))

    # "vehicle-drive-tool": the same, the tool on, the playhead inside the drive. A drive drawn now cannot set off
    # while the tank is still on the first: it goes where that one ends (core/drive_plan.h SettleDrives).
    tool = lab("wait", state="vehicle-drive-tool")
    check("the tool's chip is up for the tank", tool.get("drive_tool") == tank.get("id")
          and within(named(tool, "drive:done"), box(tool, "monitor_at")))
    second = lab(f"move {in_picture(tool, 0.30, 0.80)}; down; up; wait", state="vehicle-drive-tool")
    both = drives_of(tank_of(second))
    check("a drive drawn from inside another sets off where that one ends",
          len(both) == 2 and both[1].get("start") == both[0].get("start", 0) + both[0].get("frames", 0)
          and both[0].get("where") == drive.get("where"))


def test_a_vehicles_explosions() -> None:
    near = lab("wait", state="vehicle-reaction")
    x, y, _, _ = named(near, "cue-explode")
    burst = f"move {x+35:.0f},{y+10:.0f}; down; up; wait; wait"
    asked = lab(burst, state="vehicle-reaction")
    check("a nearby soldier gets a choice before any animation is added",
          named(asked, "reaction-add")[2] > 0 and not asked["actors"][0]["clips"])
    accept = burst + f"; move {middle_of(named(asked, 'reaction-add'))}; down; up; wait; wait"
    accepted = lab(accept, state="vehicle-reaction")
    reactions = accepted["actors"][0]["clips"]
    check("the reaction faces the source and begins on the burst", len(reactions) == 1 and
          reactions[0]["label"].endswith("React_Explosion_From_Back_01") and
          reactions[0]["start"] == tank_of(accepted)["cues"][0] == accepted["playhead"])
    undone = lab(accept + "; run undo; wait; wait", state="vehicle-reaction")
    check("undo keeps the explosion without offering the animation again", tank_of(undone)["cues"] == [0]
          and not undone["actors"][0]["clips"] and not named(undone, "reaction-add")[2])
    declined = lab(burst + f"; move {middle_of(named(asked, 'reaction-skip'))}; down; up; wait; wait",
                   state="vehicle-reaction")
    check("declining preserves both tracks", tank_of(declined)["cues"] == [0] and
          not declined["actors"][0]["clips"] and not named(declined, "reaction-add")[2])
    # "vehicle-cue": the tank with two Explode cues (frames 260 and 420), its page and its lane. Explode here
    # puts one at the playhead; a row's Here moves it; its x takes it away; every one is a step of undo.
    start = lab("wait", state="vehicle-cue")
    tank = tank_of(start)
    check("the lab has the tank with its two cues", tank.get("cues") == [260, 420])
    check("a burst on its lane for each", all(named(start, f"cue:{tank.get('id')}:{i}")[2] > 0 for i in range(2)))
    lane = named(start, f"track:{tank.get('id')}")
    check("vehicles have no separate explosion row toggle", named(start, f"effect-open:{tank.get('id')}")[2] == 0)
    for i, frame in enumerate((260, 420)):
        marker = named(start, f"cue:{tank.get('id')}:{i}")
        check("the explosion is a point on the vehicle row",
              lane[1] <= marker[1] < marker[3] <= lane[3] and 0 < marker[2] - marker[0] <= lane[3] - lane[1])
        picked = lab(f"move {middle_of(marker)}; down; up; wait", state="vehicle-cue")
        check("clicking an explosion seeks to its frame", picked.get("playhead") == frame and
              tank_of(picked).get("cues") == [260, 420])
    monitor = lab("run camera-monitor; wait", state="vehicle-cue")
    check("the camera framing monitor opens independently", named(monitor, "camera-monitor")[2] > 0)
    closed = lab("run camera-monitor; wait; run camera-monitor; wait", state="vehicle-cue")
    check("the camera monitor can be closed", named(closed, "camera-monitor")[2] == 0)
    explode = named(start, "cue-explode")
    check("the page has Explode here", explode[2] > explode[0])
    added = lab(f"move {middle_of(explode)}; down; up; wait", state="vehicle-cue")
    check("Explode here puts a cue at the playhead (340), in order", tank_of(added).get("cues") == [260, 340, 420])
    again = lab(f"move {middle_of(explode)}; down; up; wait; move {middle_of(explode)}; down; up; wait", state="vehicle-cue")
    check("and not a second at the same frame", tank_of(again).get("cues") == [260, 340, 420])
    undone = lab(f"move {middle_of(explode)}; down; up; wait; run undo; wait", state="vehicle-cue")
    check("one undo takes it away again", tank_of(undone).get("cues") == [260, 420])
    here = named(start, "cue-here:0")
    moved = lab(f"move {middle_of(here)}; down; up; wait", state="vehicle-cue")
    check("Here moves the first cue to the playhead", tank_of(moved).get("cues") == [340, 420])
    gone = named(start, "cue-remove:0")
    removed = lab(f"move {middle_of(gone)}; down; up; wait", state="vehicle-cue")
    check("the x takes a cue away", tank_of(removed).get("cues") == [420])
    back = lab(f"move {middle_of(gone)}; down; up; wait; run undo; wait", state="vehicle-cue")
    check("and one undo brings it back", tank_of(back).get("cues") == [260, 420])
    # Dragged along the lane (Alt held: where the pointer says): the first burst 60 points on, one step of undo.
    burst = named(start, f"cue:{tank.get('id')}:0")
    bx, by = (burst[0] + burst[2]) / 2, (burst[1] + burst[3]) / 2
    dragged = lab(f"alt on; move {bx:.0f},{by:.0f}; down; move {bx + 30:.0f},{by:.0f}; move {bx + 60:.0f},{by:.0f}; up; wait; alt off",
                  state="vehicle-cue")
    moved_cues = tank_of(dragged).get("cues") or []
    check("a burst dragged along its lane moves its cue", len(moved_cues) == 2 and 260 < moved_cues[0] < 420)
    check("dragging a vehicle cue leaves the playhead where it is", dragged.get("playhead") == start.get("playhead"))
    undragged = lab(f"alt on; move {bx:.0f},{by:.0f}; down; move {bx + 30:.0f},{by:.0f}; move {bx + 60:.0f},{by:.0f}; up; wait; alt off; "
                    f"run undo; wait", state="vehicle-cue")
    check("and one undo puts it back", tank_of(undragged).get("cues") == [260, 420])
    # Clicking a marker selects it for Delete. Undo restores it.
    del_cue = lab(f"move {bx:.0f},{by:.0f}; down; up; wait; run unkey; wait", state="vehicle-cue")
    check("Delete removes the picked explosion marker from the timeline", tank_of(del_cue).get("cues") == [420])
    del_cue_undo = lab(f"move {bx:.0f},{by:.0f}; down; up; wait; run unkey; wait; run undo; wait", state="vehicle-cue")
    check("and one undo restores the deleted explosion marker", tank_of(del_cue_undo).get("cues") == [260, 420])


def test_drive_lanes() -> None:
    # "vehicle-drive-lanes": the tank with a drive from 60, a Marauder with drives from 30 and 400 (91 m, long
    # enough for it to reach its speed and more).
    start = lab("wait", state="vehicle-drive-lanes")
    tank, car = tank_of(start), vehicle(start, "Marauder")
    heli = vehicles(lab("wait", state="vehicle-flight"))[0]
    icons = {item.get("icon") for item in (tank, car, heli)}
    check("the tank, car and helicopter have distinct icons", None not in icons and len(icons) == 3)
    t, c = tank.get("id"), car.get("id")
    bars = {name: named(start, name) for name in (f"drive-bar:{t}:0", f"drive-bar:{c}:0", f"drive-bar:{c}:1")}
    timeline = box(start, "timeline_at")
    check("each drive is a bar on the timeline", all(within(bar, timeline) for bar in bars.values()))
    tank_lane, car_lane = named(start, f"track:{t}"), named(start, f"track:{c}")
    check("in its vehicle's own lane", tank_lane[3] > tank_lane[1] and car_lane[1] >= tank_lane[3] - 1 and
          all(lane[1] - 1 <= centre(bars[name])[1] <= lane[3] + 1
              for name, lane in ((f"drive-bar:{t}:0", tank_lane), (f"drive-bar:{c}:0", car_lane), (f"drive-bar:{c}:1", car_lane))))
    second = drives_of(car)[1] if len(drives_of(car)) == 2 else {}
    bar = bars[f"drive-bar:{c}:1"]
    per_frame = (bar[2] - bar[0]) / max(1, second.get("frames", 1))
    lane_x = bar[0] - second.get("start", 0) * per_frame
    mid = centre(bar)
    check("its bar is as long as the drive lasts", second.get("frames", 0) > 30 and per_frame > 0.2)

    def dragged_to(frame: float) -> str:
        return f"{mid[0] + (frame - second.get('start', 0)) * per_frame:.1f},{mid[1]:.0f}"

    moved = lab(f"move {mid[0]:.1f},{mid[1]:.0f}; down; wait; move {dragged_to(372)}; wait; up; wait", state="vehicle-drive-lanes")
    check("a drag moves the drive's start", near((drives_of(vehicle(moved, "Marauder")) + [{}, {}])[1].get("start"), 372, 1))
    check("in one undo step", moved.get("undo") == "Move drive")
    check("and picks it", moved.get("drive_picked") == [c, 1])
    # The key at 330 is two frames off: it lands on it (core/timeline_snap.h), Alt held it does not.
    snapped = lab(f"move {mid[0]:.1f},{mid[1]:.0f}; down; wait; move {dragged_to(332)}; wait; up; wait", state="vehicle-drive-lanes")
    check("near a key it snaps to it", (drives_of(vehicle(snapped, "Marauder")) + [{}, {}])[1].get("start") == 330)
    free = lab(f"alt on; move {mid[0]:.1f},{mid[1]:.0f}; down; wait; move {dragged_to(332)}; wait; up; wait; alt off",
               state="vehicle-drive-lanes")
    check("Alt held, it goes where the pointer says", near((drives_of(vehicle(free, "Marauder")) + [{}, {}])[1].get("start"), 332, 1))

    # A vehicle drives one drive at a time (core/drive_plan.h SettleDrives): dragged onto the drive before it, a
    # drive waits for that one to end; one slowed until it would run into the next pushes that one along.
    first = (drives_of(car) + [{}])[0]
    first_end = first.get("start", 0) + first.get("frames", 0)
    onto = lab(f"alt on; move {mid[0]:.1f},{mid[1]:.0f}; down; wait; move {dragged_to(first.get('start', 0) + 40)}; wait; up; wait; "
               f"alt off", state="vehicle-drive-lanes")
    waited = drives_of(vehicle(onto, "Marauder")) + [{}, {}]
    check("dragged onto the drive before it, it sets off where that one ends",
          first_end > 40 and waited[1].get("start") == first_end and waited[0].get("start") == first.get("start"))
    check("and stays the one picked", onto.get("drive_picked") == [c, 1])
    first_bar = bars[f"drive-bar:{c}:0"]
    row_y = centre(first_bar)[1]
    past_next = lane_x + (second.get("start", 0) + 100) * per_frame
    pushed = lab(f"alt on; move {first_bar[2] - 2:.1f},{row_y:.0f}; down; wait; move {past_next:.1f},{row_y:.0f}; wait; up; wait; "
                 f"alt off", state="vehicle-drive-lanes")
    slowed = drives_of(vehicle(pushed, "Marauder")) + [{}, {}]
    check("its end dragged past the next drive's start pushes that one along",
          slowed[0].get("start", 0) + slowed[0].get("frames", 0) > second.get("start", 0)
          and slowed[1].get("start") == slowed[0].get("start", 0) + slowed[0].get("frames", 0)
          and slowed[1].get("frames") == second.get("frames"))

    end = f"{bar[2] - 2:.1f},{mid[1]:.0f}"
    shorter = lab(f"move {end}; down; wait; move {bar[2] - 2 - 20 * per_frame:.1f},{mid[1]:.0f}; wait; up; wait",
                  state="vehicle-drive-lanes")
    quick = (drives_of(vehicle(shorter, "Marauder")) + [{}, {}])[1]
    check("its end dragged in makes it go faster", quick.get("speed", 0) > 14 and quick.get("frames", 0) < second.get("frames", 0))
    check("as one undo step", shorter.get("undo") == "Change drive speed")
    longer = lab(f"move {end}; down; wait; move {bar[2] - 2 + 30 * per_frame:.1f},{mid[1]:.0f}; wait; up; wait",
                 state="vehicle-drive-lanes")
    slow = (drives_of(vehicle(longer, "Marauder")) + [{}, {}])[1]
    check("dragged out, slower", 0 < slow.get("speed", 0) < 14 and slow.get("frames", 0) > second.get("frames", 0))
    past = lab(f"move {end}; down; wait; move {bar[0] + 3:.1f},{mid[1]:.0f}; wait; up; wait", state="vehicle-drive-lanes")
    fastest = (drives_of(vehicle(past, "Marauder")) + [{}, {}])[1]
    # It cannot do 91 m in a few frames: it goes as fast as makes the run shortest (faster than that it would
    # spend longer gathering and losing speed than it gains, core/drive_plan.h SpeedForSeconds), and its bar
    # stays as long as that takes.
    check("dragged in past what it can make, it goes as quick as it can, and its bar is as long as that takes",
          14 < fastest.get("speed", 0) <= 33 and 3 < fastest.get("frames", 0) <= quick.get("frames", 0))
    further = lab(f"move {end}; down; wait; move {bar[0] + 3:.1f},{mid[1]:.0f}; wait; move {bar[0] + 1:.1f},{mid[1]:.0f}; wait; "
                  f"up; wait", state="vehicle-drive-lanes")
    check("further in it stays at its shortest",
          (drives_of(vehicle(further, "Marauder")) + [{}, {}])[1].get("frames") == fastest.get("frames"))
    check("a bar's drag leaves the other vehicle's drive as it was",
          (drives_of(tank_of(past)) or [{}])[0].get("start") == (drives_of(tank) or [{}])[0].get("start"))

    jumped = lab(f"move {mid[0]:.1f},{mid[1]:.0f}; down; up; down; up; wait", state="vehicle-drive-lanes")
    check("a double click on a bar goes to the drive's start", jumped.get("playhead") == second.get("start"))
    removed = lab(f"move {mid[0]:.1f},{mid[1]:.0f}; down; up; wait; run unkey; wait", state="vehicle-drive-lanes")
    check("Delete after a click on a bar removes that drive", len(drives_of(vehicle(removed, "Marauder"))) == 1
          and (drives_of(vehicle(removed, "Marauder")) or [{}])[0].get("start") == (drives_of(car) or [{}])[0].get("start"))
    check("and leaves the vehicle", len(vehicles(removed)) == 2 and removed.get("drive_picked") == [0, -1])
    shown = lab(f"move {centre(car_lane)[0]:.0f},{centre(car_lane)[1]:.0f}; down; up; wait", state="vehicle-drive-lanes")
    check("a click on a vehicle's lane name shows it on its page", shown.get("shown_vehicle") == c)
    check("the lab's frame width agrees with the lane", abs(lane_x - (bars[f"drive-bar:{c}:0"][0]
                                                                    - (drives_of(car) or [{}])[0].get("start", 0) * per_frame)) < 2)


def test_a_drive_running_into_something() -> None:
    # "vehicle-drive-clash": the tank's drive from frame 30 runs into a UH-60 standing across its way, past Actor 1.
    start = lab("wait", state="vehicle-drive-clash")
    tank, heli = tank_of(start), vehicle(start, "UH-60 Black Hawk")
    him = (actors(start) or [{}])[0]
    clashes = [one for one in start.get("clashes", []) if one.get("item") == tank.get("id")]
    check("the bake holds the tank where it would run into the helicopter",
          len(clashes) == 1 and clashes[0].get("blocker") == heli.get("id") and clashes[0].get("still") is False)
    warned = [one for one in start.get("drive_warnings", []) if one.get("item") == tank.get("id") and one.get("actor") == him.get("id")]
    check("and tells of the actor it passes through", len(warned) >= 1)
    note = named(start, "drive:clash")
    check("the page says where it stops, and why", within(note, box(start, "properties_at")))
    went = lab(f"move {middle_of(note)}; down; up; wait", state="vehicle-drive-clash")
    check("a click on it goes to where it stops", bool(clashes) and went.get("playhead") == clashes[0].get("frame"))
    warning = named(start, "drive:warning:0")
    check("the page tells of the actor", within(warning, box(start, "properties_at")))
    first_warned = min((one.get("frame", 0) for one in warned), default=-1)
    told = lab(f"move {middle_of(warning)}; down; up; wait", state="vehicle-drive-clash")
    check("a click on that goes to where it reaches him", told.get("playhead") == first_warned)
    track = named(start, f"track:{tank.get('id')}")
    picked = lab(f"move {track[0] + 8:.0f},{(track[1] + track[3]) / 2:.0f}; down; up; wait", state="vehicle-drive-clash")
    marker = named(picked, f"clash:{tank.get('id')}")
    check("the picture marks where it stops", within(marker, box(start, "monitor_at"), slack=20))
    lanes = named(start, f"track:{him.get('id')}"), named(start, f"track:{tank.get('id')}")
    check("the vehicles' lanes come after the actors'", lanes[0][3] > lanes[0][1] and lanes[1][1] >= lanes[0][3] - 1)


def test_the_drive_tool_gives_way() -> None:
    # "vehicle-walk": Actor 1 on his mark, the tank ahead to his right; the Actor page on him.
    start = lab("wait", state="vehicle-walk")
    clear = in_picture(start, 0.40, 0.86)
    walk_then = lab(f"run draw-drive; wait; run draw-walk; wait; move {clear}; down; up; wait", state="vehicle-walk")
    check("the walk tool ends the drive tool", walk_then.get("drive_tool") == 0 and len(walks(walk_then)) == 1
          and drives_of(tank_of(walk_then)) == [])
    drive_then = lab(f"run draw-walk; wait; run draw-drive; wait; move {clear}; down; up; wait", state="vehicle-walk")
    check("and the drive tool the walk tool", drive_then.get("drive_tool") == tank_of(start).get("id")
          and walks(drive_then) == [] and len(drives_of(tank_of(drive_then))) == 1)

    apart_ = lab("wait", state="vehicles-apart")
    lit = lab("run draw-drive; wait; run add-light; wait", state="vehicles-apart")
    check("picking a light ends the drive tool", lit.get("drive_tool") == 0)
    gone = lab(f"run draw-drive; wait; move {in_picture(apart_, 0.35, 0.62)}; down; up; wait; run remove-vehicle; wait",
               state="vehicles-apart")
    check("removing the vehicle ends its drive tool", gone.get("drive_tool") == 0 and len(vehicles(gone)) == 1)

    gun = lab("wait", state="vehicle-gun")
    check("a gun's page has no Draw a drive", named(gun, "drive:draw") == (0, 0, 0, 0) and len(vehicles(gun)) == 1)
    tried = lab("run draw-drive; wait", state="vehicle-gun")
    check("and the action says it stays where it is put",
          tried.get("drive_tool") == 0 and "stays where it is put" in tried.get("said", ""))
    tank_page = lab("wait", state="vehicle-drive")
    check("a tank's page has Draw a drive", within(named(tank_page, "drive:draw"), box(tank_page, "properties_at")))


def test_the_panels_edges() -> None:
    # The panels can be resized: the outliner's right edge, the properties panel's left edge and the timeline's top
    # drag their panel's size; a double click gives it back to the layout. The top bar is the window's
    # title bar and keeps its height.
    start = lab("wait")
    outliner, properties, timeline = box(start, "outliner_at"), box(start, "properties_at"), box(start, "timeline_at")
    check("the panels are where the layout puts them, with no size of their own",
          outliner[2] > 0 and properties[0] > outliner[2] and timeline[1] > 0 and start.get("panel_sizes") == [0, 0, 0])
    scale = float(SCALE)
    middle_y = (outliner[1] + outliner[3]) / 2
    left_edge, right_edge, top_edge = outliner[2], properties[0], timeline[1]
    picture_x = (outliner[2] + properties[0]) / 2
    left_at = f"{left_edge + 1:.0f},{middle_y:.0f}"
    right_at = f"{right_edge - 2:.0f},{middle_y:.0f}"
    top_at = f"{picture_x:.0f},{top_edge + 2:.0f}"

    # Under the pointer the edge says it can be dragged; elsewhere nothing changes.
    check("over the outliner's edge the pointer is a sideways resize", lab(f"move {left_at}; wait").get("cursor") == "resize-ew")
    check("over the properties' edge too", lab(f"move {right_at}; wait").get("cursor") == "resize-ew")
    check("over the timeline's top the pointer resizes up and down", lab(f"move {top_at}; wait").get("cursor") == "resize-ns")
    check("over the picture it is the arrow", lab(f"move {picture_x:.0f},{middle_y:.0f}; wait").get("cursor") == "arrow")

    # A drag puts the edge where the pointer goes, live, and keeps the size in units when let go.
    held = lab(f"move {left_at}; down; move {left_edge + 21:.0f},{middle_y:.0f}; move {left_edge + 41:.0f},{middle_y:.0f}")
    check("the outliner follows the drag before it is let go", near(int(box(held, "outliner_at")[2]), int(left_edge + 40)))
    check("and the pointer stays a resize while held", held.get("cursor") == "resize-ew")
    left = lab(f"move {left_at}; down; move {left_edge + 21:.0f},{middle_y:.0f}; move {left_edge + 41:.0f},{middle_y:.0f}; up")
    check("a dragged outliner keeps its width", near(int(box(left, "outliner_at")[2]), int(left_edge + 40)))
    check("kept in units, at the editor's scale", near(left.get("panel_sizes", [0])[0], round((left_edge + 40) / scale)))
    right = lab(f"move {right_at}; down; move {right_edge - 32:.0f},{middle_y:.0f}; move {right_edge - 62:.0f},{middle_y:.0f}; up")
    wide = box(right, "properties_at")
    check("a dragged properties panel keeps its width", near(int(wide[2] - wide[0]), int(properties[2] - properties[0] + 60)))
    check("its size kept", near(right.get("panel_sizes", [0, 0])[1], round((properties[2] - properties[0] + 60) / scale)))
    taller = lab(f"move {top_at}; down; move {picture_x:.0f},{top_edge - 28:.0f}; move {picture_x:.0f},{top_edge - 48:.0f}; up")
    tall = box(taller, "timeline_at")
    check("a dragged timeline keeps its height", near(int(tall[3] - tall[1]), int(timeline[3] - timeline[1] + 50)))
    check("its size kept", near(taller.get("panel_sizes", [0, 0, 0])[2], round((timeline[3] - timeline[1] + 50) / scale)))
    check("the timeline's edge is above its buttons: the playhead stays", taller.get("playhead") == start.get("playhead"))
    check("the top bar keeps its height", box(taller, "top_at")[3] == box(start, "top_at")[3])

    # A press that does not move is no drag; a drag stops where the panel's content needs it to.
    still = lab(f"move {left_at}; down; up; wait")
    check("a click on an edge leaves the size to the layout", still.get("panel_sizes") == [0, 0, 0])
    least = lab(f"move {left_at}; down; move {left_edge - 40:.0f},{middle_y:.0f}; move 5,{middle_y:.0f}; up")
    check("the outliner is no narrower than its rows need (200 units)",
          least.get("panel_sizes", [0])[0] == 200 and near(int(box(least, "outliner_at")[2]), round(200 * scale)))
    # The sides together take at most 55 percent of the width before the frame is fitted; the
    # properties panel's drag stops there, the outliner as it was.
    most = lab(f"move {right_at}; down; move {right_edge - 100:.0f},{middle_y:.0f}; move 5,{middle_y:.0f}; up")
    room = math.floor(start.get("width", 0) * 0.55) - (outliner[2] - outliner[0])
    check("a drag stops where the picture keeps its share of the width",
          near(most.get("panel_sizes", [0, 0])[1], round(room / scale)))

    # A double click on the edge gives the panel back the size it takes by itself.
    moved = f"{left_edge + 41:.0f},{middle_y:.0f}"
    reset = lab(f"move {left_at}; down; move {left_edge + 21:.0f},{middle_y:.0f}; move {moved}; up; wait; wait; wait; wait; "
                f"wait; wait; wait; down; up; down; up; wait")
    check("a double click on a sized edge gives its size back",
          reset.get("panel_sizes") == [0, 0, 0] and near(int(box(reset, "outliner_at")[2]), int(left_edge)))


def rig_choice(result: dict, index: int) -> str:
    """The middle of a Mode choice of the Camera page's Actor section: 0 Own, 1 Watch, 2 Follow, 3 Eyes."""
    return along(box(result, "rig_mode_at"), (index + 0.5) / 4)


def rig_list_row(result: dict, index: int) -> str:
    """The middle of a row of the list the actor's box opens: 0 None, then the film's actors."""
    left, top, right, bottom = box(result, "rig_list_at")
    rows = 3                     # None, Actor 1, Actor 2 in the lab's camera states
    pad = 6 * float(SCALE)       # the list's padding, above and below
    gap = 8 * float(SCALE)       # between its rows
    height = (bottom - top - 2 * pad - (rows - 1) * gap) / rows
    return f"{left + (right - left) * 0.3:.0f},{top + pad + index * (height + gap) + height / 2:.0f}"


def test_a_camera_that_works_with_an_actor() -> None:
    # Idea 7 of the actor ideas (2026-12-08): a camera that watches an actor, rides with him or sees
    # through his eyes, chosen on the Camera page (core/camera_rig.h).
    start = lab("wait", state="camera-rig-own")
    first, second = (actor.get("id") for actor in actors(start)[:2])
    check("the Camera page shows the Actor section",
          box(start, "rig_mode_at")[2] > box(start, "rig_mode_at")[0] and box(start, "rig_actor_at")[3] > 0)
    watched = lab(f"move {rig_choice(start, 1)}; down; up; wait", state="camera-rig-own")
    check("Watch takes the film's actor with a mark", watched.get("rig") == "watch" and watched.get("subject") == first)
    check("and marks each of its keys with where he stands", watched.get("anchored") == 4)
    check("in one step of undo", watched.get("undo") == "Watch Actor 1")
    undone = lab(f"move {rig_choice(start, 1)}; down; up; wait; run undo", state="camera-rig-own")
    check("which an undo takes back",
          undone.get("rig") == "own" and undone.get("subject") == 0 and undone.get("anchored") == 0)

    shown = lab("wait", state="camera-watch")
    follows = lab(f"move {rig_choice(shown, 2)}; down; up; wait", state="camera-watch")
    check("Follow rides with the same actor, its keys marked as they were",
          follows.get("rig") == "follow" and follows.get("subject") == first and follows.get("anchored") == 4)
    eyes = lab(f"move {rig_choice(shown, 3)}; down; up; wait", state="camera-watch")
    check("Eyes sees through his", eyes.get("rig") == "eyes" and eyes.get("subject") == first)
    own = lab(f"move {rig_choice(shown, 0)}; down; up; wait", state="camera-watch")
    check("Own flies its keys, and keeps the actor for later", own.get("rig") == "own" and own.get("subject") == first)

    actor_box = middle_of(box(shown, "rig_actor_at"))
    opened = lab(f"move {actor_box}; down; up; wait", state="camera-watch")
    check("the actor's box opens a list of the film's actors", box(opened, "rig_list_at")[3] > box(opened, "rig_list_at")[1])
    other = lab(f"move {actor_box}; down; up; wait; move {rig_list_row(opened, 2)}; down; up; wait", state="camera-watch")
    check("a click on another actor watches him", other.get("rig") == "watch" and other.get("subject") == second)
    check("and his keys are not marked where the film does not place him (Actor 2 has no mark)",
          other.get("anchored") == 0)
    nobody = lab(f"move {actor_box}; down; up; wait; move {rig_list_row(opened, 0)}; down; up; wait", state="camera-watch")
    check("None makes it a camera of its own, with nobody",
          nobody.get("rig") == "own" and nobody.get("subject") == 0)

    empty = lab("wait", state="camera-rig-empty")
    tried = lab(f"move {rig_choice(empty, 1)}; down; up; wait", state="camera-rig-empty")
    check("without actors in the film the section does nothing", tried.get("rig") == "own" and tried.get("subject") == 0)

    keyed = lab("run key; wait", state="camera-watch")
    check("a key set while it watches him is marked with where he is",
          keyed.get("keys") == [0, 150, 240, 330, 540] and keyed.get("anchored") == 5)


# --- An actor's own menu, his copies, his performances copied and moved, recast, poses and stars ---
# The user's list (2026-12-09), ideas 3, 9, 17 and 18. "actor-cast": Actor 1, a new soldier of a kind (Enemy
# Assault) on a mark with two performances (90 for 96 frames, 260 for 190), Actor 2 a soldier of the level
# to the right; the playhead at 240 of 600; the stand-in makes soldiers. Its states "actor-menu", "actor-time",
# "keep-pose", "browser-shelf" and "browser-poses" begin from it.

def named(result: dict, name: str) -> tuple:
    """A control the editor noted where it stood (DirectorUi::boxes), as (left, top, right, bottom)."""
    x, y, w, h = (result.get("boxes") or {}).get(name) or [0, 0, 0, 0]
    return (x, y, x + w, y + h)


def on_him(result: dict) -> str:
    """Actor 1 in the picture of "actor-cast"."""
    return in_picture(result, 0.49, 0.56)


def starts(actor: dict) -> list:
    return [clip.get("start") for clip in actor.get("clips", [])]


def block(result: dict, item: int, frame: float) -> str:
    """A point of an actor's track on the timeline, at a frame."""
    head = named(result, f"track:{item}")
    return f"{LANE_X + LANE_FRAME * frame:.1f},{(head[1] + head[3]) / 2:.0f}"


def test_an_actors_menu() -> None:
    start = lab("wait", state="actor-cast")
    one, two = (actors(start) + [{}, {}])[:2]
    right_click = f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait"
    opened = lab(right_click, state="actor-cast")
    menu = box(opened, "actor_menu_at")
    check("a Ctrl+right click on an actor in the picture opens his menu", opened.get("actor_menu") == one.get("id"))
    check("small, beside the pointer and all on the screen",
          0 < menu[2] - menu[0] < 320 and menu[0] >= 0 and menu[1] >= 0 and menu[2] <= 1551 and menu[3] <= 845)
    rows = ("rename", "visible", "perform", "walk", "take", "duplicate", "copy-actor", "paste-actor", "copy", "paste", "time", "recast", "pose", "remove")
    # (A menu row's box reaches a little past the menu's edges, into its padding.)
    check("with his actions in it", all(within(named(opened, f"menu:{row}"), menu, slack=4) for row in rows))

    held = lab(f"move {on_him(start)}; wait; ctrl on; rdown; wait; wait; wait; wait; wait; wait; wait; wait; rup; ctrl off; wait; wait",
               state="actor-cast")
    check("held down longer, the right button is the camera's flight: no menu", held.get("actor_menu") == 0)
    x, y = (int(v) for v in on_him(start).split(","))
    moved = lab(f"move {x},{y}; wait; ctrl on; rdown; move {x + 40},{y + 10}; rup; ctrl off; wait; wait", state="actor-cast")
    check("moved while down, no menu either", moved.get("actor_menu") == 0)
    nobody = lab(f"move {in_picture(start, 0.15, 0.25)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-cast")
    check("a right click on nobody opens nothing", nobody.get("actor_menu") == 0)

    row = middle_of(named(start, f"outliner:{two.get('id')}"))
    from_row = lab(f"move {row}; wait; rdown; rup; wait; wait", state="actor-cast")
    check("a right click on his row of the outliner opens his menu", from_row.get("actor_menu") == two.get("id"))
    head = middle_of(named(start, f"track:{one.get('id')}"))
    from_track = lab(f"move {head}; wait; rdown; rup; wait; wait", state="actor-cast")
    check("and on his track of the timeline", from_track.get("actor_menu") == one.get("id"))
    lane = block(start, one.get("id", 0), 520)
    from_lane = lab(f"move {lane}; wait; rdown; rup; wait; wait", state="actor-cast")
    check("anywhere along it", from_lane.get("actor_menu") == one.get("id"))

    hidden = lab(f"{right_click}; move {middle_of(named(opened, 'menu:visible'))}; down; up; wait; wait", state="actor-cast")
    check("Visible hides him, one undo step",
          bool(actors(hidden)) and actors(hidden)[0].get("hidden") is True and hidden.get("undo") == "Hide actor")
    check("and the menu closes", hidden.get("actor_menu") == 0)
    closed = lab(f"{right_click}; esc; esc up; wait; wait", state="actor-cast")
    check("Esc closes it", closed.get("actor_menu") == 0 and closed.get("undo") == start.get("undo"))
    # Regression (2026-12-09): Esc left an open menu up and closed what was behind it.
    behind = lab(f"run animations; wait; {right_click}; esc; esc up; wait; wait", state="actor-cast")
    check("and only it: the browser behind it stays open", behind.get("actor_menu") == 0 and behind.get("browser_open") is True)
    removed = lab(f"{right_click}; move {middle_of(named(opened, 'menu:remove'))}; down; up; wait; wait", state="actor-cast")
    check("Remove takes him out of the film, one undo step",
          [a.get("name") for a in actors(removed)] == ["Actor 2"] and removed.get("undo") == "Remove Actor 1")
    # The shown state: the menu opened in the middle of the picture.
    shown = lab("wait", state="actor-menu")
    check("the actor-menu state shows his menu", shown.get("actor_menu") == one.get("id"))
    check("Paste and Put a pose are there, greyed: nothing is copied, no pose kept",
          named(shown, "menu:paste")[2] > 0 and named(shown, "menu:pose")[2] > 0)


def test_duplicating_an_actor() -> None:
    start = lab("wait", state="actor-cast")
    one = actors(start)[0] if actors(start) else {}
    opened = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-cast")
    duplicate = middle_of(named(opened, "menu:duplicate"))
    made = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {duplicate}; down; up; wait; {ARRIVE}; wait",
               state="actor-cast")
    cast = actors(made)
    copy = cast[2] if len(cast) == 3 else {}
    check("Duplicate adds a copy of him", len(cast) == 3 and copy.get("name") == "Actor 3")
    check("of his kind", copy.get("kit") == one.get("kit") and bool(one.get("kit")))
    check("with his performances", [(c.get("label"), c.get("start"), c.get("length")) for c in copy.get("clips", [])] ==
          [(c.get("label"), c.get("start"), c.get("length")) for c in one.get("clips", [])] and len(one.get("clips", [])) == 2)
    check("set down a metre beside him, on a mark", copy.get("marked") is True and 0.9 < apart(feet(copy), feet(one)) < 1.1)
    check("a soldier of his kind is made on that mark", copy.get("soldier", "") != "" and made.get("made") == 2)
    check("one undo step", made.get("undo") == "Duplicate actor")
    undone = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {duplicate}; down; up; wait; {ARRIVE}; "
                 "run undo; wait", state="actor-cast")
    check("which one undo takes away", [a.get("name") for a in actors(undone)] == ["Actor 1", "Actor 2"])

    keyed = lab("ctrl on; key d; key d up; ctrl off; wait", state="actor-cast")
    check("Ctrl+D duplicates the actor the Actor page shows", len(actors(keyed)) == 3 and actors(keyed)[2].get("kit") == one.get("kit"))
    two = actors(start)[1] if len(actors(start)) > 1 else {}
    level = lab(f"move {middle_of(named(start, 'outliner:' + str(two.get('id'))))}; down; up; wait; "
                "ctrl on; key d; key d up; ctrl off; wait", state="actor-cast")
    check("one of the level's own soldiers is not copied, and the editor says why",
          len(actors(level)) == 2 and "game's own people" in level.get("said", ""))


def test_copying_performances() -> None:
    start = lab("wait", state="actor-cast")
    one, two = (actors(start) + [{}, {}])[:2]
    first, second = block(start, one.get("id", 0), 138), block(start, one.get("id", 0), 355)
    run = f"move {first}; down; up; wait; shift on; move {second}; down; up; shift off; wait"
    picked = lab(run, state="actor-cast")
    check("Shift+click picks a run of his performances", picked.get("clip_run") == [one.get("id"), 0, 1])
    copied = lab(f"{run}; ctrl on; key c; key c up; ctrl off; wait", state="actor-cast")
    check("Ctrl+C copies the run", copied.get("copied") == 2 and copied.get("said", "").startswith("Copied 2 performances"))
    check("and changes nothing", copied.get("undo") == start.get("undo"))

    row = middle_of(named(start, f"outliner:{two.get('id')}"))
    paste = f"{run}; ctrl on; key c; key c up; ctrl off; wait; move {row}; down; up; wait; ctrl on; key v; key v up; ctrl off; wait"
    pasted = lab(paste, state="actor-cast")
    his = actors(pasted)[1] if len(actors(pasted)) > 1 else {}
    check("Ctrl+V puts them on the picked actor from the playhead, as far apart as they were",
          starts(his) == [240, 410] and [c.get("length") for c in his.get("clips", [])] == [96, 190])
    check("the same performances", [c.get("label") for c in his.get("clips", [])] == [c.get("label") for c in one.get("clips", [])])
    check("one undo step, the run pasted picked", pasted.get("undo") == "Paste performances"
          and pasted.get("clip_run") == [two.get("id"), 0, 1])
    undone = lab(f"{paste}; run undo; wait", state="actor-cast")
    check("which one undo takes away", len(actors(undone)) > 1 and actors(undone)[1].get("clips") == [])
    # Pasted again over them: the first begins where the one there ends, cut short at the next (as a clip
    # dropped there does); the second finds no room, and the editor says so.
    again = lab(f"{paste}; ctrl on; key v; key v up; ctrl off; wait", state="actor-cast")
    check("pasted over his own, what finds no room is left out, and the editor says so",
          len(actors(again)) > 1 and starts(actors(again)[1]) == [240, 336, 410] and "found no room" in again.get("said", ""))

    gone = lab(f"{run}; key delete; key delete up; wait", state="actor-cast")
    check("Delete takes the run away, one undo step", bool(actors(gone)) and actors(gone)[0].get("clips") == []
          and gone.get("undo") == "Remove performances")

    opened = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-cast")
    by_menu = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {middle_of(named(opened, 'menu:copy'))}; "
                  "down; up; wait", state="actor-cast")
    check("his menu's Copy his performances copies all of them", by_menu.get("copied") == 2)

    # Regression (2026-12-09): Ctrl+C, Ctrl+V and Ctrl+Z while typing in a field were the editor's,
    # not the field's (core/keymap.h FieldKeepsChord).
    typing = lab("wait; ctrl on; key c; key c up; key z; key z up; ctrl off; wait", state="keep-pose")
    check("while a field has the keyboard, Ctrl+C copies no performance", typing.get("typing") is True
          and typing.get("copied") == 0)
    check("and Ctrl+Z undoes nothing of the film", typing.get("undo") == lab("wait", state="keep-pose").get("undo"))


def test_copying_an_actor() -> None:
    start = lab("wait", state="actor-cast")
    one = actors(start)[0] if actors(start) else {}
    picked = f"move {on_him(start)}; down; up; wait; "
    copy, paste = "ctrl on; key c; key c up; ctrl off; wait; ", "ctrl on; key v; key v up; ctrl off; wait; "
    copied = lab(picked + copy + "wait", state="actor-cast")
    check("Ctrl+C with an actor picked copies all of it, and changes nothing",
          copied.get("copied_actors") == 1 and copied.get("copied") == 0 and copied.get("undo") == start.get("undo"))
    made = lab(f"{picked}{copy}{paste}{ARRIVE}; wait", state="actor-cast")
    cast = actors(made)
    new = cast[2] if len(cast) == 3 else {}
    what = lambda actor: [(c.get("label"), c.get("start"), c.get("length")) for c in actor.get("clips", [])]
    check("Ctrl+V adds a copy with its performances", new.get("name") == "Actor 3" and new.get("kit") == one.get("kit")
          and what(new) == what(one) and len(what(one)) == 2)
    check("on a mark, in nobody, played by a person of its own", new.get("marked") is True and new.get("soldier", "") != ""
          and all(apart(feet(new), feet(actor)) > 0.5 for actor in cast[:2]))
    check("one undo step", made.get("undo") == "Paste actor")
    twice = lab(f"{picked}{copy}{paste}{paste}{ARRIVE}; wait", state="actor-cast")
    four = actors(twice)
    check("pasted again, the next one stands beside it", len(four) == 4 and apart(feet(four[2]), feet(four[3])) > 0.5)
    undone = lab(f"{picked}{copy}{paste}run undo; wait", state="actor-cast")
    check("which one undo takes away", [a.get("name") for a in actors(undone)] == ["Actor 1", "Actor 2"])

    open_menu = f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; "
    opened = lab(open_menu, state="actor-cast")
    by_menu = lab(f"{open_menu}move {middle_of(named(opened, 'menu:copy-actor'))}; down; up; wait; wait; "
                  f"{open_menu}move {middle_of(named(opened, 'menu:paste-actor'))}; down; up; wait", state="actor-cast")
    check("and its menu does both", len(actors(by_menu)) == 3 and by_menu.get("undo") == "Paste actor")


def test_moving_an_actor_in_time() -> None:
    start = lab("wait", state="actor-time")
    check("Move in time is open for him", start.get("time_open") is True and starts(actors(start)[0]) == [90, 260])
    click = lambda name: f"move {middle_of(named(start, name))}; down; up; wait"
    later = lab(click("time:+1s"), state="actor-time")
    check("+1 s moves all he does a second later, one undo step",
          starts(actors(later)[0]) == [150, 320] and later.get("undo") == "Move performances in time")
    check("and the other actor stays", actors(later)[1].get("clips") == [])
    frame = lab(click("time:-1f"), state="actor-time")
    check("-1 frame a frame earlier", starts(actors(frame)[0]) == [89, 259])
    twice = lab(f"{click('time:-1s')}; {click('time:-1s')}", state="actor-time")
    check("no earlier than the film's start", starts(actors(twice)[0]) == [0, 170])
    thrice = lab(f"{click('time:-1s')}; {click('time:-1s')}; {click('time:-1s')}", state="actor-time")
    check("and from there, the editor says so", starts(actors(thrice)[0]) == [0, 170] and "start already" in thrice.get("said", ""))
    back = lab(f"{click('time:+1s')}; run undo; wait", state="actor-time")
    check("one undo puts him back", starts(actors(back)[0]) == [90, 260])
    end = lab(f"{click('time:+1s')}; {click('time:+1s')}; {click('time:+1s')}", state="actor-time")
    check("moved past the film's end (600), the film grows with him",
          end.get("length") == 630 and starts(actors(end)[0]) == [270, 440])

    field = named(start, "time:field")
    drag = (f"move {middle_of(field)}; down; move {field[0] + (field[2] - field[0]) * 0.5 + 20:.0f},{(field[1] + field[3]) / 2:.0f}; "
            f"move {field[0] + (field[2] - field[0]) * 0.5 + 40:.0f},{(field[1] + field[3]) / 2:.0f}; wait; up; wait")
    dragged = lab(drag, state="actor-time")
    moved = starts(actors(dragged)[0])
    check("dragging its field sideways moves him later", len(moved) == 2 and moved[0] > 90 and moved[1] - moved[0] == 170)
    undone = lab(f"{drag}; run undo; wait", state="actor-time")
    check("and the whole drag is one undo step", starts(actors(undone)[0]) == [90, 260])

    cast = lab("wait", state="actor-cast")
    opened = lab(f"move {on_him(cast)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-cast")
    by_menu = lab(f"move {on_him(cast)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {middle_of(named(opened, 'menu:time'))}; "
                  "down; up; wait", state="actor-cast")
    check("his menu's Move in time opens it", by_menu.get("time_open") is True)
    closed = lab("esc; esc up; wait", state="actor-time")
    check("Esc closes it", closed.get("time_open") is False)


def test_recasting_an_actor() -> None:
    start = lab("wait", state="actor-cast")
    one = actors(start)[0] if actors(start) else {}
    open_menu = f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait"
    opened = lab(open_menu, state="actor-cast")
    recast_row = middle_of(named(opened, "menu:recast"))
    listed = lab(f"{open_menu}; move {recast_row}; wait; wait", state="actor-cast")
    engineer = named(listed, "recast:3")   # the stand-in's fourth kind: Enemy Engineer
    check("Recast as lists the kinds the level makes", engineer[2] > engineer[0] and named(listed, "recast:21")[2] > 0)
    choose = f"{open_menu}; move {recast_row}; wait; wait; move {(engineer[0] + 20):.0f},{(engineer[1] + engineer[3]) / 2:.0f}; down; up; wait"
    recast = lab(f"{choose}; {ARRIVE}; wait", state="actor-cast")
    him = actors(recast)[0] if actors(recast) else {}
    check("a kind chosen makes him that kind, one undo step",
          him.get("kit", "").endswith("PDAISC_Enemy_Engineer_SP") and recast.get("undo") == "Recast actor")
    check("played by a new soldier of it, on his mark",
          him.get("soldier", "") not in ("", one.get("soldier")) and recast.get("made") == 2 and feet(him) == feet(one))
    check("keeping his performances", him.get("clips") == one.get("clips"))
    back = lab(f"{choose}; {ARRIVE}; wait; run undo; wait; {ARRIVE}; wait", state="actor-cast")
    was = actors(back)[0] if actors(back) else {}
    check("one undo makes him his kind again, played by a soldier of it",
          was.get("kit") == one.get("kit") and was.get("soldier") == one.get("soldier") and back.get("made") == 2)

    played_by = named(start, "played-by")
    listed = lab(f"move {middle_of(played_by)}; down; up; wait; wait", state="actor-cast")
    kind = named(listed, "played-by-kind:5")   # Friendlies Assault US
    check("Played by lists the kinds too, under the level's soldiers", kind[2] > kind[0] and kind[1] > played_by[3])
    chosen = lab(f"move {middle_of(played_by)}; down; up; wait; wait; move {middle_of(kind)}; down; up; wait; {ARRIVE}; wait",
                 state="actor-cast")
    him = actors(chosen)[0] if actors(chosen) else {}
    check("and a kind chosen there recasts him", him.get("kit", "").endswith("PDAISC_Friendlies_Assault_US")
          and chosen.get("undo") == "Recast actor" and him.get("soldier", "") != "")


def test_an_actors_weapon() -> None:
    start = lab("wait", state="actor-cast")
    one = actors(start)[0] if actors(start) else {}
    row = named(start, "weapon")
    check("the Actor page has a Weapon row under Played by, his kit's own to begin with",
          row[2] > row[0] and row[1] >= named(start, "played-by")[3] and one.get("weapon") == "")
    open_list = f"move {middle_of(row)}; down; up; wait; wait"
    listed = lab(open_list, state="actor-cast")
    none, guns = named(listed, "weapon:none"), named(listed, "weapon-group:3")   # machine guns
    check("its list offers his kit's own, empty hands and the game's weapons by kind",
          named(listed, "weapon:kit")[2] > 0 and none[1] > row[3] and guns[1] > none[3])
    unarmed = lab(f"{open_list}; move {middle_of(none)}; down; up; wait", state="actor-cast")
    him = actors(unarmed)[0] if actors(unarmed) else {}
    check("Unarmed chosen is the film's, one undo step", him.get("weapon") == "none" and unarmed.get("undo") == "Disarm actor")
    back = lab(f"{open_list}; move {middle_of(none)}; down; up; wait; run undo; wait", state="actor-cast")
    check("and undo gives him his kit's own again", (actors(back)[0] if actors(back) else {}).get("weapon") == "")

    open_guns = f"{open_list}; move {middle_of(guns)}; wait; wait; wait"
    kind = lab(open_guns, state="actor-cast")
    gun = named(kind, "weapon-item:3:0")
    check("a kind opens its weapons beside it (to the left: the page is at the window's right edge)",
          gun[2] > gun[0] and (gun[2] <= guns[0] + 12 or gun[0] >= guns[2] - 12))
    armed = lab(f"{open_guns}; move {(gun[0] + 20):.0f},{(gun[1] + gun[3]) / 2:.0f}; wait; down; up; wait", state="actor-cast")
    him = actors(armed)[0] if actors(armed) else {}
    check("a weapon chosen there is the film's for him, by its path",
          "/MG/" in him.get("weapon", "") and him.get("weapon", "").endswith("_Ability") and armed.get("undo") == "Give actor a weapon")
    check("and nothing else of him changes", him.get("kit") == one.get("kit") and him.get("soldier") == one.get("soldier"))


def test_a_city_actors_weapon() -> None:
    # The city (GTA VI, 2026-12-15): nobody has a kit with a weapon of its own, so the row begins at
    # Unarmed and its list is the city's weapons by the game's own kinds (data/weapons.txt).
    start = lab("wait", state="actor-city")
    one = actors(start)[0] if actors(start) else {}
    row = named(start, "weapon")
    check("in the city the Actor page has the Weapon row, nothing chosen to begin with", row[2] > row[0] and one.get("weapon") == "")
    open_list = f"move {middle_of(row)}; down; up; wait; wait"
    listed = lab(open_list, state="actor-city")
    none, pistols, melee = named(listed, "weapon:none"), named(listed, "weapon-group:7"), named(listed, "weapon-group:8")
    check("its list has no kit's own: empty hands, then the city's kinds, pistols first",
          named(listed, "weapon:kit")[2] <= named(listed, "weapon:kit")[0] and pistols[1] > none[3] and melee[1] > pistols[3])
    check("and the list is inside the picture", named(listed, "weapon-group:9")[3] <= float(SIZE.split("x")[1]))
    same = lab(f"{open_list}; move {middle_of(none)}; down; up; wait", state="actor-city")
    check("Unarmed chosen where he holds nothing changes nothing (no undo step)",
          (actors(same)[0] if actors(same) else {}).get("weapon") == "" and same.get("undo") == start.get("undo"))
    open_pistols = f"{open_list}; move {middle_of(pistols)}; wait; wait; wait"
    kind = lab(open_pistols, state="actor-city")
    gun = named(kind, "weapon-item:7:0")
    check("a kind opens the city's weapons of it", gun[2] > gun[0])
    armed = lab(f"{open_pistols}; move {(gun[0] + 20):.0f},{(gun[1] + gun[3]) / 2:.0f}; wait; down; up; wait", state="actor-city")
    him = actors(armed)[0] if actors(armed) else {}
    check("a weapon chosen there is the film's for him, by the game's hash of it",
          him.get("weapon", "").startswith("Weapons/pistol/") and "/0x" in him.get("weapon", "") and armed.get("undo") == "Give actor a weapon")
    disarm = (f"{open_pistols}; move {(gun[0] + 20):.0f},{(gun[1] + gun[3]) / 2:.0f}; wait; down; up; wait; "
              f"{open_list}; move {middle_of(none)}; down; up; wait")
    off = lab(disarm, state="actor-city")
    check("and Unarmed takes it from him again, one more step",
          (actors(off)[0] if actors(off) else {}).get("weapon") == "none" and off.get("undo") == "Disarm actor")
    long_list = lab(f"{open_list}; move {middle_of(melee)}; wait; wait; wait", state="actor-city")
    last = named(long_list, "weapon-item:8:37")
    check("the longest kind (38 melee weapons) is listed whole or scrolls inside the picture",
          named(long_list, "weapon-item:8:0")[2] > 0 and (last[2] <= last[0] or last[3] <= float(SIZE.split("x")[1]) + 1))


def test_posing_an_actor_by_hand() -> None:
    # Joints dragged in the picture and turned on the Actor page (core/pose_track.h, src/ui/pose_ui.cpp).
    state = "actor-pose"
    start = lab("wait; wait", state=state)
    dot = lambda result, joint: named(result, "pose-dot:" + joint)
    pose = lambda result: (actors(result)[0] if actors(result) else {}).get("pose", {})
    check("the actor's joints show in the picture", all(dot(start, j)[2] > dot(start, j)[0] for j in ("head", "l-hand", "r-hand", "l-foot", "hips")))
    x, y = centre(dot(start, "l-hand"))
    click = lab(f"move {x:.0f},{y:.0f}; down; up; wait; wait", state=state)
    check("a click on a joint only chooses it", pose(click) == {} and (dot(click, "l-hand")[2] - dot(click, "l-hand")[0]) > (dot(start, "l-hand")[2] - dot(start, "l-hand")[0]))
    drag = f"move {x:.0f},{y:.0f}; down; move {x + 10:.0f},{y - 20:.0f}; wait; move {x + 14:.0f},{y - 40:.0f}; wait; wait; up; wait"
    moved = lab(drag, state=state)
    check("a hand dragged takes its arm along", set(pose(moved)) == {"l-arm", "l-forearm"})
    check("and is where the pointer let it go", screen_apart(centre(dot(moved, "l-hand")), (x + 14, y - 40)) < 3)
    check("the shoulder stays", screen_apart(centre(dot(moved, "l-arm")), centre(dot(start, "l-arm"))) < 1)
    check("all of it is one step of undo", pose(lab(f"{drag}; run undo; wait", state=state)) == {})
    # The first key is a pose for the whole film: changed at another frame it stays one key, until the pose is keyed there.
    later = lab(f"{drag}; seek 60; wait; {drag.replace(f'{x:.0f},{y:.0f}', f'{x + 14:.0f},{y - 40:.0f}', 1)}", state=state)
    check("one key stands for the whole film", all(len(keys) == 1 for keys in pose(later).values()) and pose(later))
    # The rest of the Pose section is further down the page.
    reach = f"move {middle_of(named(start, 'weapon'))}; wheel -12; wait; wait"
    lower = lab(f"{drag}; {reach}", state=state)
    keyed = lab(f"{drag}; seek 60; wait; {reach}; move {middle_of(named(lower, 'pose:key'))}; down; up; wait; wait", state=state)
    check("the diamond before Whole pose keys every turned joint at the playhead", all([key[0] for key in keys] == [60, 240] for keys in pose(keyed).values()) and pose(keyed))
    reset = lab(f"{drag}; {reach}; move {middle_of(named(lower, 'pose:reset'))}; down; up; wait", state=state)
    check("Reset takes the pose off", pose(reset) == {})
    plain = lab("wait; wait", state="actor-mark")
    check("a game that poses nobody has none of it", dot(plain, "l-hand")[2] <= dot(plain, "l-hand")[0] and named(plain, "pose-joint")[2] <= named(plain, "pose-joint")[0])


def test_what_goes_underneath() -> None:
    # What an actor does under a track full of gestures (core/underneath.h, src/ui/underneath_ui.cpp).
    state = "actor-under"
    lean = "Performances/Sitting and leaning/Lean back on a wall (Man)"
    first = lambda result: actors(result)[0] if actors(result) else {}
    start = lab("wait; wait", state=state)
    row = named(start, "under-row:" + str(first(start).get("id")))
    check("nobody has the lane before there is something on it", row[2] <= row[0])
    # The first gesture picked: its Put underneath on the Actor page.
    who = str(first(start).get("id"))
    x, y = centre(named(start, "track:" + who))
    track = named(start, "track:" + who)
    pick = f"move {track[2] + 200:.0f},{y:.0f}; down; up; wait; wait; wait"
    picked = lab(pick, state=state)
    button = named(picked, "clip-put-under")
    check("a performance on the track has Put underneath", button[2] > button[0])
    put = f"{pick}; move {middle_of(button)}; down; up; wait; wait"
    under = lab(put, state=state)
    him = first(under)
    check("it goes underneath, off the track, and what is left goes over it",
          him.get("under", "").endswith("Make a point, angry, in front (Man) 1") and [c["over"] for c in him.get("clips", [])] == [True])
    lane = named(under, "under-row:" + who)
    bar = named(under, "under:" + who)
    check("its lane is right under the track, with a bar", bar[2] > bar[0] and lane[1] >= track[3] - 1)
    check("in one step of undo", (lambda one: one.get("under") == "" and len(one.get("clips", [])) == 2)(first(lab(f"{put}; run undo; wait", state=state))))
    menu = f"{put}; move {middle_of(bar)}; rdown; rup; wait; wait"
    asked = lab(menu, state=state)
    off = named(asked, "under-menu:off")
    check("a right click on it offers to take it away", off[2] > off[0])
    check("and does", first(lab(f"{menu}; move {middle_of(off)}; down; up; wait; wait", state=state)).get("under") == "")


def test_a_city_actor_in_a_seat() -> None:
    # An actor sits on a seat of one of the film's
    # vehicles (core/ride.h): the Actor page's Seat row, in a game that seats people. "actor-city-seat": two
    # actors in the city, a Banshee (two seats) and an Asterope (four) in the film.
    plain = lab("wait", state="actor-city")
    check("a film without a vehicle has no Seat row", named(plain, "seat")[2] <= named(plain, "seat")[0])
    start = lab("wait", state="actor-city-seat")
    one = actors(start)[0] if actors(start) else {}
    row = named(start, "seat")
    check("with vehicles in the film the Actor page has the Seat row, under the Weapon row, and he is on foot",
          row[2] > row[0] and row[1] >= named(start, "weapon")[3] and one.get("rides") == 0)
    check("and no row for when he is in it yet", named(start, "seat-from")[2] <= named(start, "seat-from")[0])
    # The Vehicle section is below what the page shows at first.
    reach = f"move {middle_of(named(start, 'weapon'))}; wheel -12; wait; wait"
    open_row = f"move {middle_of(named(lab(reach, state='actor-city-seat'), 'seat'))}; down; up; wait; wait"
    open_list = f"{reach}; {open_row}"
    listed = lab(open_list, state="actor-city-seat")
    rows = [named(listed, f"seat:{i}") for i in range(8)]
    check("its list is On foot, the Banshee's two seats and the Asterope's four",
          all(r[2] > r[0] for r in rows[:7]) and rows[7][2] <= rows[7][0] and all(rows[i + 1][1] >= rows[i][3] - 1 for i in range(6)))
    check("and the list is inside the picture", rows[6][3] <= float(SIZE.split("x")[1]))
    drive = f"{open_list}; move {middle_of(rows[1])}; down; up; wait; wait"
    seated = lab(drive, state="actor-city-seat")
    him = actors(seated)[0] if actors(seated) else {}
    check("a seat chosen there is the film's for him: the Banshee's driver's seat, from the start, one undo step",
          him.get("rides", 0) > 0 and him.get("seat") == 0 and him.get("rides_from") == 0 and
          seated.get("undo") == "Seat Actor 1 in the Banshee")
    check("and the page then says from when he is in it", named(seated, "seat-from")[2] > named(seated, "seat-from")[0])
    back = lab(f"{drive}; run undo; wait", state="actor-city-seat")
    check("undo puts him on foot again", (actors(back)[0] if actors(back) else {}).get("rides") == 0)
    # From the playhead: the film is moved to frame 120 first.
    from_row = named(seated, "seat-from")
    later = f"{drive}; seek 120; wait; move {middle_of(from_row)}; down; up; wait; wait"
    choices = lab(later, state="actor-city-seat")
    here = named(choices, "seat-from:1")
    check("In it from offers the playhead once the film is somewhere", here[2] > here[0])
    moved = lab(f"{later}; move {middle_of(here)}; down; up; wait; wait", state="actor-city-seat")
    him = actors(moved)[0] if actors(moved) else {}
    check("and chosen, he rides from there", him.get("rides_from") == 120 and moved.get("undo") == "In the vehicle from here")
    # The back seat of the sedan, then on foot again by the list's first row.
    rear = lab(f"{open_list}; move {middle_of(rows[6])}; down; up; wait; wait", state="actor-city-seat")
    him = actors(rear)[0] if actors(rear) else {}
    check("the Asterope's last seat is its right back seat", him.get("seat") == 3 and rear.get("undo") == "Seat Actor 1 in the Asterope GZ")
    out = lab(f"{drive}; {open_row}; move {middle_of(rows[0])}; down; up; wait; wait", state="actor-city-seat")
    him = actors(out)[0] if actors(out) else {}
    check("On foot takes him out, one more step", him.get("rides") == 0 and out.get("undo") == "Take Actor 1 out of the vehicle")
    refused = lab("wait", state="actor-city-seat-refused")
    said = named(refused, "seat:problem")
    check("what the game says of a seat it has not is under the rows", said[2] > said[0] and said[1] >= named(refused, "seat-from")[3] - 1)


def test_two_actors_together() -> None:
    # "actor-duo": two actors in the
    # city, where the host has acts for two (core/duo_acts.h) and scenes for two (data/duos.txt).
    width, height = (float(n) for n in SIZE.split("x"))
    start = lab("wait", state="actor-duo")
    a, b = (actors(start) + [{}, {}])[0].get("id", 0), (actors(start) + [{}, {}])[1].get("id", 0)
    check("with one actor picked the Actor page has no Together row", named(start, "duo")[2] == 0)
    pick = (f"move {middle_of(named(start, f'outliner:{a}'))}; down; up; wait; ctrl on; "
            f"move {middle_of(named(start, f'outliner:{b}'))}; down; up; ctrl off; wait; wait")
    picked = lab(pick, state="actor-duo")
    row = named(picked, "duo")
    check("with two picked (a click, then Ctrl+click) it has one", row[2] > row[0])
    open_list = f"{pick}; move {middle_of(row)}; down; up; wait; wait"
    listed = lab(open_list, state="actor-duo")
    fight, attack, sofa = named(listed, "duo-act:fight"), named(listed, "duo-act:attack"), named(listed, "duo-group:0")
    check("its list has what two do with each other, then the scenes for two",
          fight[2] > fight[0] and attack[1] >= fight[3] and sofa[1] > attack[3] and named(listed, "duo:stop")[2] == 0)
    last = named(listed, "duo-group:3")
    check("and the list is inside the picture", last[2] > last[0] and last[3] <= height and last[2] <= width)

    # An act started at once never ended; it is a clip on the timeline now (core/act_clips.h).
    choose_fight = f"{open_list}; move {middle_of(fight)}; down; up; wait; wait"
    fought = lab(choose_fight, state="actor-duo")
    clips_of = lambda result, who: next((one.get("clips", []) for one in actors(result) if one.get("id") == who), [])
    acts_of = lambda result, who: [clip for clip in clips_of(result, who) if clip.get("label", "").startswith("Acts/")]
    lead = b if acts_of(fought, b) else a   # the one the Actor page shows
    put = acts_of(fought, lead)
    check("Fight puts a clip of it on the track of the actor the page shows, at the playhead, as one step",
          len(put) == 1 and put[0].get("label") == f"Acts/fight/{a if lead == b else b}" and put[0].get("start") == fought.get("playhead")
          and put[0].get("length", 0) > 0 and fought.get("undo") == "Add Fight" and not acts_of(fought, a if lead == b else b)
          and (fought.get("duo") or {}).get("act", "") == "")
    reopened = lab(f"{choose_fight}; move {middle_of(row)}; down; up; wait; wait", state="actor-duo")
    check("an act of the film's is no act to stop from the list", named(reopened, "duo:stop")[2] == 0)

    # An act with two parts asks who does what: a row each way.
    open_attack = f"{open_list}; move {middle_of(attack)}; wait; wait; wait"
    ways = lab(open_attack, state="actor-duo")
    one_way, other_way = named(ways, "duo-act:attack:1"), named(ways, "duo-act:attack:2")
    check("Attack opens a row for each way round, inside the picture",
          one_way[2] > one_way[0] and other_way[1] >= one_way[3] and other_way[2] <= width and one_way[0] >= 0)
    led = lab(f"{open_attack}; move {middle_of(one_way)}; wait; down; up; wait; wait", state="actor-duo")
    turned = lab(f"{open_attack}; move {middle_of(other_way)}; wait; down; up; wait; wait", state="actor-duo")
    attacks = lambda result: {one.get("id"): [clip.get("label") for clip in one.get("clips", []) if clip.get("label", "").startswith("Acts/")]
                              for one in actors(result)}
    one_side, other_side = attacks(led), attacks(turned)
    first = b if one_side.get(b) else a
    second = a if first == b else b
    check("the first row has the actor the page shows attack the other, the second the other way round",
          one_side.get(first) == [f"Acts/attack/{second}"] and not one_side.get(second)
          and other_side.get(second) == [f"Acts/attack/{first}"] and not other_side.get(first))

    # A scene for two: the two are put beside each other on their line, turned the same way, in one
    # undo step, and each is told its half.
    open_sofa = f"{open_list}; move {middle_of(sofa)}; wait; wait; wait"
    pairs = lab(open_sofa, state="actor-duo")
    pair = named(pairs, "duo-scene:0:0")
    check("a group opens its pairs", pair[2] > pair[0] and pair[2] <= width)
    choose_pair = f"{open_sofa}; move {middle_of(pair)}; wait; down; up; wait; wait"
    sat = lab(choose_pair, state="actor-duo")
    before = {actor.get("id"): actor for actor in actors(start)}
    after = {actor.get("id"): actor for actor in actors(sat)}
    one, two = after.get(a, {}), after.get(b, {})
    apart = math.dist(feet(one), feet(two)) if one and two else 0.0
    middle_before = [(feet(before[a])[i] + feet(before[b])[i]) / 2 for i in range(3)] if a in before and b in before else []
    middle_after = [(feet(one)[i] + feet(two)[i]) / 2 for i in range(3)] if one and two else []
    check("the pair's two stand 0.7 m apart around the middle between where they stood",
          abs(apart - 0.7) < 0.01 and len(middle_before) == 3 and all(abs(middle_before[i] - middle_after[i]) < 0.01 for i in range(3)))
    check("both turned the same way, as one step",
          one.get("faced") and two.get("faced") and abs(one.get("heading", 0) - two.get("heading", 1)) < 0.1
          and sat.get("undo") == "Put two together")
    played = sorted(((sat.get("duo") or {}).get("played") or {}).values())
    check("and each plays its half of the scene", len(played) == 2 and played[0].endswith("/left") and played[1].endswith("/right"))
    undone = {actor.get("id"): actor for actor in actors(lab(f"{choose_pair}; run undo; wait; wait", state="actor-duo"))}
    check("one undo puts both back",
          all(math.dist(feet(undone.get(i, {})), feet(before.get(i, {"x": 9e9}))) < 0.01 for i in (a, b)))

    # The same list from an actor's own menu, first of all.
    menu = lab(f"{pick}; move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-duo")
    together = named(menu, "menu:duo")
    check("with two picked an actor's menu begins with Together with the other",
          together[2] > together[0] and together[3] <= named(menu, "menu:rename")[1])
    alone = lab(f"move {on_him(start)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="actor-duo")
    check("and has no such row with one picked", named(alone, "menu:duo")[2] == 0 and named(alone, "menu:rename")[2] > 0)


def test_poses() -> None:
    kept = lab("enter; enter up; wait", state="keep-pose")
    poses = (kept.get("shelf") or {}).get("poses", [])
    check("Keep a pose keeps the moment at the playhead under the name offered",
          poses == [{"name": "Pose 1", "clip": "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Front_01", "moment": 30}])
    check("and closes", kept.get("keep_pose_open") is False)
    named_pose = lab("type Crouched aim; wait; enter; enter up; wait", state="keep-pose")
    check("a name typed is its name", [p.get("name") for p in (named_pose.get("shelf") or {}).get("poses", [])] == ["Crouched aim"])
    start = lab("wait", state="keep-pose")
    button = lab(f"move {middle_of(named(start, 'keep-pose'))}; down; up; wait", state="keep-pose")
    check("its button keeps it too", len((button.get("shelf") or {}).get("poses", [])) == 1)

    cast = lab("wait", state="actor-cast")
    first = block(cast, actors(cast)[0].get("id", 0), 138)
    picked = lab(f"move {first}; down; up; wait; wait", state="actor-cast")
    # Regression (2026-12-09, found in the lab's shot): on the clip's own line the button cut its name
    # short ("Stumble from front 1, 1.6..."). It stands at the end of the Freeze frame row, past its switch.
    keep, hold = box(picked, "keep_pose_at"), box(picked, "clip_hold_at")
    check("Keep as a pose stands on the Freeze frame row, past its switch and its On or Off",
          keep[2] > keep[0] and hold[1] <= (keep[1] + keep[3]) / 2 <= hold[3] and keep[0] >= hold[2] + 30)
    # And on a narrower page (1600 by 900 at 100 %, found in the lab's shot) it went over the switch's
    # Off ("Ofkeep as a pose"): where the row has no room for it, it has a line of its own under it.
    sized = lab("wait", state="actor-cast", size="1600x900", scale="1")
    there = block(sized, actors(sized)[0].get("id", 0), 138) if actors(sized) else "0,0"
    narrow = lab(f"move {there}; down; up; wait; wait", state="actor-cast", size="1600x900", scale="1")
    keep, hold = box(narrow, "keep_pose_at"), box(narrow, "clip_hold_at")
    check("on a narrow page it is under the Freeze frame row, clear of its Off",
          keep[2] > keep[0] and (keep[0] >= hold[2] + 40 or keep[1] >= hold[3]))
    opened = lab(f"move {first}; down; up; wait; move {middle_of(box(picked, 'keep_pose_at'))}; down; up; wait", state="actor-cast")
    check("the Actor page's Keep as a pose opens it for the picked performance", opened.get("keep_pose_open") is True)

    shelf = lab("wait", state="browser-poses")
    row = box(shelf, "first_pose_at")
    high = row[3] - row[1]
    put = lab(f"move {middle_of(row)}; down; up; wait", state="browser-poses")
    his = actors(put)[0].get("clips", []) if actors(put) else []
    check("a click on a pose puts it on the actor at the playhead, held",
          len(his) == 3 and his[1].get("start") == 240 and his[1].get("hold") is True and his[1].get("in") == 30
          and his[1].get("label", "").endswith("A_3P_Crouch_Idle_01"))
    check("in one undo step", put.get("undo") == "Put pose")
    door = f"{(row[0] + row[2]) / 2 - 40:.0f},{row[1] + high * 2.5:.0f}"
    absent = lab(f"move {door}; down; up; wait", state="browser-poses")
    check("a pose whose clip the level has not loaded puts nothing, and says why",
          len(actors(absent)[0].get("clips", [])) == 2 and "Not in the level's memory now" in absent.get("said", ""))
    remove = f"{row[2] - 18:.0f},{row[1] + high * 1.5:.0f}"
    removed = lab(f"move {remove}; wait; down; up; wait", state="browser-poses")
    check("its x takes a pose off the shelf",
          [p.get("name") for p in (removed.get("shelf") or {}).get("poses", [])] == ["Kneel and watch", "Door half open"])

    # "browser-poses" has three poses on the shelf: his menu, opened by a right click on him, lists them.
    menu = lab(f"move {on_him(cast)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait", state="browser-poses")
    pose_row = middle_of(named(menu, "menu:pose"))
    poses_open = lab(f"move {on_him(cast)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {pose_row}; wait; wait", state="browser-poses")
    braced = named(poses_open, "pose:1")
    check("his menu's Put a pose lists the shelf's poses", braced[2] > braced[0] and named(poses_open, "pose:2")[2] > 0)
    on = lab(f"move {on_him(cast)}; wait; ctrl on; rdown; rup; ctrl off; wait; wait; move {pose_row}; wait; wait; "
             f"move {braced[0] + 20:.0f},{(braced[1] + braced[3]) / 2:.0f}; down; up; wait", state="browser-poses")
    clips = actors(on)[0].get("clips", []) if actors(on) else []
    check("and one chosen there is put on him, held",
          len(clips) == 3 and clips[1].get("label") == "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Front_01"
          and clips[1].get("hold") is True and clips[1].get("in") == 45)


VAULT_HIGH_PATH = "Animations/Glacier/Assets/3P/Traversal/Vault/A_3P_Vault_High_01"


def test_favourite_and_recent_clips() -> None:
    vault_high, vault_low = clip_rows()
    hovered = lab(f"move {vault_high}; wait; wait", state="browser-actor")
    star = named(hovered, "star")
    check("a clip's row has its star under the pointer", star[2] > star[0])
    # Regression (2026-12-09): the row under the star took its click (chose the clip), and the star
    # never lit. The row is drawn as one a button may overlap (anim_browser.cpp kOverlapped).
    starred = lab(f"move {vault_high}; wait; move {middle_of(star)}; down; up; wait", state="browser-actor")
    check("a click on the star keeps the clip under Favourites", (starred.get("shelf") or {}).get("favourites") == [VAULT_HIGH_PATH])
    check("without choosing it or putting it anywhere", his_clips(starred) == [])
    twice = lab(f"move {vault_high}; wait; move {middle_of(star)}; down; up; wait; down; up; wait", state="browser-actor")
    check("a second click takes its star away", (twice.get("shelf") or {}).get("favourites") == [])
    added = lab(f"move {vault_low}; down; up; wait; move {CLIP_ADD}; down; up; wait; wait", state="browser-actor")
    check("a clip put on a track is the first of Recent",
          (added.get("shelf") or {}).get("recent") == ["Animations/Glacier/Assets/3P/Traversal/Vault/A_3P_Vault_Low_01"])

    shelf = lab("wait", state="browser-shelf")
    rows = box(shelf, "shelf_at")
    check("Favourites, Recent and Poses are at the top of the folders", rows[3] - rows[1] > 60 and rows[0] < 420)
    poses = lab(f"move {(rows[0] + rows[2]) / 2:.0f},{rows[1] + (rows[3] - rows[1]) * 5 / 6:.0f}; down; up; wait; wait",
                state="browser-shelf")
    check("a click on Poses shows the poses", box(poses, "first_pose_at")[2] > 0 and box(shelf, "first_pose_at")[2] == 0)


def test_scenes_that_fit_around_an_actor() -> None:
    # "actor-fits": the game's lines find a wall a metre behind Actor 1 and a car whose chip would stand far left of
    # the picture (fits_ui.cpp). Picking him alone shows an arrow and a chip for the wall; a chip off the picture is
    # not there at all (the review, 2026-12-17: one hidden under the ruler or the outliner still took the click).
    start = lab("wait", state="actor-fits")
    him = actors(start)[0]
    row = named(start, f"outliner:{him['id']}")
    check("the lab lists Actor 1 in the outliner", row[2] > row[0])
    pick = f"move {middle_of(row)}; down; up; wait; wait"
    picked = lab(pick, state="actor-fits")
    chips = {name: rect for name, rect in (picked.get("boxes") or {}).items() if name.startswith("fit-chip:")}
    picture = box(picked, "monitor_at")
    wall = named(picked, "fit-chip:0")
    check("picked alone, he shows a chip for the wall behind him", wall[2] > wall[0])
    check("in the picture", within(wall, picture))
    check("and none for the car whose chip would be off the picture", list(chips) == ["fit-chip:0"])
    check("nothing is shown before he is picked", not any(n.startswith("fit-chip:") for n in (start.get("boxes") or {})))
    opened = lab(f"{pick}; move {middle_of(wall)}; down; up; wait; wait", state="actor-fits")
    first = named(opened, "fit-scene:0")
    rows = [n for n in (opened.get("boxes") or {}) if n.startswith("fit-scene:")]
    check("a click on the chip lists the scenes that fit a wall", first[2] > first[0] and len(rows) == 2)
    chosen = lab(f"{pick}; move {middle_of(wall)}; down; up; wait; wait; move {middle_of(first)}; down; up; wait; wait",
                 state="actor-fits")
    after = actors(chosen)[0]
    labels = [clip.get("label") for clip in after.get("clips", [])]
    check("a scene chosen there goes on his track", labels == ["Scenes/Lean/Wall Back (Female, Male)"])
    check("and he stands with his back to the wall, a little off it",
          abs(after.get("z", 0) - 170.32) < 0.02 and abs(after.get("x", 0) + 964.0) < 0.02 and abs(after.get("heading", 0) - 180.0) < 0.5)
    undone = lab(f"{pick}; move {middle_of(wall)}; down; up; wait; wait; move {middle_of(first)}; down; up; wait; wait; run undo; wait",
                 state="actor-fits")
    check("one undo takes the scene and the move back", actors(undone)[0].get("clips") == [] and
          abs(actors(undone)[0].get("z", 0) - him.get("z", 0)) < 0.01)


def test_an_actor_through_its_seat() -> None:
    # "actor-sit": Actor 1 sits on a crate with both shins going down through it (core/seat_fit.h). Picked, a chip says so
    # over his name, with a button that fits him to it and a cross that puts the chip away.
    state = "actor-sit"
    for size, scale in (("1280x720", "1"), ("1920x1080", "1")):
        start = lab("wait", state=state, size=size, scale=scale)
        him = actors(start)[0]
        row = named(start, f"outliner:{him['id']}")
        check(f"{size}: nothing is said before he is picked", named(start, "limb-notice")[2] == 0)
        pick = f"move {middle_of(row)}; down; up; wait; wait"

        def run(steps: str) -> dict:
            return lab(f"{pick}; {steps}", state=state, size=size, scale=scale)

        picked = lab(pick, state=state, size=size, scale=scale)
        chip, button, away = (named(picked, name) for name in ("limb-notice", "limb-fit", "limb-away"))
        check(f"{size}: picked, a chip in the picture says what goes through the crate", chip[2] > chip[0] and within(chip, box(picked, "monitor_at")))
        check(f"{size}: its button and its cross are on it", within(button, chip) and within(away, chip) and button[2] <= away[0] + 1)
        where = (him.get("x"), him.get("y"), him.get("z"), him.get("heading"))

        def place(result: dict) -> tuple:
            one = actors(result)[0]
            return (one.get("x"), one.get("y"), one.get("z"), one.get("heading"))

        check(f"{size}: which changes nothing by itself", place(picked) == where)
        fit = f"move {middle_of(button)}; down; up; wait; wait"
        fitted = run(fit)
        moved = place(fitted)
        check(f"{size}: the button brings him forward to the crate's edge", 0.15 < abs(moved[2] - where[2]) + abs(moved[0] - where[0]) < 0.8)
        check(f"{size}: facing the way he did", moved[3] == where[3])
        check(f"{size}: and the chip is gone", named(fitted, "limb-notice")[2] == 0)
        check(f"{size}: one undo takes it back", place(run(f"{fit}; run undo; wait")) == where)
        put_away = f"move {middle_of(away)}; down; up; wait; wait"
        gone = run(put_away)
        check(f"{size}: the cross puts the chip away and changes nothing", named(gone, "limb-notice")[2] == 0 and place(gone) == where)
        check(f"{size}: the action fits him all the same", place(run(f"{put_away}; run fit-seat; wait; wait")) == moved)
        opened = lab(f"{pick}; move {middle_of(row)}; rdown; rup; wait; wait; wait; wait", state=state, size=size, scale=scale)
        menu = box(opened, "actor_menu_at")
        entry = named(opened, "menu:fit")
        check(f"{size}: his menu has it too, and is wholly in the window", 0 <= menu[1] <= entry[1] < entry[3] <= menu[3] <= int(size.split("x")[1]))
        # A click on the chip beside its button is not one in the picture: he stays picked.
        beside = run(f"move {chip[0] + 5:.0f},{(chip[1] + chip[3]) / 2:.0f}; down; up; wait; wait")
        check(f"{size}: a click on its words does nothing", named(beside, "limb-notice")[2] > 0 and place(beside) == where)
    # A sitting scene chosen from the ledge's chip has the fit in the same step.
    start = lab("wait", state=state)
    him = actors(start)[0]
    pick = f"move {middle_of(named(start, 'outliner:' + str(him['id'])))}; down; up; wait; wait"
    ledge = named(lab(pick, state=state), "fit-chip:0")
    listing = f"{pick}; move {middle_of(ledge)}; down; up; wait; wait"
    scene = named(lab(listing, state=state), "fit-scene:0")
    choose = f"{listing}; move {middle_of(scene)}; down; up; wait; wait"
    sits = lab(choose, state=state)
    check("a scene for the ledge goes on his track", [clip.get("label") for clip in actors(sits)[0].get("clips", [])] == ["Scenes/Sit/Ledge (Female, Male) #1"])
    check("and no shin goes through it", named(sits, "limb-notice")[2] == 0)
    legs = actors(sits)[0].get("pose") or {}
    start_of = actors(sits)[0]["clips"][0]["start"] if actors(sits)[0].get("clips") else 0
    check("the legs are bent from where the scene begins, and before it as they were",
          start_of > 0 and "l-thigh" in legs and
          all([key[0] for key in keys] == [0, start_of] and keys[0][1:] == [0, 0, 0] for keys in legs.values()))
    # One with the legs up, chosen in its place, does not have them bent for the one before.
    leaning = f"{choose}; move {middle_of(named(sits, 'fit-chip:0'))}; down; up; wait; wait"
    lean = named(lab(leaning, state=state), "fit-scene:1")
    leans = actors(lab(f"{leaning}; move {middle_of(lean)}; down; up; wait; wait", state=state))[0]
    check("a scene chosen in its place begins with the pose from before it",
          [clip.get("label") for clip in leans.get("clips", [])] == ["Scenes/Sit/Ledge Feetup (Female, Male) #1"] and leans.get("pose") == {})
    back = actors(lab(f"{choose}; run undo; wait", state=state))[0]
    check("one undo takes the scene, the place and the pose", back.get("clips") == [] and abs(back.get("z", 0) - him.get("z", 0)) < 0.002)


def test_leaning_on_a_car_under_gestures() -> None:
    # "actor-fits-car": a sedan of the film's behind Actor 1, whose track is full of a gesture. The sedan's own spots are in
    # the list, and a scene that leans on it takes the nearest: the gesture plays over it.
    state = "actor-fits-car"
    start = lab("wait", state=state)
    row = named(start, f"outliner:{actors(start)[0]['id']}")
    pick = f"move {middle_of(row)}; down; up; wait; wait"
    chip = named(lab(pick, state=state), "fit-chip:0")
    check("the car behind him has a chip", chip[2] > chip[0])
    listing = f"{pick}; move {middle_of(chip)}; down; up; wait; wait"
    opened = lab(listing, state=state)
    lean, side, scene = (named(opened, name) for name in ("fit-spot:hood-lean", "fit-spot:side-left", "fit-scene:0"))
    check("the car's spots to lean on come first, the nearest on top", lean[2] > lean[0] and lean[3] <= side[1] + 1 and side[3] <= scene[1] + 1)
    check("not one to sit on", named(opened, "fit-spot:hood")[2] == 0)
    for name, rect in (("spot", lean), ("scene", scene)):
        steps = f"{listing}; move {middle_of(rect)}; down; up; wait; wait"
        him = actors(lab(steps, state=state))[0]
        check(f"a {name} chosen there leans him on the car", him.get("perch", 0) != 0)
        check("with the gesture over it, none lost", [clip.get("over") for clip in him.get("clips", [])] == [True])
        back = actors(lab(f"{steps}; run undo; wait", state=state))[0]
        check("in one step of undo", back.get("perch", 0) == 0 and [clip.get("over") for clip in back.get("clips", [])] == [False])


def test_customising_a_vehicle() -> None:
    # "vehicle-shop": the tank's Vehicle page with a stand-in for the game's mod shop (vehicle_shop_ui.cpp): two paint
    # slots, rims, a spoiler and a window tint; its look is primary 0x1000, secondary 0x2024, rims 0x3001.
    primary_slot, spoiler_slot = 0xFDB508CB, 0x8CB81681

    def look(result: dict) -> dict:
        tank = (result.get("vehicles") or [{}])[0]
        return {slot: item for slot, item in tank.get("parts", [])}

    start = lab("wait", state="vehicle-shop")
    primary = named(start, "shop-slot:FDB508CB")
    check("Customise shows the paint slots, Paint unfolded", primary[2] > primary[0] and named(start, "shop-slot:96853611")[2] > 0)
    check("and the other groups folded", named(start, "shop-slot:8CB81681")[2] == 0 and named(start, "shop-group:2")[2] > 0)
    check("the film's look is as the game gave it", look(start) == {primary_slot: 0x1000, 0x96853611: 0x2024, 0x975AC445: 0x3001})
    open_paint = f"move {middle_of(primary)}; down; up; wait; wait"
    opened = lab(open_paint, state="vehicle-shop")
    swatches = [n for n in (opened.get("boxes") or {}) if n.startswith("shop-part:")]
    check("a click on the primary paint shows the game's paints as a grid", len(swatches) == 48)
    check("with Match a colour", named(opened, "shop-match")[2] > 0)
    swatch = named(opened, "shop-part:20")
    painted = lab(f"{open_paint}; move {middle_of(swatch)}; down; up; wait; wait", state="vehicle-shop")
    new = look(painted).get(primary_slot, 0)
    check("a paint clicked goes on the vehicle", 0x1000 < new < 0x1030)
    check("the others stay", look(painted).get(0x96853611) == 0x2024 and look(painted).get(0x975AC445) == 0x3001)
    check("and the grid stays open to click on", len([n for n in (painted.get("boxes") or {}) if n.startswith("shop-part:")]) == 48)
    check("it is one undo step", painted.get("undo") == "Customise Primary Paint")
    undone = lab(f"{open_paint}; move {middle_of(swatch)}; down; up; wait; wait; esc; esc up; wait; run undo; wait", state="vehicle-shop")
    check("undo puts the paint back", look(undone).get(primary_slot) == 0x1000)
    # A slot of parts: the Body group unfolded, the spoiler's list, a part put on and taken off.
    body = f"move {middle_of(named(start, 'shop-group:2'))}; down; up; wait; wait"
    unfolded = lab(body, state="vehicle-shop")
    spoiler = named(unfolded, "shop-slot:8CB81681")
    check("the Body group unfolds to its spoiler", spoiler[2] > spoiler[0])
    open_list = f"{body}; move {middle_of(spoiler)}; down; up; wait; wait"
    listed = lab(open_list, state="vehicle-shop")
    rows = [n for n in (listed.get("boxes") or {}) if n.startswith("shop-part:")]
    check("its list has None and the three spoilers", sorted(rows) == ["shop-part:0", "shop-part:1", "shop-part:2", "shop-part:none"])
    fitted = lab(f"{open_list}; move {middle_of(named(listed, 'shop-part:2'))}; down; up; wait; wait", state="vehicle-shop")
    check("a spoiler chosen is put in its slot", look(fitted).get(spoiler_slot) == 0x4002)
    taken = lab(f"{open_list}; move {middle_of(named(listed, 'shop-part:2'))}; down; up; wait; wait; "
                f"move {middle_of(named(listed, 'shop-part:none'))}; down; up; wait; wait", state="vehicle-shop")
    check("None takes it off again", spoiler_slot not in look(taken) and len(look(taken)) == 3)
    searched = lab(f"{open_list}; type scoop; wait; wait", state="vehicle-shop")
    found = [n for n in (searched.get("boxes") or {}) if n.startswith("shop-part:")]
    check("the search keeps what is called that", found == ["shop-part:2"])


def test_dressing_a_c_actor() -> None:
    # "actor-wardrobe": C Actor 1 on a mark in the first men's shoes of the store, its person made, and the store open on
    # Hoodies (wardrobe_ui.cpp). The stand-in reads the film's list back at once, with a T-shirt and a hairstyle of the
    # person's own look under it.
    def c_actor(result: dict) -> dict:
        return next((one for one in actors(result) if one.get("name") == "C Actor 1"), {})

    def top_down(result: dict, prefix: str) -> list:
        """The controls the store noted whose names begin so, top to bottom."""
        found = [(rect[1], rect[0], name) for name, rect in (result.get("boxes") or {}).items() if name.startswith(prefix)]
        return [name for _, _, name in sorted(found)]

    start = lab("wait", state="actor-wardrobe")
    actor = c_actor(start)
    check("a C Actor's store opens on Hoodies", start.get("wardrobe_open") is True and start.get("wardrobe_view") == "category:3")
    check("for C Actor 1, a C Actor in the shoes of its list",
          start.get("wardrobe_item") == actor.get("id") and actor.get("custom") is True and len(actor.get("dress") or []) == 1)
    check("the camera came to its top as Hoodies was chosen", start.get("frame_view") == "top")
    garments = top_down(start, "wardrobe-garment:")
    check("the hoodies are listed", len(garments) > 3 and start.get("wardrobe_listed", 0) >= len(garments))
    check("its Actor page has Dress", named(start, "actor-dress")[2] > 0)

    # A garment chosen shows its colours; a colour clicked goes on at once, one undo step, and the store stays open.
    choose = f"move {middle_of(named(start, garments[0]))}; down; up; wait; wait"
    chosen = lab(choose, state="actor-wardrobe")
    chips = top_down(chosen, "wardrobe-variant:")
    check("a garment clicked is chosen and its colours show as chips", chosen.get("wardrobe_garment", -1) >= 0 and len(chips) >= 1)
    check("one click on a garment puts nothing on", c_actor(chosen).get("dress") == actor.get("dress"))
    chip = middle_of(named(chosen, chips[0]))
    dressed = lab(f"{choose}; move {chip}; down; up; wait; wait", state="actor-wardrobe")
    check("a colour clicked goes on the actor", len(c_actor(dressed).get("dress") or []) == 2)
    check("as one undo step", (dressed.get("undo") or "").startswith("Dress C Actor 1 in "))
    check("and the store stays open to click on", dressed.get("wardrobe_open") is True)
    undone = lab(f"{choose}; move {chip}; down; up; wait; wait; run undo; wait", state="actor-wardrobe")
    check("undo takes it off again", c_actor(undone).get("dress") == actor.get("dress"))

    # The search narrows the list.
    searched = lab(f"move {middle_of(named(start, 'wardrobe-search'))}; down; up; wait; type zipped; wait; wait", state="actor-wardrobe")
    check("the search keeps the zipped hoodies",
          searched.get("wardrobe_search") == "zipped" and 0 < searched.get("wardrobe_listed", 0) < start.get("wardrobe_listed", 0))

    # The camera to a part, the store and back, and Esc.
    framed = lab(f"move {middle_of(named(start, 'frame:feet'))}; down; up; wait", state="actor-wardrobe")
    check("Feet brings the camera to its feet", framed.get("frame_view") == "feet")
    # The preview of the clothes is on the left. The window covers the picture's right: the
    # actor is framed in the middle of what it leaves, left of the picture's middle.
    across = framed.get("frame_across", 0)
    check("the actor is framed left of the picture's middle, beside the window", -0.8 < across < -0.1)
    trip = f"move {middle_of(named(start, 'store-go'))}; down; up; wait; wait"
    gone = lab(trip, state="actor-wardrobe")
    check("Go to the store takes it there", gone.get("store") is True)
    back = lab(f"{trip}; down; up; wait; wait", state="actor-wardrobe")
    check("and Back to the set brings it back", back.get("store") is False)
    closed = lab("esc; esc up; wait", state="actor-wardrobe")
    check("Esc closes the store", closed.get("wardrobe_open") is False)
    reopened = lab(f"esc; esc up; wait; move {middle_of(named(start, 'actor-dress'))}; down; up; wait", state="actor-wardrobe")
    check("Dress on the Actor page opens it again", reopened.get("wardrobe_open") is True)
    left = lab(f"{trip}; esc; esc up; wait; wait", state="actor-wardrobe")
    check("closed while the actor is at the store, the store brings it back to the set",
          left.get("wardrobe_open") is False and left.get("store") is False)
    # The window opened last closes first: the Animations browser opened over the store (while its search has the
    # keyboard, the first Esc only lets go of it).
    browsing = lab("run animations; wait; wait", state="actor-wardrobe")
    escs = "esc; esc up; wait; wait; " * (2 if browsing.get("typing") else 1)
    over = lab(f"run animations; wait; wait; {escs}wait", state="actor-wardrobe")
    check("Esc closes the browser opened over the store, and the store stays",
          browsing.get("browser_open") is True and over.get("browser_open") is False and over.get("wardrobe_open") is True)

    # Dress like Lucia: what the character the person plays wears goes on the C Actor's list, one undo step.
    lead = named(start, "wardrobe-like-lead")
    check("Dress like Lucia is in the store's footer", lead[2] > 0)
    like = lab(f"move {middle_of(lead)}; down; up; wait; wait", state="actor-wardrobe")
    check("and puts what Lucia wears on C Actor 1's list, one undo step",
          len(c_actor(like).get("dress") or []) == 3 and like.get("undo") == "Dress C Actor 1 like Lucia")
    by_name = lab("wait; run wardrobe-like-lead; wait; wait", state="actor-wardrobe")
    check("the action by its name does the same", c_actor(by_name).get("dress") == c_actor(like).get("dress"))

    # Before its person is made, the footer gives the host's word on why, not that it reads what the actor wears.
    unmade = lab("wait; wait", state="actor-wardrobe-unmade")
    check("before its person is made, the store says what the host says",
          unmade.get("wardrobe_open") is True and unmade.get("wardrobe_note") == "C Actor 1's person is on its way.")

    # What it wears: the list's shoes, and the T-shirt and hair of its own look.
    wearing = lab("wait", state="actor-wardrobe-wearing")
    check("Wearing lists the shoes and the person's T-shirt and hair",
          wearing.get("wardrobe_view") == "wearing" and wearing.get("wardrobe_listed") == 3)
    check("the shoes and the T-shirt can be taken off, the hair only changed",
          named(wearing, "wardrobe-remove:0")[2] > 0 and named(wearing, "wardrobe-remove:1")[2] > 0
          and named(wearing, "wardrobe-remove:2")[2] == 0)
    shoes_off = lab(f"move {middle_of(named(wearing, 'wardrobe-remove:0'))}; down; up; wait; wait", state="actor-wardrobe-wearing")
    undo = shoes_off.get("undo") or ""
    check("the shoes come off its list, one undo step",
          c_actor(shoes_off).get("dress") == [] and undo.startswith("Take ") and undo.endswith(" off C Actor 1"))
    take_own = f"move {middle_of(named(wearing, 'wardrobe-remove:1'))}; down; up; wait; wait"
    own_off = lab(take_own, state="actor-wardrobe-wearing")
    check("a piece of the person's own look comes off by the list too",
          len(c_actor(own_off).get("undress") or []) == 1 and c_actor(own_off).get("dress") == c_actor(wearing).get("dress"))
    check("and is listed as taken off, with Put back", named(own_off, "wardrobe-back:2")[2] > 0)
    put_back = lab(f"{take_own}; move {middle_of(named(own_off, 'wardrobe-back:2'))}; down; up; wait; wait",
                   state="actor-wardrobe-wearing")
    check("Put back puts it on again", c_actor(put_back).get("undress") == []
          and (put_back.get("undo") or "").endswith(" back on C Actor 1"))

    # Its person: one of its model's looks, and another of the city's people under the same clothes.
    person = lab("wait", state="actor-wardrobe-person")
    check("Person lists the city's people, the C Actor itself left out",
          person.get("wardrobe_view") == "person" and person.get("wardrobe_listed") == 8)
    looked = lab(f"move {middle_of(named(person, 'wardrobe-look-next'))}; down; up; wait", state="actor-wardrobe-person")
    check("the next look is one undo step", c_actor(looked).get("outfit") == 2 and looked.get("undo") == "Change C Actor 1's look")
    changed = lab(f"move {middle_of(named(person, 'wardrobe-person-row:1'))}; down; up; wait; "
                  f"move {middle_of(named(person, 'wardrobe-change-person'))}; down; up; wait; wait", state="actor-wardrobe-person")
    check("a person chosen and Change makes it that person, in the same clothes",
          c_actor(changed).get("kit") == "a_m_y_aa_hipsterarty_casual_mixed_mid_00" and c_actor(changed).get("custom") is True
          and c_actor(changed).get("dress") == c_actor(person).get("dress"))
    check("as one undo step", changed.get("undo") == "Change C Actor 1's person")


def test_workspace_handles() -> None:
    r1 = lab("run workspace-in; wait")
    boxes = r1.get("boxes") or {}
    wi = boxes.get("workspace-in") or [0, 0, 0, 0]
    wo = boxes.get("workspace-out") or [0, 0, 0, 0]
    wb = boxes.get("workspace-bar") or [0, 0, 0, 0]
    check("workspace-in shows draggable In, Out, and bar boxes", wi[2] > 0 and wo[2] > 0 and wb[2] > 0)
    ix, iy = int(wi[0] + wi[2] / 2), int(wi[1] + wi[3] - 3)
    ox, oy = int(wo[0] + wo[2] / 2), int(wo[1] + wo[3] / 2)
    bx, by = int(wb[0] + wb[2] / 2), int(wb[1] + wb[3] / 2)

    # Clicking the playhead cap at the top of the ruler still scrubs even when parked on Workspace In.
    cap = lab(f"run workspace-in; wait; move {ix},{int(wi[1] + 5)}; down; move {ix + 80},{int(wi[1] + 5)}; up; wait")
    check("playhead cap keeps scrub priority over Workspace In", cap.get("playhead", 0) > 250 and abs((cap.get("boxes") or {}).get("workspace-in", [0])[0] - wi[0]) < 1.0)

    # Dragging the lower Workspace In bracket moves In without moving the playhead.
    r2 = lab(f"run workspace-in; wait; move {ix},{iy}; down; move {ix - 100},{iy}; up; wait")
    wi2 = (r2.get("boxes") or {}).get("workspace-in") or [0, 0, 0, 0]
    check("dragging Workspace In moves the In handle", wi2[0] < wi[0] - 80 and r2.get("playhead") == 240)

    # Dragging Workspace Out moves Out without moving the playhead.
    r3 = lab(f"run workspace-in; wait; move {ox},{oy}; down; move {ox - 150},{oy}; up; wait")
    wo3 = (r3.get("boxes") or {}).get("workspace-out") or [0, 0, 0, 0]
    check("dragging Workspace Out moves the Out handle", wo3[0] < wo[0] - 120 and r3.get("playhead") == 240)

    # Dragging the bottom workspace bar slides both In and Out together.
    r4a = lab("run workspace-in; move 1000,648; down; up; wait; run workspace-out; wait")
    b4 = r4a.get("boxes") or {}
    wi4, wo4, wb4 = b4["workspace-in"], b4["workspace-out"], b4["workspace-bar"]
    bx4, by4 = int(wb4[0] + wb4[2] / 2), int(wb4[1] + wb4[3] / 2)
    r4b = lab(f"run workspace-in; move 1000,648; down; up; wait; run workspace-out; wait; move {bx4},{by4}; down; move {bx4 + 80},{by4}; up; wait")
    b4b = r4b.get("boxes") or {}
    check("dragging the workspace bar slides In and Out together",
          b4b["workspace-in"][0] > wi4[0] + 60 and b4b["workspace-out"][0] > wo4[0] + 60)

    # Scrubbing the upper half of the ruler inside the workspace still scrubs the playhead.
    r5 = lab(f"run workspace-in; wait; move {bx},{int(wi[1] + 4)}; down; up; wait")
    check("clicking the upper ruler inside the workspace still scrubs",
          r5.get("playhead") != 240 and abs((r5.get("boxes") or {}).get("workspace-in", [0])[0] - wi[0]) < 1.0)

    r6 = lab("run workspace-in; wait; run workspace-clear; wait")
    check("workspace-clear removes the custom workspace bar", "workspace-bar" not in (r6.get("boxes") or {}))


def test_the_graph() -> None:
    """The curves between the keys: found, picked, dragged and bent, as one step of undo each."""
    start = lab("wait; wait", state="graph")
    boxes = start.get("boxes") or {}
    keys = [name for name in boxes if name.startswith("graph-key:")]
    values = [name for name in boxes if name.startswith("graph-value:")]
    check("the graph shows the camera's four keys", len(keys) == 4)
    check("and lists every value with keys", len(values) >= 9)
    plot = boxes.get("graph") or [0, 0, 0, 0]
    check("in place of the tracks", plot[2] > 600 and plot[3] > 60)
    if len(keys) != 4:
        return

    def mid(name: str, of: dict = boxes) -> tuple[float, float]:
        x, y, w, h = of[name]
        return x + w / 2, y + h / 2

    def drag(script: str, a: tuple, b: tuple, more: str = "") -> str:
        half = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
        return (f"{script}; move {a[0]:.1f},{a[1]:.1f}; {more}down; move {half[0]:.1f},{half[1]:.1f}; "
                f"move {b[0]:.1f},{b[1]:.1f}; wait; up; wait; wait")

    x, y = mid("graph-key:1")
    picked = lab(f"wait; wait; move {x:.1f},{y:.1f}; down; up; wait; wait", state="graph")
    check("a click on a key goes to it", picked.get("playhead") == 150)
    check("and shows its two handles", "graph-handle:1:in" in picked["boxes"] and "graph-handle:1:out" in picked["boxes"])
    check("and changes nothing", picked.get("undo") == start.get("undo"))
    big, small = picked["boxes"]["graph-key:1"], picked["boxes"]["graph-key:0"]
    check("and is drawn larger than the others", 1.35 < big[2] / small[2] < 1.45)

    raised = lab(drag("wait; wait", (x, y), (x, y + 24)), state="graph")
    check("a key dragged down is one step", raised.get("undo") == "Change key" and raised.get("keys") == start.get("keys"))
    along = lab(drag("wait; wait", (x, y), (x + 40, y)), state="graph")
    check("a key dragged along keeps its place among the others", along["keys"][1] > 155 and along["keys"][0] == 0 and along["keys"][2] == 330)

    # Picking a key makes room for its handles: let the graph come to rest before one is taken hold of.
    rest = "; ".join(["wait"] * 20)
    settled = lab(f"wait; wait; move {x:.1f},{y:.1f}; down; up; {rest}", state="graph")
    hx, hy = mid("graph-handle:1:out", settled["boxes"])
    pick = f"wait; wait; move {x:.1f},{y:.1f}; down; up; {rest}"
    bent = lab(drag(pick, (hx, hy), (hx + 12, hy - 20)), state="graph")
    check("a handle dragged bends the curve in one step", bent.get("undo") == "Bend curve")
    check("and moves no key", bent.get("keys") == start.get("keys"))
    eased = lab(drag(pick, (hx, hy), (hx + 12, hy - 20)) + "; run graph-linear; wait", state="graph")
    check("an ease of the row above lets go of the handles", eased.get("undo") == "Ease key" and eased["eases"][1] == "linear")

    gone = lab(f"{pick}; key delete; wait; wait", state="graph")
    check("Delete takes the picked key", len(gone.get("keys") or []) == 3)

    # Another value's curve from the list.
    lx, ly = mid("graph-value:2")
    down_it = f"wait; wait; move {lx:.1f},{ly:.1f}; wheel -2; {rest}"
    vx, vy = mid("graph-value:7", lab(down_it, state="graph")["boxes"])
    check("the wheel over the names brings the rest of them up", plot[1] < vy < plot[1] + plot[3])
    other = lab(f"{down_it}; move {vx:.1f},{vy:.1f}; down; up; wait; wait", state="graph")
    check("a value of the list shows its own keys", len([n for n in other["boxes"] if n.startswith("graph-key:")]) == 2)


def test_the_timeline_nearer() -> None:
    """Ctrl and the wheel over the tracks: a part of the film over the whole width, and what is there still where it is drawn."""
    start = lab("wait")
    check("the whole film is shown at first", "time-bar" not in start["boxes"])
    near_it = f"move {at(330)}; ctrl on; wheel 5; ctrl off; wait; wait"
    zoomed = lab(near_it)
    check("nearer, a bar tells which part is shown", "time-bar" in zoomed["boxes"] and "timeline-fit" in zoomed["boxes"])
    picked = lab(f"{near_it}; move {at(330)}; down; up; wait")
    check("the key under the pointer stays under it", picked.get("playhead") == 330 and picked.get("picked") == [330])
    names = lab(f"{near_it}; move {LANE_X - 60},{LANE_Y}; down; up; wait")
    check("a click on a name moves no playhead", names.get("playhead") == zoomed.get("playhead"))
    whole = lab(f"{near_it}; run timeline-fit; wait")
    check("Fit shows the whole film again", "time-bar" not in whole["boxes"])


def test_the_card_of_a_still() -> None:
    # A still of many frames takes up to half a minute: the editor says how far it is, and it can be ended.
    a_moment = "; ".join(["wait"] * 12)   # 0.6 s: a still of one frame is done before, and has no card
    for state in ("still-settling", "still-frames"):
        card = lab(a_moment, state=state)
        cancel = named(card, "progress-cancel")
        check(f"{state}: a card with Cancel is over the editor", cancel[2] > cancel[0])
        ended = lab(f"{a_moment}; move {middle_of(cancel)}; down; up; wait; wait", state=state)
        check(f"{state}: Cancel ends the still", "progress-cancel" not in (ended.get("boxes") or {}))
        escaped = lab(f"{a_moment}; esc; esc up; wait; wait", state=state)
        check(f"{state}: so does Esc", "progress-cancel" not in (escaped.get("boxes") or {}))
    check("no card when nothing is made", "progress-cancel" not in (lab(a_moment).get("boxes") or {}))
    # Nothing plays while one is taken: the still is of the moment it was asked for (found by review, 2026-12-21: the
    # editor's own Play ran the film on under it).
    for action in ("play", "pause", "cinematic", "cine-here", "cine-segment"):
        held = lab(f"wait; run {action}; wait", state="still-frames")
        check(f"{action} waits for the still, and says so",
              held.get("playing") is False and "still is being taken" in held.get("said", ""))
        made = lab(f"wait; run {action}; wait", state="video")
        check(f"{action} waits for a video, and says so",
              made.get("playing") is False and "video is being made" in made.get("said", ""))
    check("with no still about it plays", lab("wait; run play; wait").get("playing") is True)


# Show only the picture: H, its row in the View menu and Esc.
H = "key h; key h up; wait"
ESC = "esc; esc up; wait"


def panels_shown(result: dict) -> bool:
    """The bars and the panels are there: the timeline's freeze button is one of theirs."""
    return result.get("clean") is False and named(result, "timeline-freeze")[2] > 0


def test_only_the_picture() -> None:
    start = lab("wait")
    check("the editor starts with its panels", panels_shown(start))
    alone = lab(f"wait; {H}; wait")
    picture = box(alone, "monitor_at")
    check("H leaves only the picture", alone.get("clean") is True and "timeline-freeze" not in (alone.get("boxes") or {}))
    check("over the whole window", within((0, 0, 1551, 845), picture, 60) and picture[2] - picture[0] > 1450)
    check("and says how the panels come back", alone.get("said") == "Esc or H brings the panels back.")
    for name, keys in (("H", H), ("Esc", ESC), ("its action", "run picture-only; wait")):
        back = lab(f"wait; {H}; {keys}; wait")
        check(f"{name} brings the panels back", panels_shown(back) and box(back, "monitor_at") == box(start, "monitor_at"))
    left = lab(f"wait; run toggle-left; wait; {H}; {H}; wait")
    check("as they were: one hidden before stays hidden", panels_shown(left) and
          box(left, "monitor_at") == box(lab("wait; run toggle-left; wait; wait"), "monitor_at"))
    # A second Esc has nothing left to do with it, and one meant for a window that is away brings the panels first.
    window = lab(f"wait; run animations; wait; {H}; {ESC}; wait")
    check("Esc brings the panels back before it closes a window of theirs", panels_shown(window) and
          window.get("browser_open") is True)

    # Typed in a field they are letters.
    typed = lab("ctrl on; key k; key k up; ctrl off; wait; key h; type h; key h up; key p; type p; key p up; wait")
    check("H and P in Search actions are letters", typed.get("clean") is False and typed.get("said") == start.get("said"))
    named_pose = lab("wait; key h; type h; key h up; key p; type p; key p up; wait", state="keep-pose")
    check("and in a field of a window", named_pose.get("typing") is True and named_pose.get("clean") is False and
          "still" not in named_pose.get("said", ""))

    # What works without the panels.
    keyed = lab(f"wait; {H}; key k; key k up; wait")
    check("K keys the camera without the panels", keyed.get("clean") is True and
          keyed.get("keys") == lab("wait; key k; key k up; wait").get("keys") and keyed.get("keys") != start.get("keys"))
    played = lab(f"wait; {H}; run cinematic; wait; wait")
    check("F3 plays without the panels", played.get("clean") is True and played.get("cinematic") is True)
    spaced = lab(f"wait; {H}; run play; wait; wait")
    check("and so does Play", spaced.get("clean") is True and spaced.get("playing") is True)


def test_the_layers_of_a_still() -> None:
    def click(box) -> str:
        x, y = box[0] + box[2] / 2, box[1] + box[3] / 2
        return f"move {x:.0f},{y:.0f}; wait; down; wait; up; wait; wait"

    opened = lab("wait; wait", state="export-still-layers")
    boxes = opened.get("boxes") or {}
    names = ("Depth", "Green screen", "Matte", "Clean plate")
    check("Export still has a layer for each file beside the picture", all(f"cell:Layers:{name}" in boxes for name in names))
    if not all(f"cell:Layers:{name}" in boxes for name in names) or "still:who" not in boxes:
        check("and whom to cut out", False)
        return
    taken = lab(f"wait; wait; {click(boxes['still:start'])}", state="export-still-layers").get("still_asked") or {}
    check("a still is asked for with the layers that are lit", taken.get("layers") == "depth,matte" and taken.get("who") == [])
    # Several are lit at once: one more, and one less.
    more = f"wait; wait; {click(boxes['cell:Layers:Clean plate'])}; {click(boxes['cell:Layers:Matte'])}"
    after = lab(more, state="export-still-layers").get("boxes") or {}
    taken = lab(f"{more}; {click(after['still:start'])}", state="export-still-layers").get("still_asked") or {}
    check("a click lights one more or puts one out", taken.get("layers") == "depth,clean")
    # The list of whom to cut out stays open for a second tick.
    listed = lab(f"wait; wait; {click(boxes['still:who'])}", state="export-still-layers").get("boxes") or {}
    rows = [box for name, box in sorted(listed.items()) if name.startswith("still:who:")]
    check("the list has the scene's people and vehicles", len(rows) >= 3)
    if len(rows) >= 3:
        away = "move 4,4; wait; down; wait; up; wait; wait"
        two = f"wait; wait; {click(boxes['still:who'])}; {click(rows[-1])}; {click(rows[-2])}; {away}; {click(boxes['still:start'])}"
        taken = lab(two, state="export-still-layers").get("still_asked") or {}
        check("two of them ticked are the two cut out", len(taken.get("who") or []) == 2)
        # Another film's people have the same numbers.
        other = lab(f"{two}; wait; run new-film; wait; wait", state="export-still-layers")
        drop = (other.get("boxes") or {}).get("unsaved:drop")
        elsewhere = f"{two}; wait; run new-film; wait; wait; " + (f"{click(drop)}; " if drop else "") + "run take-still; wait; wait"
        taken = lab(elsewhere, state="export-still-layers").get("still_asked") or {}
        check("ticked in one film, they are not chosen in the next", taken.get("layers") == "depth,matte" and taken.get("who") == [])
    # Without layers there is no row for them, and nothing of the depth where the game has none.
    none = lab(f"wait; wait; {click(boxes['cell:Layers:Depth'])}; {click(boxes['cell:Layers:Matte'])}", state="export-still-layers")
    check("no layers, no list of whom to cut out", "still:who" not in (none.get("boxes") or {}))
    flat = lab("wait; wait", state="export-still-no-depth").get("boxes") or {}
    if "cell:Layers:Green screen" in flat:
        tried = lab(f"wait; wait; {click(flat['cell:Layers:Green screen'])}; {click(flat['still:start'])}", state="export-still-no-depth")
        asked = (tried.get("still_asked") or {}).get("layers")
        check("where the game has no depth its layers cannot be lit, and those chosen before are asked for, to be told why not",
              asked == "depth,matte")
        out = lab(f"wait; wait; {click(flat['cell:Layers:Depth'])}; {click(flat['cell:Layers:Matte'])}; {click(flat['still:start'])}",
                  state="export-still-no-depth")
        check("and those can be put out there", (out.get("still_asked") or {}).get("layers") == "none")
    # Its answer is longer than the picture is wide: it goes on below, as far as the reason that ends it.
    answer = (lab("wait; wait", state="still-partly", size="1280x720").get("boxes") or {}).get("toast") or [0, 0, 0, 0]
    short = (lab("wait; run unkey; wait", state="toast", size="1280x720").get("boxes") or {}).get("toast") or [0, 0, 0, 0]
    check("a long answer of a still goes on in lines below", 0 < short[3] < answer[3])


def test_the_layers_of_a_video() -> None:
    def click(box: list[float]) -> str:
        x, y = box[0] + box[2] / 2, box[1] + box[3] / 2
        return f"move {x:.0f},{y:.0f}; wait; down; wait; up; wait; wait"

    state = "export-video-layers"
    boxes = lab("wait; wait", state=state).get("boxes") or {}
    there = "video:separate" in boxes and "video:start" in boxes and "video:advanced" in boxes
    check("Export video has one tick for its layers, and nothing more of them while it is off", there and "cell:Layers:Depth" not in boxes)
    if not there:
        return
    plain = lab(f"wait; wait; {click(boxes['video:start'])}", state=state).get("video_asked") or {}
    check("a video is asked for without layers at first", plain.get("separate") is False)
    on = f"wait; wait; {click(boxes['video:separate'])}"
    boxes = lab(on, state=state).get("boxes") or {}
    names = ("Depth", "Green screen", "Matte", "Clean plate")
    there = all(f"cell:Layers:{name}" in boxes for name in names) and "video:who" in boxes
    check("with the tick there is a list of them", there)
    if not there:
        return
    taken = lab(f"{on}; {click(boxes['video:start'])}", state=state).get("video_asked") or {}
    check("a video is asked for with the layers that are lit", taken.get("separate") is True and taken.get("layers") == "depth,matte" and taken.get("who") == [])
    more = f"{on}; {click(boxes['cell:Layers:Clean plate'])}; {click(boxes['cell:Layers:Matte'])}"
    after = lab(more, state=state).get("boxes") or {}
    taken = lab(f"{more}; {click(after['video:start'])}", state=state).get("video_asked") or {}
    check("a click lights one more of a video's or puts one out", taken.get("layers") == "depth,clean")
    listed = lab(f"{on}; {click(boxes['video:who'])}", state=state).get("boxes") or {}
    rows = [box for name, box in sorted(listed.items()) if name.startswith("video:who:")]
    check("a video's list has the scene's people and vehicles", len(rows) >= 3)
    if len(rows) >= 3:
        away = "move 4,4; wait; down; wait; up; wait; wait"
        one = f"{on}; {click(boxes['video:who'])}; {click(rows[-1])}; {away}; {click(boxes['video:start'])}"
        taken = lab(one, state=state).get("video_asked") or {}
        check("the one ticked is the one a video cuts out", len(taken.get("who") or []) == 1)
    finer = lab(f"{on}; {click(boxes['video:advanced'])}", state=state).get("boxes") or {}
    check("a video with layers is made of 8 frames or 16 each", "cell:Samples/frame:8" in finer and "cell:Samples/frame:Off" not in finer)
    none = f"{on}; {click(boxes['cell:Layers:Matte'])}; {click(boxes['cell:Layers:Depth'])}"
    out = lab(f"{none}; {click(boxes['video:advanced'])}", state=state).get("boxes") or {}
    check("the last one put out takes the tick away", "video:separate" in out and "cell:Layers:Depth" not in out and "cell:Samples/frame:Off" in out)

    # On a low screen its rows scroll, and what starts it stays in sight: as low as the editor's size still allows.
    low = {"state": state, "size": "1280x676", "scale": "1.0"}
    all_rows, open_rows = "wait; wait", 0
    for name in ("cell:Range:Custom", "video:advanced", "video:separate"):
        box = (lab(all_rows, **low).get("boxes") or {}).get(name)
        if box:
            all_rows += f"; {click(box)}"
            open_rows += 1
    full = lab(f"{all_rows}; wait; wait", **low).get("boxes") or {}
    check("on a low screen the window has all its rows", open_rows == 3 and "video:start" in full and "video:who" in full)
    if open_rows == 3 and "video:start" in full and "video:who" in full:
        start, row = full["video:start"], full["video:who"]
        check("Export stays within it", start[1] + start[3] <= 676)
        wheel = f"{all_rows}; wait; wait; move {row[0] + row[2] / 2:.0f},{row[1] - 60:.0f}; wheel -20" + "; wait" * 30
        rolled = lab(wheel, **low).get("boxes") or {}
        check("the wheel moves the rows and not the button", rolled.get("video:who", row)[1] < row[1] - 10 and rolled.get("video:start") == start)
        cell = rolled.get("cell:Layers:Clean plate")
        if cell:
            asked = lab(f"{wheel}; {click(cell)}; {click(start)}", **low).get("video_asked") or {}
            check("and one that came up is clicked where it is", asked.get("layers") == "depth,matte,clean")

    flat_state = "export-video-no-depth"
    flat = lab(on, state=flat_state).get("boxes") or {}
    check("the list is there without a depth too", "cell:Layers:Green screen" in flat and "video:start" in flat)
    if "cell:Layers:Green screen" in flat and "video:start" in flat:
        asked = lab(f"{on}; {click(flat['cell:Layers:Green screen'])}; {click(flat['video:start'])}", state=flat_state).get("video_asked") or {}
        check("where the game has no depth the tick lights the plate, and no click a green screen", asked.get("layers") == "depth,matte,clean")
        out = f"{on}; {click(flat['cell:Layers:Depth'])}; {click(flat['cell:Layers:Matte'])}; {click(flat['video:start'])}"
        asked = lab(out, state=flat_state).get("video_asked") or {}
        check("and those chosen before can be put out there", asked.get("layers") == "clean")


def test_the_range_of_a_video() -> None:
    state = "export-video-layers"
    whole = named(lab("wait; wait", state=state), "cell:Range:Custom")
    on = f"wait; wait; move {middle_of(whole)}; wait; down; wait; up; wait; wait"
    start = lab(on, state=state)
    first, last = named(start, "video:from"), named(start, "video:to")
    check("one's own stretch has its two sliders", first[2] > first[0] and last[2] > last[0])
    if first[2] <= first[0] or last[2] <= last[0]:
        return
    end = start["length"] - 1

    def slide(rect: tuple, *parts: float) -> str:
        return (f"move {along(rect, parts[0])}; wait; down; wait; " +
                "; ".join(f"move {along(rect, part)}; wait" for part in parts[1:]) + "; up; wait; wait")

    half = f"{on}; {slide(last, 0.9, 0.7, 0.5)}"
    before = lab(half, state=state)
    check("To is dragged", before["capture"][0] == start["capture"][0] and near(before["capture"][1], round(end * 0.5), 5))
    past = f"{half}; {slide(first, 0.1, 0.3, 0.6, 0.8)}"
    after = lab(past, state=state)
    check("From dragged past To takes it along", near(after["capture"][0], round(end * 0.8), 5) and after["capture"][1] == after["capture"][0] + 1)
    check("and the sliders stay", named(after, "video:from") == first and named(after, "video:to") == last)
    back = lab(f"{past}; run undo; wait", state=state)
    check("the whole drag is one step of undo", back["capture"] == before["capture"] and back.get("undo") == "Change capture range")
    check("and so is the one before it", lab(f"{past}; run undo; wait; run undo; wait", state=state)["capture"] == start["capture"])
    below = lab(f"{past}; {slide(last, 0.8, 0.5, 0.2)}", state=state)
    check("To dragged below From takes it along", near(below["capture"][1], round(end * 0.2), 5) and below["capture"][0] == below["capture"][1] - 1)


def test_overlays_as_layers() -> None:
    def click(box: list[float]) -> str:
        x, y = box[0] + box[2] / 2, box[1] + box[3] / 2
        return f"move {x:.0f},{y:.0f}; wait; down; wait; up; wait; wait"

    for what, asked in (("video", "video_asked"), ("still", "still_asked")):
        state, on = f"export-{what}-overlays", "wait; wait"
        boxes = lab(on, state=state).get("boxes") or {}
        if what == "video" and "video:separate" in boxes:
            on += f"; {click(boxes['video:separate'])}"
            boxes = lab(on, state=state).get("boxes") or {}
        there = "cell:Layers:Overlays" in boxes and f"{what}:start" in boxes
        check(f"a {what} of a film with overlays can have them as layers", there)
        if not there:
            continue
        other = lab(on, state=f"export-{what}-layers").get("boxes") or {}
        check(f"a {what} of a film without them is not offered any", "cell:Layers:Depth" in other and "cell:Layers:Overlays" not in other)
        cells = [box for name, box in boxes.items() if name.startswith("cell:Layers:")]
        start = boxes[f"{what}:start"]
        check(f"the {what}'s five layers are beside each other, over the button", len(cells) == 5 and len({box[1] for box in cells}) == 1
              and all(box[1] + box[3] < start[1] for box in cells))
        first = lab(f"{on}; {click(start)}", state=state).get(asked) or {}
        turned = lab(f"{on}; {click(boxes['cell:Layers:Overlays'])}; {click(start)}", state=state).get(asked) or {}
        check(f"a click turns the {what}'s over", isinstance(first.get("overlay-layers"), bool)
              and turned.get("overlay-layers") is (not first["overlay-layers"]) and turned.get("layers", "").startswith("depth,matte"))
        if first.get("overlay-layers") is not True:
            on += f"; {click(boxes['cell:Layers:Overlays'])}"
        for layer in ("Depth", "Matte"):   # those that are lit beside it
            on += f"; {click(boxes[f'cell:Layers:{layer}'])}"
        gone = on + "; run undo; wait" * 4 + "; wait"   # the film's overlays, and what the state did after them
        after = lab(gone, state=state).get("boxes") or {}
        there = "cell:Layers:Overlays" not in after and f"{what}:start" in after
        check(f"with the film's overlays taken out the {what}'s window does not offer them any more", there)
        if there:
            alone = lab(f"{gone}; {click(after[f'{what}:start'])}", state=state).get(asked) or {}
            check(f"and the {what} is asked for without them, though they were chosen", alone.get("overlay-layers") is False and alone.get("layers") == "none")


def test_a_still_through_the_real_lens() -> None:
    def click(box) -> str:
        x, y = box[0] + box[2] / 2, box[1] + box[3] / 2
        return f"move {x:.0f},{y:.0f}; wait; down; wait; up; wait; wait"

    boxes = lab("wait; wait", state="export-still-layers").get("boxes") or {}
    if "cell:Real lens:64" not in boxes:
        check("Export still has the real lens", False)
        return
    lit = f"wait; wait; {click(boxes['cell:Real lens:64'])}"
    after = lab(lit, state="export-still-layers").get("boxes") or {}
    check("its frames stand in for the smoothing", "cell:Smoothing:16" in boxes and "cell:Smoothing:16" not in after)
    check("and it has no layers, so nobody to cut out", "still:who" not in after)
    tried = f"{lit}; {click(after['cell:Layers:Clean plate'])}; {click(after['still:start'])}"
    taken = lab(tried, state="export-still-layers").get("still_asked") or {}
    check("a still is asked for through the lens and without layers", taken.get("lens") == 64 and taken.get("layers") == "none")
    back = f"{lit}; {click(after['cell:Real lens:Off'])}"
    again = lab(back, state="export-still-layers").get("boxes") or {}
    check("off again, the layers chosen before are back", "still:who" in again and "cell:Smoothing:16" in again)
    video = lab("wait; wait", state="export-video-lens").get("boxes") or {}
    check("a video through the lens shows it, and no samples beside it",
          "cell:Real lens:64" in video and "cell:Samples/frame:8" not in video)

    state = "export-video-layers"
    start = lab("wait; wait", state=state).get("boxes") or {}
    if "video:separate" not in start or "video:advanced" not in start:
        check("Export video has the tick for its layers and its advanced rows", False)
        return
    both = f"wait; wait; {click(start['video:separate'])}; {click(start['video:advanced'])}"
    boxes = lab(both, state=state).get("boxes") or {}
    check("a video can have layers or the lens", "cell:Layers:Depth" in boxes and "cell:Real lens:64" in boxes)
    if "cell:Real lens:64" in boxes:
        both += f"; {click(boxes['cell:Real lens:64'])}"
        lens = lab(both, state=state).get("boxes") or {}
        check("through the lens it has no list of layers", "video:separate" in lens and "cell:Layers:Depth" not in lens)
        if "video:separate" in lens and "cell:Real lens:Off" in lens:
            still_off = lab(f"{both}; {click(lens['video:separate'])}", state=state).get("boxes") or {}
            check("and a click on the tick brings none", "cell:Layers:Depth" not in still_off)
            back = lab(f"{both}; {click(lens['video:separate'])}; {click(lens['cell:Real lens:Off'])}", state=state).get("boxes") or {}
            check("with the lens off the layers are back as they were", "cell:Layers:Depth" in back)


def test_windows_over_the_picture_alone() -> None:
    # A window that is drawn over the picture stays there, and Esc closes it before it brings the panels back.
    # (The two export states start with theirs open: the first Esc closes it, and is the first check of that.)
    for name, action, flag, state in (("Export video", "export-video", "export_open", "export-video-finer"),
                                      ("Export still", "export-still", "still_open", "export-still-finer"),
                                      ("the render queue", "render-queue", "queue_open", "camera"),
                                      ("the camera moves", "move-push", "move_open", "camera"),
                                      ("Settings", "settings", "settings_open", "camera"),
                                      ("the shortcuts sheet", "shortcuts", "shortcuts_open", "camera"),
                                      ("Go to a place", "places-open", "places_open", "world-places")):
        opened = lab(f"wait; {ESC}; {H}; run {action}; wait; wait", state=state)
        check(f"{name} opens over the picture alone", opened.get(flag) is True and opened.get("clean") is True)
        once = lab(f"wait; {ESC}; {H}; run {action}; wait; wait; {ESC}; wait", state=state)
        check(f"Esc closes {name} and leaves the picture alone", once.get(flag) is False and once.get("clean") is True)
        twice = lab(f"wait; {ESC}; {H}; run {action}; wait; wait; {ESC}; {ESC}; wait", state=state)
        check(f"and the next Esc, after {name}, brings the panels back", panels_shown(twice))
        plain = lab(f"wait; {ESC}; run {action}; wait; wait; {ESC}; wait", state=state)
        check(f"Esc closes {name} with the panels up too", plain.get(flag) is False and panels_shown(plain))
    # The sheet has the keyboard: H does nothing under it.
    sheet = lab(f"wait; key f1; key f1 up; wait; {H}; wait")
    check("H does nothing under the shortcuts sheet", sheet.get("shortcuts_open") is True and sheet.get("clean") is False)
    # A still or a video under way has its card over the picture, and its Esc.
    still = lab("; ".join(["wait"] * 12) + f"; {H}; wait", state="still-frames")
    check("H waits for a still under way", still.get("clean") is False and named(still, "progress-cancel")[2] > 0)

    # What is drawn with the panels brings them back.
    for name, action in (("a page", "page-look"), ("a panel's own action", "toggle-timeline"),
                         ("the animation browser", "animations"), ("the camera monitor", "camera-monitor"),
                         ("multi-view", "multi-view"), ("Add an actor", "add-actor"), ("Add a vehicle", "add-vehicle")):
        asked = lab(f"wait; {H}; run {action}; wait; wait", state="vehicle-city" if "vehicle" in action else "camera")
        check(f"{name} brings the panels back", asked.get("clean") is False)
    timeline = lab(f"wait; {H}; ctrl on; key 2; key 2 up; ctrl off; wait; wait")
    check("Ctrl+2 brings the timeline back, not takes it away", panels_shown(timeline))
    walk = lab(f"wait; {H}; run draw-walk; wait; wait", state="actor-mark")
    check("a walk to draw brings the panels back", walk.get("clean") is False)
    # While something is in hand in the picture its words and handles are needed: H says so.
    held = lab(f"wait; run draw-walk; wait; {H}; wait", state="actor-mark")
    check("H waits for the walk being drawn", held.get("clean") is False and "first" in held.get("said", ""))

    # A take: its question is asked in the picture, and the panels are there for the answer.
    question = lab(f"wait; {H}; run record; wait; wait", state="vehicle-city")
    check("Record's question is asked over the picture alone", question.get("record_question") is True and
          question.get("clean") is True)
    taken = lab(f"wait; {H}; run record; wait; {HIDE}; wait; wait", state="vehicle-city")
    check("a take that comes back finds the panels", taken.get("recorded") is True and taken.get("clean") is False)
    answer = lab(f"wait; wait; {H}; wait; wait", state="take-question")
    check("H while a take waits for its answer hides the panels as asked", answer.get("clean") is True)


def test_a_still_by_its_key() -> None:
    # The stand-in takes no stills: the action the menu runs says so, and the key runs the same one.
    menu = lab("wait; run take-still; wait")
    key = lab("wait; key p; key p up; wait")
    check("P takes a still, by the menu's own action", "still" in key.get("said", "") and key.get("said") == menu.get("said"))
    check("which changes nothing of the film", key.get("can_undo") == menu.get("can_undo") and key.get("keys") == menu.get("keys"))
    alone = lab(f"wait; {H}; key p; key p up; wait")
    check("without the panels too", alone.get("clean") is True and alone.get("said") == menu.get("said"))
    # Settings > Keys has both, with the keys the person gives them ("settings-changed": P pauses).
    given = lab("wait; esc; esc up; wait; key p; key p up; wait", state="settings-changed")
    check("a P given to another action is that action's alone", "still" not in given.get("said", ""))


def test_the_shortcuts_sheet() -> None:
    groups_of = lambda result: {name[len("shortcuts:"):]: named(result, name) for name in (result.get("boxes") or {})
                                if name.startswith("shortcuts:")}
    for size in ("1280x720", "1366x768", "1600x900", "1920x1080", "2560x1440"):
        width, height = (int(side) for side in size.split("x"))
        for scale in ("0", "1"):   # the size the editor opens with there, and its full size
            sheet = lab("wait; wait", state="shortcuts", size=size, scale=scale)
            whole, groups = named(sheet, "shortcuts"), groups_of(sheet)
            what = f"{size} at {sheet.get('scale')}"
            check(f"{what}: the sheet is inside the window", whole[2] > whole[0] and within(whole, (0, 0, width, height)))
            check(f"{what}: no row cut short", "shortcuts-cut" not in (sheet.get("boxes") or {}))
            check(f"{what}: with every group", list(sheet.get("sheet") or {}) and set(groups) == set(sheet.get("sheet") or {}))
            check(f"{what}: each inside the sheet", all(within(group, whole) for group in groups.values()))
            check(f"{what}: none over another", not any(
                a != b and groups[a][0] < groups[b][2] and groups[b][0] < groups[a][2] and
                groups[a][1] < groups[b][3] - 0.5 and groups[b][1] < groups[a][3] - 0.5 for a in groups for b in groups))
            feet = {}
            for left, _, _, bottom in groups.values():
                feet[left] = max(feet.get(left, 0), bottom)
            check(f"{what}: Flying comes first", bool(groups) and groups["Flying"][0] == min(feet) and
                  groups["Flying"][1] == min(group[1] for group in groups.values()))
            if size == "1920x1080":
                check(f"{what}: even columns", max(feet.values()) - min(feet.values()) < 0.25 * (whole[3] - whole[1]))

    rows = lambda result, group: {title: keys for title, keys in (result.get("sheet") or {}).get(group, [])}
    plain = lab("wait", state="shortcuts")
    flying = rows(plain, "Flying")
    check("the sheet says how the editor opens and the camera is flown",
          flying.get("Open or close the editor") == ["F2"] and flying.get("Hold to fly and look around") == ["Right mouse"] and
          flying.get("Forward, left, back, right") == ["W", "A", "S", "D"] and flying.get("Up") == ["Space", "E"] and
          flying.get("Down") == ["Ctrl", "Q"] and flying.get("Faster, slower while held") == ["Shift", "Alt"] and
          flying.get("Roll left, right") == ["Z", "C"] and flying.get("Level the camera") == ["R"] and
          flying.get("Zoom") == ["Wheel"] and flying.get("Key while flying") == ["Middle mouse"])
    check("what plays and what stops", rows(plain, "Playback").get("Play cinematic") == ["F3"] and
          rows(plain, "Playback").get("Stop playing") == ["F4"])
    check("the picture alone and a still", rows(plain, "View").get("Show only the picture") == ["H"] and
          rows(plain, "File").get("Take a still") == ["P"])
    changed = lab(f"wait; {ESC}; key u; key u up; wait", state="shortcuts-changed")
    flying = rows(changed, "Flying")
    check("keys the person changed are the ones shown", flying.get("Open or close the editor") == ["F12"] and
          flying.get("Forward, left, back, right") == ["Up", "Left", "Down", "Right"] and
          len(flying.get("Roll left, right", [])) == 2 and flying["Roll left, right"][1] == "C" and rows(changed, "View").get("Show only the picture") == ["U"])
    check("and the note names the one that brings the panels back", changed.get("clean") is True and
          changed.get("said") == "Esc or U brings the panels back.")
    closed = lab("wait; key f1; key f1 up; wait; key f1; key f1 up; wait")
    check("F1 opens the sheet and closes it", closed.get("shortcuts_open") is False and
          lab("wait; key f1; key f1 up; wait").get("shortcuts_open") is True)


# --- the saved scenes: files in a folder of the test's own (tools/ui-lab/sample_scenes.cpp says which) -------------------

NEWEST = ["Test drive", "Military/Night watch", "Miami street/Night watch"]
SCENES = "1280x720"


def scenes(result: dict) -> dict:
    return result.get("scenes", {})


def spot(result: dict, name: str) -> str:
    """The middle of a named box, as a script moves to it."""
    return middle_of(named(result, name))


def click(where: str) -> str:
    return f"move {where}; down; up"


def press(key: str) -> str:
    return f"key {key}; key {key} up"


def files_in(home: str) -> list:
    """The films there, as Military/Night watch."""
    found = []
    films = os.path.join(home, "Films")
    for folder, _, names in os.walk(films):
        for name in names:
            if name.endswith(".gta6film"):
                found.append(os.path.relpath(os.path.join(folder, name), films).replace("\\", "/")[:-len(".gta6film")])
    return sorted(found)


def in_films(home: str, path: str) -> bool:
    return os.path.exists(os.path.join(home, "Films", *path.split("/")))


def test_the_saved_scenes() -> None:
    start = lab("wait", state="scenes-5", size=SCENES)
    listed = scenes(start)
    check("the list shows all scenes, the one saved last first", listed.get("open") is True and listed.get("project") == "*"
          and listed.get("shown", [])[:3] == NEWEST and len(listed.get("shown", [])) == 5)
    check("every folder is a project, one without scenes too", len(listed.get("projects", [])) == 5 and "Music video" in listed["projects"])
    check("the first is chosen", listed.get("chosen") == NEWEST[:1])
    military = click(spot(start, "scenes:project:Military"))
    one = scenes(lab(f"{military}; wait", state="scenes-5", size=SCENES))
    check("a project shows its own scenes", one.get("project") == "Military" and one.get("shown") == ["Military/Night watch", "Military/Dawn patrol"])
    loose = scenes(lab(f"{click(spot(start, 'scenes:none'))}; wait", state="scenes-5", size=SCENES))
    check("those without a project are together", loose.get("shown", [""])[0] == "Test drive" and len(loose.get("shown", [])) == 2)
    named_order = scenes(lab(f"{click(spot(start, 'scenes:by-name'))}; {military}; wait", state="scenes-5", size=SCENES))
    check("by name", named_order.get("shown") == ["Military/Dawn patrol", "Military/Night watch"])

    search = f"{click(spot(start, 'scenes:search'))}; type night; wait"
    found = scenes(lab(search, state="scenes-5", size=SCENES))
    check("the search finds a part of a name in every project", found.get("shown") == NEWEST[1:] and found.get("chosen") == NEWEST[1:2])
    keyed = scenes(lab("ctrl on; key f; key f up; ctrl off; type drive night; wait", state="scenes-5", size=SCENES))
    check("Ctrl+F goes to it", keyed.get("search") == "drive night" and keyed.get("shown") == [])
    cleared = scenes(lab(f"{search}; esc; esc up; wait", state="scenes-5", size=SCENES))
    check("Esc clears it", cleared.get("open") is True and cleared.get("search") == "" and len(cleared.get("shown", [])) == 5)
    check("and then closes the list", scenes(lab(f"{search}; esc; esc up; wait; esc; esc up; wait", state="scenes-5", size=SCENES)).get("open") is False)

    keys = scenes(lab("arrow-down; arrow-down up; shift on; arrow-down; arrow-down up; shift off; wait", state="scenes-5", size=SCENES))
    check("the arrow keys walk the list, with Shift they choose on", keys.get("chosen") == NEWEST[1:])
    check("End is the last one", scenes(lab(f"{press('end')}; wait", state="scenes-5", size=SCENES)).get("chosen") == ["Military/Dawn patrol"])
    projects = scenes(lab("left; left up; arrow-down; arrow-down up; arrow-down; arrow-down up; wait", state="scenes-5", size=SCENES))
    check("Left goes to the projects", projects.get("project") == "Car commercials")
    both = f"{click(spot(start, 'scene:Test drive'))}; ctrl on; {click(spot(start, 'scene:Miami street/Night watch'))}; ctrl off"
    check("Ctrl chooses several", scenes(lab(f"{both}; wait", state="scenes-5", size=SCENES)).get("chosen") == [NEWEST[0], NEWEST[2]])
    check("and Enter opens none of them", scenes(lab(f"{both}; enter; enter up; wait", state="scenes-5", size=SCENES)).get("open") is True)
    through = f"{click(spot(start, 'scene:Test drive'))}; shift on; {click(spot(start, 'scene:Miami street/Night watch'))}; shift off"
    check("Shift chooses up to there", scenes(lab(f"{through}; wait", state="scenes-5", size=SCENES)).get("chosen") == NEWEST)

    opened = lab(f"{click(spot(start, 'scene:Miami street/Night watch'))}; enter; enter up; wait", state="scenes-5", size=SCENES)
    check("Enter opens the chosen one", scenes(opened).get("open") is False and opened.get("film_path", "").endswith("Miami street\\Night watch.gta6film")
          and opened.get("lut") == "Dusk.cube")
    twice = lab(f"{click(spot(start, 'scene:Miami street/Night watch'))}; down; up; wait", state="scenes-5", size=SCENES)
    check("a double click does too", twice.get("film_path", "").endswith("Miami street\\Night watch.gta6film"))
    change = f"seek 150; run unkey; {click(spot(start, 'scene:Test drive'))}; enter; enter up; wait"
    asked = lab(change, state="scenes-5", size=SCENES)
    check("changes that are not saved are asked about first", asked.get("film_path", "").endswith("Military\\Night watch.gta6film")
          and asked.get("film_changed") is True and scenes(asked).get("open") is False)
    check("another Enter saves them and opens it", lab(f"{change}; enter; enter up; wait", state="scenes-5", size=SCENES).get("film_path", "").endswith("Films\\Test drive.gta6film"))
    none = lab("wait; arrow-down; arrow-down up; enter; enter up; key delete; key delete up; key f2; key f2 up; wait", state="scenes-0", size=SCENES)
    check("without any scenes the keys do nothing", scenes(none).get("open") is True and scenes(none).get("asks") == 0 and scenes(none).get("shown") == [])
    with tempfile.TemporaryDirectory() as home:
        lab(f"{military}; {click(spot(start, 'scenes:by-name'))}; esc; esc up; wait; run open-film; wait", state="scenes-5", size=SCENES, home=home)
        again = scenes(lab(f"{military}; esc; esc up; wait; run open-film; wait", state="scenes-5", size=SCENES, home=home))
        check("the project looked at last is shown again", again.get("project") == "Military" and len(again.get("shown", [])) == 2)


def test_moving_saved_scenes() -> None:
    for state in ("scenes-5", "scenes-5-late"):   # done at once, and three frames later, as the thread in the game does it
        rest = "; wait; wait; wait; wait; wait"
        start = lab(rest[2:], state=state, size=SCENES)
        x, y = (float(v) for v in spot(start, "scene:Military/Night watch").split(","))
        target = spot(start, "scenes:project:Music video")
        with tempfile.TemporaryDirectory() as home:
            chosen = f"{click(spot(start, 'scene:Miami street/Night watch'))}; ctrl on; {click(spot(start, 'scene:Test drive'))}; ctrl off"
            moved = lab(f"wait; wait; wait; wait; {chosen}; down; move {x},{y + 8}; move {target}; wait; up{rest}", state=state, size=SCENES, home=home)
            check(f"{state}: chosen scenes are dragged onto a project", files_in(home) == sorted(
                ["Music video/Night watch", "Music video/Test drive", "Military/Night watch", "Military/Dawn patrol"] + [f for f in files_in(home) if f.startswith("Two ")])
                and len(files_in(home)) == 5)
            check(f"{state}: and it says so", scenes(moved).get("said") == "2 scenes are in Music video now." and len(scenes(moved).get("chosen", [])) == 2)
            check(f"{state}: preview and LUT went along", in_films(home, "Music video/Previews/Night watch.preview") and in_films(home, "Music video/LUTs/Dusk.cube")
                  and in_films(home, "Miami street/LUTs/Dusk.cube") and not in_films(home, "Miami street/Previews/Night watch.preview"))
        with tempfile.TemporaryDirectory() as home:
            # The film that is open, changed and not saved: it follows, and is saved to where it is now.
            drag = f"wait; wait; wait; seek 150; run unkey; move {x},{y}; down; move {x},{y + 8}; move {target}; wait; up{rest}"
            follows = lab(drag, state=state, size=SCENES, home=home)
            check(f"{state}: the open film follows its file and stays changed", follows.get("film_path", "").endswith("Music video\\Night watch.gta6film")
                  and follows.get("film_changed") is True)
        with tempfile.TemporaryDirectory() as home:
            before = lab(f"{drag}; run save-film; wait", state=state, size=SCENES, home=home)
            check(f"{state}: Save writes to the new place only", before.get("film_changed") is False and "Music video/Night watch" in files_in(home)
                  and "Military/Night watch" not in files_in(home))
    start = lab("wait", state="scenes-5", size=SCENES)
    with tempfile.TemporaryDirectory() as home:
        lab(f"move {x},{y}; down; move {x},{y + 8}; move {spot(start, 'scenes:all')}; wait; up; wait", state="scenes-5", size=SCENES, home=home)
        check("dropped where no project is, it stays", "Military/Night watch" in files_in(home))
        # By the menu, into a project named there.
        menu = f"move {x},{y}; rdown; rup; wait; wait"
        opened = lab(menu, state="scenes-5", size=SCENES, home=home)
        sub = f"{menu}; move {spot(opened, 'scenes:menu:move')}; wait; wait; wait; wait; wait; wait; wait"
        opened = lab(sub, state="scenes-5", size=SCENES, home=home)
        there = named(opened, "scenes:move-new")
        beside = named(opened, "scenes:menu:move")
        # Along the row first, as a hand goes: the menu beside stays open.
        level = (beside[1] + beside[3]) / 2
        way = f"move {beside[2] - 6:.0f},{level:.0f}; move {there[0] + 12:.0f},{level:.0f}; move {middle_of(there)}"
        lab(f"{sub}; {way}; down; up; wait; wait; type Heist: day 1; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        made = [f for f in files_in(home) if f.startswith("Heist") and f.endswith("/Night watch")]
        check("the menu moves it into a new project", len(made) == 1 and "Military/Night watch" not in files_in(home))


def test_renaming_and_deleting_saved_scenes() -> None:
    start = lab("wait", state="scenes-5", size=SCENES)
    second = click(spot(start, "scene:Military/Night watch"))
    asked = lab(f"{second}; {press('f2')}; wait", state="scenes-5", size=SCENES)
    check("F2 asks for the new name", scenes(asked).get("asks") == 1 and asked.get("typing") is True)
    with tempfile.TemporaryDirectory() as home:
        renamed = lab(f"{second}; {press('f2')}; wait; type Harbour at night; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("the scene, its file and its preview are called that", "Military/Harbour at night" in files_in(home) and "Military/Night watch" not in files_in(home)
              and in_films(home, "Military/Previews/Harbour at night.preview") and scenes(renamed).get("asks") == 0)
        check("the open film too, and nothing is there to save", renamed.get("film_title") == "Harbour at night" and renamed.get("film_changed") is False
              and renamed.get("film_path", "").endswith("Harbour at night.gta6film"))
    with tempfile.TemporaryDirectory() as home:
        taken = lab(f"{second}; {press('f2')}; wait; type Dawn patrol; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("a name that is taken is not taken again", scenes(taken).get("asks") == 1 and "Military/Night watch" in files_in(home))
        copied = lab(f"{second}; ctrl on; key d; key d up; ctrl off; wait", state="scenes-5", size=SCENES, home=home)
        check("Ctrl+D makes a copy with the next number", "Military/Night watch 2" in files_in(home) and scenes(copied).get("chosen") == ["Military/Night watch 2"]
              and in_films(home, "Military/Previews/Night watch 2.preview") and copied.get("film_title") == "Night watch")
    with tempfile.TemporaryDirectory() as home:
        question = lab(f"{second}; {press('delete')}; wait", state="scenes-5", size=SCENES, home=home)
        check("Delete asks first", scenes(question).get("asks") == 2 and "Military/Night watch" in files_in(home))
        lab(f"{second}; {press('delete')}; wait; esc; esc up; wait", state="scenes-5", size=SCENES, home=home)
        lab(f"{second}; {press('delete')}; wait; {click(spot(question, 'scenes:no'))}; wait", state="scenes-5", size=SCENES, home=home)
        check("Esc and Cancel leave it", "Military/Night watch" in files_in(home))
        gone = lab(f"{second}; {press('delete')}; wait; {click(spot(question, 'scenes:yes'))}; wait", state="scenes-5", size=SCENES, home=home)
        check("then it is in the bin with its preview", "Military/Night watch" not in files_in(home) and len(files_in(home)) == 4
              and sorted(os.listdir(os.path.join(home, "Bin"))) == ["Night watch.gta6film", "Night watch.preview"])
        check("the one that was open stays open, in no file", gone.get("film_path") == "" and gone.get("film_changed") is True
              and scenes(gone).get("said") == "Night watch is in the recycle bin.")
    with tempfile.TemporaryDirectory() as home:
        several = f"ctrl on; key a; key a up; ctrl off; {press('delete')}; wait"
        check("all of them at once", scenes(lab(several, state="scenes-5", size=SCENES, home=home)).get("asks") == 2)
        lab(f"{several}; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("go together", files_in(home) == [] and in_films(home, "Military"))

    closed = lab(f"move {spot(start, 'scene:Test drive')}; rdown; rup; wait; wait; esc; esc up; wait; wait", state="scenes-5", size=SCENES)
    check("Esc closes a menu and leaves the window", scenes(closed).get("open") is True and "scenes:menu:open" not in closed.get("boxes", {}))

    # A project: its menu has its name, its place in the queue and its end.
    menu = f"move {spot(start, 'scenes:project:Military')}; rdown; rup; wait; wait"
    shown = lab(menu, state="scenes-5", size=SCENES)
    with tempfile.TemporaryDirectory() as home:
        lab(f"{menu}; {click(spot(shown, 'scenes:menu:rename-project'))}; wait; wait; type Navy; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("a project is renamed with its scenes", {"Navy/Night watch", "Navy/Dawn patrol"} <= set(files_in(home)) and not in_films(home, "Military"))
    with tempfile.TemporaryDirectory() as home:
        lab(f"{menu}; {click(spot(shown, 'scenes:menu:delete-project'))}; wait; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("a project goes, its scenes stay", {"Night watch", "Dawn patrol"} <= set(files_in(home)) and not in_films(home, "Military")
              and in_films(home, "Previews/Night watch.preview"))
    queued = lab(f"{menu}; {click(spot(shown, 'scenes:menu:queue-project'))}; wait", state="scenes-5", size=SCENES)
    check("its scenes go to the render queue", queued.get("queued") == 2)
    with tempfile.TemporaryDirectory() as home:
        made = lab(f"{click(spot(start, 'scenes:new-project'))}; wait; wait; type Night shoots; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("a new project is made and shown", in_films(home, "Night shoots") and scenes(made).get("project") == "Night shoots")
        taken = lab(f"{click(spot(start, 'scenes:new-project'))}; wait; wait; type previews; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("not one in a name the editor needs", scenes(taken).get("asks") == 3
              and "previews" not in [name.lower() for name in scenes(taken).get("projects", [])])


def test_exporting_and_importing_scenes() -> None:
    start = lab("wait", state="scenes-5", size=SCENES)
    menu = f"move {spot(start, 'scenes:project:Military')}; rdown; rup; wait; wait"
    shown = lab(menu, state="scenes-5", size=SCENES)
    check("a project has Export in its menu", "scenes:menu:export-project" in shown.get("boxes", {}))
    every = lab(f"move {spot(start, 'scenes:all')}; rdown; rup; wait; wait", state="scenes-5", size=SCENES)
    check("the row of all scenes has not", "scenes:menu:export-project" not in every.get("boxes", {}))
    empty = f"move {spot(start, 'scenes:project:Music video')}; rdown; rup; wait; wait"
    rest = "; wait" * 8
    for state in ("scenes-5", "scenes-5-late"):   # done at once, and three frames later, as the thread in the game does it
        with tempfile.TemporaryDirectory() as home:
            pack = os.path.join(home, "Military.g6scenes")
            begin = "wait; wait; wait; wait; "
            export = f"{begin}{menu}; {click(spot(shown, 'scenes:menu:export-project'))}{rest}"
            out = lab(export, state=state, size=SCENES, home=home, pick=pack)
            check(f"{state}: a project goes into one file", os.path.exists(pack) and scenes(out).get("said") == "Military is exported, with 2 scenes.")
            with zipfile.ZipFile(pack) as packed:
                names = set(packed.namelist())
                check(f"{state}: which any zip program reads", packed.testzip() is None and
                      {"scenes.json", "scenes/Night watch.gta6film", "scenes/Dawn patrol.gta6film", "scenes/Previews/Night watch.preview"} == names)
            into = f"{begin}{click(spot(start, 'scenes:import'))}{rest}"
            back = lab(into, state=state, size=SCENES, home=home, pick=pack)
            check(f"{state}: Import makes a second project of it and shows it", {"Military 2/Night watch", "Military 2/Dawn patrol", "Military/Night watch"} <= set(files_in(home))
                  and scenes(back).get("project") == "Military 2" and scenes(back).get("said") == "Military 2 is imported, with 2 scenes.")
            check(f"{state}: nothing else is left in Films", not [name for name in os.listdir(os.path.join(home, "Films")) if name.startswith(".")])
    with tempfile.TemporaryDirectory() as home:
        pack = os.path.join(home, "none.g6scenes")
        lab(f"{empty}; {click(spot(shown, 'scenes:menu:export-project'))}{rest}", state="scenes-5", size=SCENES, home=home, pick=pack)
        check("one without scenes is not exported", not os.path.exists(pack))
        none = lab(f"{click(spot(start, 'scenes:import'))}{rest}", state="scenes-5", size=SCENES, home=home)
        check("no file chosen, nothing done", scenes(none).get("open") is True and scenes(none).get("said") == "" and len(files_in(home)) == 5)
        with open(pack, "wb") as bad:
            bad.write(b"PK no zip at all" * 40)
        refused = lab(f"{click(spot(start, 'scenes:import'))}{rest}", state="scenes-5", size=SCENES, home=home, pick=pack)
        check("a file that is none is refused in words", scenes(refused).get("said") == "none.g6scenes was not imported: it is not a file of scenes." and len(files_in(home)) == 5)
    with tempfile.TemporaryDirectory() as home:
        # One scene with its LUT, into the project that is looked at.
        pack = os.path.join(home, "one.g6scenes")
        row = f"move {spot(start, 'scene:Miami street/Night watch')}; rdown; rup; wait; wait"
        opened = lab(row, state="scenes-5", size=SCENES)
        out = lab(f"{row}; {click(spot(opened, 'scenes:menu:export'))}{rest}", state="scenes-5", size=SCENES, home=home, pick=pack)
        check("a scene goes alone", scenes(out).get("said") == "Night watch is exported.")
        military = click(spot(start, "scenes:project:Military"))
        back = lab(f"{military}; wait; {click(spot(start, 'scenes:import'))}{rest}", state="scenes-5", size=SCENES, home=home, pick=pack)
        check("beside one of its name it gets a number", "Military/Night watch 2" in files_in(home) and in_films(home, "Military/LUTs/Dusk.cube")
              and scenes(back).get("said") == "Night watch 2 is imported." and scenes(back).get("chosen") == ["Military/Night watch 2"])


def test_saving_into_a_project() -> None:
    state, size = "scenes-5-save", SCENES
    start = lab("wait", state=state, size=size)
    with tempfile.TemporaryDirectory() as home:
        lab("wait; type Second take; enter; enter up; wait", state=state, size=size, home=home)
        check("Save as is set to the open film's project", "Military/Second take" in files_in(home) and "Military/Night watch" in files_in(home))
    listed = lab(f"{click(spot(start, 'save-project'))}; wait; wait", state=state, size=size)
    check("the projects are to choose from", all(f"save-project:{i}" in listed.get("boxes", {}) for i in range(6)))
    with tempfile.TemporaryDirectory() as home:
        lab(f"{click(spot(start, 'save-project'))}; wait; wait; {click(spot(listed, 'save-project:0'))}; wait; {click(spot(start, 'save-as:save'))}; wait",
            state=state, size=size, home=home)
        check("without one it is saved beside the others", "Night watch" in files_in(home) and "Military/Night watch" in files_in(home))
        taken = lab(f"{click(spot(start, 'save-project'))}; wait; wait; {click(spot(listed, 'save-project:0'))}; wait; {click(spot(start, 'save-as:save'))}; wait",
                    state=state, size=size, home=home)
        check("one that is there is not written over at the first press", taken.get("film_path", "").endswith("Military\\Night watch.gta6film"))
    last = f"save-project:{len(scenes(listed).get('projects', [])) + 1}"
    with tempfile.TemporaryDirectory() as home:
        new = f"{click(spot(start, 'save-project'))}; wait; wait; {click(spot(listed, last))}; wait; wait"
        asked = lab(new, state=state, size=size, home=home)
        check("a new project is named there", "save-new-project" in asked.get("boxes", {}) and asked.get("typing") is True)
        saved = lab(f"{new}; type Night shoots; enter; enter up; wait", state=state, size=size, home=home)
        check("and made with the film in it", "Night shoots/Night watch" in files_in(home) and saved.get("film_path", "").endswith("Night shoots\\Night watch.gta6film"))


def title_in(home: str, film: str) -> str:
    """What the film in that file is called."""
    try:
        with open(os.path.join(home, "Films", *(film + ".gta6film").split("/")), encoding="utf-8") as file:
            return json.load(file).get("title", "")
    except OSError:
        return "no file"


def test_saving_after_explorer() -> None:
    start = lab("wait", state="scenes-5", size=SCENES)
    opened = f"{click(spot(start, 'scene:Military/Night watch'))}; enter; enter up; wait; run key; wait"
    save = "; run save-film; wait; wait"
    with tempfile.TemporaryDirectory() as home:
        moved = lab(f"{opened}; rename Military/Night watch.gta6film > Before.gta6film{save}", state="scenes-5", size=SCENES, home=home)
        check("a film whose file was moved away is saved where it was", moved.get("film_changed") is False
              and {"Military/Night watch", "Before"} <= set(files_in(home)))
    with tempfile.TemporaryDirectory() as home:
        gone = f"{opened}; rename Military > Army{save}"
        asked = lab(gone, state="scenes-5", size=SCENES, home=home)
        check("when its folder is gone Save asks where to", "save-as:save" in asked.get("boxes", {}) and asked.get("film_changed") is True
              and not in_films(home, "Military"))
    with tempfile.TemporaryDirectory() as home:
        saved = lab(f"{gone}; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("and saves it there", saved.get("film_changed") is False and {"Army/Night watch", "Night watch"} <= set(files_in(home))
              and saved.get("film_path", "").endswith("Films\\Night watch.gta6film"))
    # Another film has the file's name now: it is written over only when the person says so.
    swapped = (f"{opened}; rename Military/Night watch.gta6film > Before.gta6film; rename Test drive.gta6film > Military/Night watch.gta6film"
               f"{save}")
    with tempfile.TemporaryDirectory() as home:
        asked = lab(swapped, state="scenes-5", size=SCENES, home=home)
        check("another film in its place is not written over", title_in(home, "Military/Night watch") == "Test drive"
              and "save-as:save" in asked.get("boxes", {}) and asked.get("film_changed") is True)
    with tempfile.TemporaryDirectory() as home:
        lab(f"{swapped}; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("nor at the first press", title_in(home, "Military/Night watch") == "Test drive")
    with tempfile.TemporaryDirectory() as home:
        over = lab(f"{swapped}; enter; enter up; wait; enter; enter up; wait", state="scenes-5", size=SCENES, home=home)
        check("but at the second", title_in(home, "Military/Night watch") == "Night watch" and over.get("film_changed") is False)
    with tempfile.TemporaryDirectory() as home:
        twice = lab(f"{opened}{save}; run undo; wait{save}", state="scenes-5", size=SCENES, home=home)
        check("its own file is saved again and again without a question", twice.get("film_changed") is False
              and "save-as:save" not in twice.get("boxes", {}))
        renamed = lab(f"wait; {press('f2')}; wait; type Test ride; enter; enter up; wait; enter; enter up; wait; run key; wait{save}",
                      state="scenes-5", size=SCENES, home=home)
        check("also after the editor gave it another name", "Test ride" in files_in(home) and "save-as:save" not in renamed.get("boxes", {})
              and renamed.get("film_changed") is False and renamed.get("film_path", "").endswith("Test ride.gta6film"))


def test_the_range_of_a_phone_take() -> None:
    # The window offers the take of a phone take's camera; with another camera the film's own range counts again.
    start = lab("wait; wait", state="phone-take")
    rows = sorted((int(name.split(":")[1]), name) for name in (start.get("boxes") or {}) if name.startswith("outliner-camera:"))
    take, other = (click(middle_of(named(start, row[1]))) for row in (rows[-1], rows[0]))
    opened = f"wait; {take}; wait; wait; run export-video; wait; wait"
    asked = lambda script: lab(f"{script}; run queue-add; wait", state="phone-take").get("queued_range")
    check("the open window of a phone take exports the take", asked(opened) == 0)
    check("another camera chosen has the range of the film", asked(f"{opened}; run export-video; wait; {other}; wait; wait") == 1)
    check("so has one chosen while the window is open", asked(f"{opened}; {other}; wait; wait") == 1)
    check("and the take chosen again there exports the take", asked(f"{opened}; {other}; wait; wait; {take}; wait; wait") == 0)


def test_the_queues_list_of_scenes() -> None:
    start = lab("wait", state="scenes-5-queue", size=SCENES)
    add = f"{click(spot(start, 'queue:add-saved'))}; wait; wait"
    listed = lab(add, state="scenes-5-queue", size=SCENES)
    rows = [name[len("queue:pick:"):] for name in listed.get("boxes", {}) if name.startswith("queue:pick:")]
    check("the queue's list has the projects' scenes", len(rows) == 5 and "Military/Dawn patrol" in rows)
    both = f"{click(spot(listed, 'queue:pick:Military/Dawn patrol'))}; {click(spot(listed, 'queue:pick:Miami street/Night watch'))}; wait"
    picked = lab(f"{add}; {both}", state="scenes-5-queue", size=SCENES)
    check("those picked are added", lab(f"{add}; {both}; {click(spot(picked, 'queue:add'))}; wait", state="scenes-5-queue", size=SCENES).get("queued") == 2)
    lens = lab(f"{add}; {both}; {click(spot(picked, 'queue:add'))}; wait", state="scenes-5-phone-queue", size=SCENES)
    check("the open film's camera does not take the real lens from them", lens.get("queued") == 2 and lens.get("queued_lens") == 64)


def test_many_scenes_and_a_small_window() -> None:
    for size, scale in ((SCENES, "1"), ("1920x1080", "1"), ("900x600", "1"), ("1920x1080", "2")):
        width, height = (float(v) for v in size.split("x"))
        whole = (0, 0, width, height)
        start = lab("wait", state="scenes-150", size=size, scale=scale)
        boxes = start.get("boxes", {})
        rows = [name for name in boxes if name.startswith("scene:")]
        check(f"{size} at {scale}: 150 scenes, and only those in sight are drawn", len(scenes(start).get("shown", [])) == 150 and 2 < len(rows) < 20)
        check(f"{size} at {scale}: the window is whole", all(within(named(start, name), whole) for name in
                                                          ("scenes:search", "scenes:by-saved", "scenes:projects", "scenes:list", "scenes:open", "scenes:new-project", "scenes:import")))
        check(f"{size} at {scale}: Import is left of Open", named(start, "scenes:import")[2] < named(start, "scenes:open")[0])
        search, order = named(start, "scenes:search"), named(start, "scenes:by-saved")
        check(f"{size} at {scale}: nothing lies on another", order[2] < search[0] and
              named(start, "scenes:projects")[2] <= named(start, "scenes:list")[0] and named(start, "scenes:list")[3] < named(start, "scenes:open")[1])
        end = lab(f"{press('end')}; wait; wait", state="scenes-150", size=size, scale=scale)
        last = scenes(end).get("shown", [""])[-1]
        check(f"{size} at {scale}: End goes to the last of them", scenes(end).get("chosen") == [last]
              and within(named(end, f"scene:{last}"), named(end, "scenes:list"), 2))
    wheel = lab(f"move {spot(start, 'scenes:list')}; wheel -3; wait; wait; wait; wait; wait; wait", state="scenes-150", size=size, scale=scale)
    check("the wheel scrolls", "scene:Test drive" in start.get("boxes", {}) and "scene:Test drive" not in wheel.get("boxes", {}))


def test_the_marks_in_a_late_picture() -> None:
    # The picture is three frames older than the film: each mark is where its thing is in the picture, not where it is now.
    def late(script: str, state: str = "marks-late") -> dict:
        return lab(script, state).get("late", {})

    def most(kept: dict, name: str, what: str, first: int = 0, last: int | None = None) -> float:
        values = kept.get(name, {}).get(what, [])[first:last]
        return max(values) if values and min(values) >= 0 else 99.0

    everybody = ["M1 Abrams", "Parked", "Walker", "Driver", "Rider", "Stander", "Table"]
    going = ["M1 Abrams", "Walker", "Driver", "Rider"]
    waits, told = "; wait" * 7, "wait; wait; wait; "   # told: the picture is of a frame the editor knows of
    for name, script, state in [
            ("while the film plays", told + "run play" + waits * 2, "marks-late"),
            ("when it is paused and goes on", told + "run play" + waits + "; run play" + waits + "; run play" + waits, "marks-late"),
            ("at a jump on the timeline", told + "run play" + waits + "; seek 480" + waits + "; seek 90" + waits, "marks-late"),
            ("in slow motion", told + "run play" + waits * 2, "marks-late-slow"),
            ("with nothing of the film told yet", "wait", "marks-late")]:
        kept = late(script, state)
        for one in everybody:
            check(f"{name} {one}'s mark is where the picture has it", most(kept, one, "off") < 0.02)
            check(f"{name} {one}'s mark is turned as it is there", most(kept, one, "turned") < 0.02)
        if "play" in script:
            for one in going:
                check(f"{name} {one} has gone on since the picture", most(kept, one, "went") > 0.1)

    # What the pointer has is under it at once, lies there when it is let go of, and an undo takes the mark back with the thing.
    start = lab("wait; wait", "marks-late").get("boxes", {})

    def last_of(kind: str) -> tuple[float, float]:
        """The middle of the vehicle or prop put there last."""
        numbers = [int(key[len(kind):]) for key in start if key.startswith(kind) and key[len(kind):].isdigit()]
        check(f"there is a {kind[:-1]} in the picture", bool(numbers))
        x, y, w, h = start[f"{kind}{max(numbers)}"] if numbers else (0, 0, 0, 0)
        return x + w / 2, y + h / 2

    table = last_of("prop:")
    for one, (px, py) in {"Table": table, "Parked": last_of("vehicle:"), "Stander": (720, 420)}.items():
        drag = f"wait; wait; move {px:.0f},{py:.0f}; wait; down; move {px + 30:.0f},{py:.0f}; move {px + 60:.0f},{py + 4:.0f}; move {px + 90:.0f},{py + 8:.0f}; up"
        kept = late(drag + waits + "; run undo" + waits)
        after = 1 + 7 + 3   # the frames from the undo on: its own, the waits' and the three at the end
        check(f"{one} was dragged and put back", most(kept, one, "went", -after) > 0.3)
        check(f"{one}'s mark is with the pointer that drags it, and stays where it is let go", most(kept, one, "hand", 0, -after) < 0.02)
        check(f"and goes back with {one} in the picture", most(kept, one, "off", -after) < 0.02)
    # One just added has nothing in the picture yet: where the film has it.
    for what, script in [("a copy", f"wait; wait; move {table[0]:.0f},{table[1]:.0f}; wait; down; up; run duplicate-prop" + waits),
                         ("a vehicle carried by the pointer", "wait; run place-vehicle; move 500,480; move 560,470; move 620,480; move 660,490")]:
        kept = late(script)
        added = [name for name in kept if name not in everybody]
        check(f"{what} is added", len(added) == 1)
        for one in added:
            check(f"{what} is marked where it is put", most(kept, one, "hand") < 0.02)


def main() -> int:
    if not os.path.exists(LAB):
        print("SKIP editor_pointer_tests: the UI lab is not built (gta6 build, or scripts/build.ps1 -Target ui)")
        return 0
    if stale():
        print("SKIP editor_pointer_tests: the UI lab is older than its sources (scripts/build.ps1 -Target ui)")
        return 0
    tests = [test_the_key_list, test_the_timeline, test_the_ease, test_the_editor_size, test_path_overlay_settings, test_pause,
             test_placing_a_new_actor, test_the_long_cast_list, test_starred_people_come_first, test_the_pickers_have_filters, test_freeze_holds_the_film, test_the_tabs_wear_the_colour_of_the_last_picked, test_going_to_a_place, test_giving_a_new_actor_up, test_the_catalogs_eye,
             test_selecting_while_the_game_is_busy, test_the_catalogs_cards, test_removing_the_levels_soldiers, test_the_outfit_choice, test_a_game_without_cues,
             test_the_animation_browser, test_a_performances_timing, test_removing_an_actor_by_its_action,
             test_the_walk_tool, test_gait_keys, test_gait_keys_on_the_timeline, test_track_visibility, test_shared_actor_dropdown,
             test_recording_an_actors_take, test_a_citys_walks, test_a_citys_lights, test_the_photo_modes_rows, test_a_light_flown, test_lights_with_a_shape, test_a_citys_look, test_the_time_of_day, test_a_films_lut, test_a_luts_copy_beside_the_film, test_focus_pin, test_the_aperture_slider, test_the_diagnostic, test_the_focus_view, test_a_citys_recording, test_records_question,
             test_keeping_or_discarding_a_take, test_picking_the_player_view_looks_through_it, test_a_notice_of_the_games, test_a_key_diamond_before_a_looks_name, test_the_speed_ramp_row_is_gone, test_folding_perform, test_the_panels_edges,
             test_a_camera_that_works_with_an_actor, test_an_actors_menu, test_duplicating_an_actor,
             test_copying_performances, test_copying_an_actor, test_moving_an_actor_in_time, test_recasting_an_actor, test_an_actors_weapon, test_a_city_actors_weapon, test_a_city_actor_in_a_seat, test_two_actors_together, test_poses,
             test_favourite_and_recent_clips, test_props, test_overlays, test_vehicles_and_walks, test_turning_a_vehicle,
             test_dragging_a_vehicle, test_the_vehicle_pickers_list, test_the_citys_vehicles, test_vehicles_give_way, test_drawing_a_drive,
             test_drawing_a_flight, test_a_vehicle_on_its_drive, test_a_vehicles_explosions, test_drive_lanes, test_a_drive_running_into_something,
             test_the_drive_tool_gives_way, test_workspace_handles, test_the_graph, test_the_timeline_nearer, test_scenes_that_fit_around_an_actor,
             test_an_actor_through_its_seat, test_leaning_on_a_car_under_gestures,
             test_customising_a_vehicle, test_posing_an_actor_by_hand, test_what_goes_underneath, test_dressing_a_c_actor, test_the_card_of_a_still,
             test_only_the_picture, test_the_layers_of_a_still, test_the_layers_of_a_video, test_the_range_of_a_video, test_overlays_as_layers, test_a_still_through_the_real_lens, test_windows_over_the_picture_alone, test_a_still_by_its_key, test_the_shortcuts_sheet,
             test_the_saved_scenes, test_moving_saved_scenes, test_renaming_and_deleting_saved_scenes, test_exporting_and_importing_scenes, test_saving_into_a_project, test_saving_after_explorer,
             test_the_queues_list_of_scenes, test_the_range_of_a_phone_take, test_many_scenes_and_a_small_window, test_the_marks_in_a_late_picture]
    # The longest go first (drawing a drive runs the lab 24 times, the walk tool 21, the key list and the
    # timeline 13).
    first = [test_drawing_a_drive, test_the_walk_tool, test_gait_keys, test_drive_lanes, test_the_key_list, test_the_timeline]
    order = first + [test for test in tests if test not in first]

    def run(test) -> list[str]:
        # A test that raises is a failure: what it said before, and how it fell, are printed at its turn.
        global failures
        _test.lines = []
        try:
            test()
        except Exception:
            with _counting:
                failures += 1
            _test.lines.append(f"FAIL {test.__name__} raised\n{traceback.format_exc().rstrip()}")
        return _test.lines

    try:
        workers = max(1, int(os.environ.get("GTA6_TEST_JOBS", "3")))
    except ValueError:
        workers = 3
    with ThreadPoolExecutor(max_workers=workers) as pool:
        running = {test: pool.submit(run, test) for test in order}
        for test in tests:
            for line in running[test].result():
                print(line)
    print(f"{'PASS' if failures == 0 else 'FAIL'} editor_pointer_tests ({checks} checks, {failures} failed)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

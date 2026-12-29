"""The window of the ready-made camera moves and the page of the flight's settings, tried in the UI lab.

As tests/editor_pointer_tests.py, whose lab and checks it uses: each check does with the pointer what a person does and
reads what became of the film and of the settings.

    py -3.12 tests/camera_editor_tests.py
"""

from __future__ import annotations

import os
import sys
import traceback
from concurrent.futures import ThreadPoolExecutor

import editor_pointer_tests as editor
from editor_pointer_tests import along, check, lab, middle_of, named

SIZE = "1280x720"
SCALE = "0.9"
ADDED = "Add camera move"


def run(script: str, state: str) -> dict:
    return lab(script, state=state, size=SIZE, scale=SCALE)


def click(rect: tuple, t: float = 0.5) -> str:
    return f"move {along(rect, t)}; down; up; wait; wait"


def path(result: dict, name: str) -> list:
    """The keys of a camera: frame, position, yaw, pitch, roll, lens."""
    for camera in result.get("paths", []):
        if camera["name"] == name:
            return camera["keys"]
    return []


def names(result: dict) -> list:
    return [camera["name"] for camera in result.get("paths", [])]


def test_a_move() -> None:
    start = [150, 6.0, 1.6, -6.0, 0.0, -0.05, 0.0, 55.0]
    opened = run("wait; wait", "camera-move")
    push = path(opened, "Push in")
    check("the window opens with the move in the film", opened.get("move_open") is True and len(push) == 2 and
          opened.get("undo") == ADDED)
    check("which starts on the framed view", push and push[0] == start and opened.get("playhead") == 150 and
          opened.get("looking_through") is True)
    check("and goes towards the actor in the picture", push and push[1][3] < -7.9 and push[1][2] < 1.6)
    before = [name for name in names(opened) if name != "Push in"]

    apply, cancel = middle_of(named(opened, "move-apply")), middle_of(named(opened, "move-cancel"))
    applied = run(f"wait; wait; move {apply}; down; up; wait; wait", "camera-move")
    check("Apply keeps it", applied.get("move_open") is False and path(applied, "Push in") == push and
          applied.get("undo") == ADDED and applied.get("playhead") == 150)
    undone = run(f"wait; wait; move {apply}; down; up; wait; wait; run undo; wait", "camera-move")
    check("as one step to undo", names(undone) == before and undone.get("undo") != ADDED and undone.get("redo") == ADDED)

    for how, script in (("Cancel", f"move {cancel}; down; up"), ("Esc", "esc; esc up")):
        given_up = run(f"wait; wait; {script}; wait; wait", "camera-move")
        check(f"{how} takes it out again", given_up.get("move_open") is False and names(given_up) == before and
              given_up.get("undo") == undone.get("undo") and given_up.get("can_redo") is False)
        check(f"and puts the view back ({how})", given_up.get("jumped") == "6.000,1.600,-6.000" and
              given_up.get("looking_through") is False and given_up.get("playhead") == 150)

    gone = run("wait; wait; run undo; wait; wait", "camera-move")
    check("an undo closes the window and puts the view back", gone.get("move_open") is False and names(gone) == before and
          gone.get("jumped") == "6.000,1.600,-6.000")
    looked = run("wait; wait; run undo; wait; run move-push; wait; wait; esc; esc up; wait; wait", "camera-move")
    check("one that is given up after it keeps the redo", gone.get("can_redo") is True and names(looked) == before and
          looked.get("can_redo") is True and looked.get("redo") == ADDED)
    edited = run("wait; wait; run add-camera; wait; wait", "camera-move")
    check("another change of the film leaves the move there", edited.get("move_open") is False and
          path(edited, "Push in") == push)


def test_its_settings() -> None:
    opened = run("wait; wait", "camera-move")
    first = path(opened, "Push in")[0]
    out = run(f"wait; wait; {click(named(opened, 'move-way'), 0.75)}", "camera-move")
    pulled = path(out, "Pull out")
    check("Out pulls back", len(pulled) == 2 and pulled[0] == first and pulled[1][3] > -4.1 and "Push in" not in names(out))
    check("and the picture is the move's end", out.get("playhead") == pulled[1][0] == 330)

    amount = middle_of(named(opened, "move-amount"))
    x, y = (float(part) for part in amount.split(","))
    drag = f"move {amount}; down; move {x + 40:.0f},{y:.0f}; wait; move {x + 90:.0f},{y:.0f}; wait; up; wait; wait"
    farther = run(f"wait; wait; {drag}", "camera-move")
    dragged = path(farther, "Push in")
    check("the amount is dragged", len(dragged) == 2 and dragged[0] == first and dragged[1][3] < -8.2)
    once = run(f"wait; wait; {drag}; {click(named(opened, 'move-apply'))}; run undo; wait", "camera-move")
    check("and is part of the one step", "Push in" not in names(once) and once.get("undo") != ADDED)
    typed = run(f"wait; wait; move {amount}; down; up; down; up; wait; ctrl on; key a; key a up; ctrl off; type 4; enter; "
                "enter up; wait; wait", "camera-move")
    check("or typed", path(typed, "Push in") and abs(path(typed, "Push in")[1][3] + 9.99) < 0.05)

    steady = run(f"wait; wait; {click(named(opened, 'move-ease'), 0.9)}; {click(named(opened, 'move-apply'))}", "camera-move")
    check("Steady has no ease", steady.get("eases") == ["linear", "linear"])

    onto = run(f"wait; wait; {click(named(opened, 'move-target'), 0.75)}", "camera-move")
    kept = path(opened, "Camera 1")
    keyed = path(onto, "Camera 1")
    check("the keys go onto the camera in use", "Push in" not in names(onto) and onto.get("undo") == ADDED and
          [key[0] for key in keyed] == [0, 150, 330, 540] and keyed[0] == kept[0] and keyed[3] == kept[3] and keyed[1] == first)
    back = run(f"wait; wait; {click(named(opened, 'move-target'), 0.75)}; {click(named(opened, 'move-cancel'))}", "camera-move")
    check("which has its own again after Cancel", path(back, "Camera 1") == kept and back.get("undo") != ADDED)

    playing = run(f"wait; wait; {click(named(opened, 'move-play'))}; wait", "camera-move")
    check("Play plays it", playing.get("playing") is True and 150 <= playing.get("playhead", 0) < 330 and
          playing.get("move_open") is True)


def test_the_other_moves() -> None:
    orbit = path(run("wait; wait", "camera-move-orbit"), "Orbit left")
    check("an orbit starts on the framed view", len(orbit) > 6 and orbit[0] == [150, 6.0, 1.6, -6.0, 0.0, -0.05, 0.0, 55.0])
    distances = {round(((key[1] - 6.0) ** 2 + (key[3] + 12.0) ** 2) ** 0.5, 2) for key in orbit}
    check("and keeps its distance", distances == {6.0} and abs(orbit[-1][1]) < 0.01)
    alone = run("wait; wait", "camera-move-alone")
    check("without anybody it goes around a point ahead", len(path(alone, "Orbit left")) > 6 and
          named(alone, "move-ahead")[2] > 0 and named(alone, "move-framed")[2] == 0)
    zoom = path(run("wait; wait", "camera-move-dolly-zoom"), "Dolly zoom in")
    check("a dolly zoom widens the lens on its way in", zoom and zoom[-1][3] < -7.9 and zoom[-1][7] > 70)
    follow = run("wait; wait", "camera-move-follow")
    check("about one who walks there is Follow", named(follow, "move-follow")[2] > 0 and named(follow, "move-framed")[2] > 0 and
          len(path(follow, "Slide left")) > 8)
    still = run(f"wait; wait; {click(named(follow, 'move-follow'))}", "camera-move-follow")
    check("switched off the camera stays by itself", path(still, "Slide left") and abs(path(still, "Slide left")[-1][1] - 4.0) < 0.01)

    for action, name, way in (("dolly-in", "Dolly in", -2.0), ("dolly-out", "Dolly out", 2.0)):
        quick = run(f"wait; run {action}; wait; wait", "camera")
        keys = path(quick, name)
        check(f"{name} makes its camera at once", len(keys) == 2 and quick.get("move_open") is False and
              quick.get("undo") == ADDED and keys[1][0] - keys[0][0] == 120)
        gone = sum((keys[1][i] - keys[0][i]) ** 2 for i in (1, 2, 3)) ** 0.5 if keys else 0
        check(f"two metres along the lens ({name})", abs(gone - abs(way)) < 0.001)
    late = run("wait; run to-end; wait; run move-push; wait; wait", "camera")
    check("at the end of the film there is no room for one", late.get("move_open") is False and
          "no room" in late.get("said", "") and names(late) == names(run("wait", "camera")))


def test_with_something_in_hand() -> None:
    # A prop on the pointer is put down when the window opens, or its next step would close the window again.
    carry = f"wait; type streetlight 02b; wait; wait; enter; enter up; wait; move {editor.GROUND_A}; wait; wait"
    carried = lab(carry, state="prop-picker")
    opened = lab(f"{carry}; run move-push; wait; wait; move {editor.GROUND_B}; wait; wait", state="prop-picker")
    check("the window opens over a prop in the hand", carried.get("placing_prop", 0) > 0 and opened.get("move_open") is True and
          opened.get("placing_prop") == 0 and opened.get("undo") == ADDED)
    check("which stands where it was held", opened.get("props") == carried.get("props") and len(opened.get("props")) == 1)
    out = lab(f"{carry}; run move-push; wait; wait; esc; esc up; wait; wait", state="prop-picker")
    check("Esc takes the move out and leaves the prop", out.get("move_open") is False and out.get("undo") == "Add prop" and
          out.get("props") == carried.get("props") and names(out) == names(carried))
    # And when a still is taken: its pictures are all of one scene.
    still = lab(f"{carry}; run take-still; wait; wait; move {editor.GROUND_B}; wait; wait", state="prop-picker")
    check("a still puts down what is in the hand", still.get("still_asked") is not None and still.get("placing_prop") == 0 and
          still.get("props") == carried.get("props"))
    # A C Actor put down by hand goes into the store, and the camera to it: the still is of the view as it was.
    carry = f"wait; esc; esc up; wait; run add-actor; wait; wait; enter; enter up; {editor.ARRIVE}; move {editor.GROUND_A}; wait; wait"
    carried = lab(carry, state="actor-wardrobe")
    still = lab(f"{carry}; run take-still; wait; wait; move {editor.GROUND_B}; wait; wait", state="actor-wardrobe")
    check("a C Actor too, without the store", carried.get("placing") is True and still.get("still_asked") is not None and
          still.get("placing") is False and still.get("wardrobe_open") is False and
          still.get("frame_view") == carried.get("frame_view") and still.get("actors") == carried.get("actors"))
    # A prop dragged while the window is open is a change of the film as any other: a step of its own, over the move.
    start = lab("wait; wait", state="props")
    table = middle_of(named(start, f"prop:{start['props'][0]['id']}"))
    x, y = (float(part) for part in table.split(","))
    drag = f"wait; run move-push; wait; wait; run to-start; wait; wait; move {table}; wait; down; wait; move {x + 120:.0f},{y + 10:.0f}; wait; up; wait; wait"
    dragged = lab(drag, state="props")
    check("a prop dragged under it leaves the move in the film", dragged.get("move_open") is False and
          dragged.get("undo") == "Move prop" and "Push in" in names(dragged) and dragged.get("props") != start.get("props"))
    undone = lab(f"{drag}; run undo; wait; wait", state="props")
    check("and is one step to undo", undone.get("props") == start.get("props") and undone.get("undo") == ADDED)
    # A light in the middle of its drag when the window opens: what is dragged after it is a step of its own too.
    start = lab("wait; wait", state="lights-spot")
    x, y = (float(part) for part in middle_of(named(start, "light-marker:5")).split(","))
    drag = (f"wait; move {x:.0f},{y:.0f}; wait; down; wait; move {x + 60:.0f},{y + 5:.0f}; wait; run move-push; wait; wait; "
            f"move {x + 120:.0f},{y + 5:.0f}; wait; up; wait; wait")
    dragged = lab(drag, state="lights-spot")
    check("a light dragged on under it leaves the move in the film", dragged.get("move_open") is False and
          dragged.get("undo") == "Move light" and "Push in" in names(dragged))
    undone = lab(f"{drag}; run undo; wait; run undo; wait; run undo; wait", state="lights-spot")
    check("and three undos take all of it back", undone.get("lights") == start.get("lights") and names(undone) == names(start) and
          undone.get("undo") == start.get("undo"))


def test_the_picked_keys_field_of_view() -> None:
    # The film of the "camera" state: Camera 1 with keys at 0, 150, 330 and 540 of 55, 50, 42 and 38 degrees.
    def lenses(result: dict) -> list:
        return [key[7] for key in path(result, "Camera 1")]

    def rest(result: dict) -> list:
        return [key[:7] for key in path(result, "Camera 1")]

    start = lab("wait; wait")
    slider = named(start, "camera:fov")
    check("the Camera page has the field of view", slider[2] > slider[0] and lenses(start) == [55, 50, 42, 38])
    drag = f"move {along(slider, 0.2)}; down; move {along(slider, 0.4)}; wait; move {along(slider, 0.6)}; wait; up; wait; wait"

    free = lab(f"wait; {drag}")
    check("with no key picked it is the flown camera's", path(free, "Camera 1") == path(start, "Camera 1") and
          free.get("undo") == start.get("undo"))
    keyed = lab(f"wait; {drag}; run key; wait")
    check("which a key then takes", len(lenses(keyed)) == 5 and 76 < lenses(keyed)[2] < 84)

    one = lab(f"wait; move {editor.row(2)}; down; up; wait; {drag}")
    check("a picked key takes it", one.get("picked") == [330] and 76 < (lenses(one) + [0] * 4)[2] < 84)
    check("and no other key does", [lenses(one)[i] for i in (0, 1, 3)] == [55, 50, 38])
    check("nor anything else of it", rest(one) == rest(start) and one.get("eases") == start.get("eases"))
    check("as a change of the key", one.get("undo") == "Change key")
    undone = lab(f"wait; move {editor.row(2)}; down; up; wait; {drag}; run undo; wait")
    check("the whole drag is one step to undo", path(undone, "Camera 1") == path(start, "Camera 1") and
          undone.get("undo") == start.get("undo"))

    more = lab(f"wait; move {editor.row(1)}; down; up; ctrl on; move {editor.row(3)}; down; up; ctrl off; wait; {drag}")
    both = lenses(more)
    check("all of the picked keys take it", more.get("picked") == [150, 540] and both[1] == both[3] and 76 < both[1] < 84 and
          both[0] == 55 and both[2] == 42)
    let_go = lab(f"wait; move {editor.at(330)}; down; up; move {editor.at(400)}; down; up; wait; {drag}")
    check("keys let go of keep theirs", let_go.get("picked") == [] and lenses(let_go) == lenses(start))


def test_the_picked_keys_roll_and_reset() -> None:
    # The keys as in the test above, all of them level. "flown": the free camera's field of view and roll.
    def values(result: dict, column: int) -> list:
        return [key[column] for key in path(result, "Camera 1")]

    def lenses(result: dict) -> list:
        return values(result, 7)

    def rolls(result: dict) -> list:
        return values(result, 6)

    def flown(result: dict) -> list:
        return result.get("flown") or [0, 0]

    def pick(index: int) -> str:
        return f"move {editor.row(index)}; down; up; wait"

    def drag(slider: tuple) -> str:
        return f"move {along(slider, 0.2)}; down; move {along(slider, 0.4)}; wait; move {along(slider, 0.6)}; wait; up; wait; wait"

    start = lab("wait; wait")
    lens, tilt = drag(named(start, "camera:fov")), drag(named(start, "camera:roll"))
    reset = f"move {middle_of(named(start, 'section-reset:Lens'))}; down; up; wait; wait"
    level = [0, 0, 0, 0]
    check("the Lens section is found", named(start, "camera:roll")[2] > 0 and named(start, "section-reset:Lens")[2] > 0 and rolls(start) == level)

    # The roll goes by the same rule as the field of view.
    free = lab(f"wait; {tilt}")
    check("with no key picked the roll is the flown camera's", path(free, "Camera 1") == path(start, "Camera 1") and
          free.get("undo") == start.get("undo") and 30 < flown(free)[1] < 42)
    one = lab(f"wait; {pick(2)}; {tilt}")
    check("a picked key takes the roll", 0.52 < (rolls(one) + level)[2] < 0.74 and 30 < flown(one)[1] < 42)
    check("and no other key does", [rolls(one)[i] for i in (0, 1, 3)] == [0, 0, 0])
    check("nor anything else of it", [key[:6] + key[7:] for key in path(one, "Camera 1")] ==
          [key[:6] + key[7:] for key in path(start, "Camera 1")] and one.get("eases") == start.get("eases"))
    undone = lab(f"wait; {pick(2)}; {tilt}; run undo; wait")
    check("the drag is one step to undo", one.get("undo") == "Change key" and undone.get("undo") == start.get("undo") and
          path(undone, "Camera 1") == path(start, "Camera 1"))
    more = lab(f"wait; move {editor.row(1)}; down; up; ctrl on; move {editor.row(3)}; down; up; ctrl off; wait; {tilt}")
    check("all of the picked keys take the roll", rolls(more)[1] == rolls(more)[3] > 0.5 and rolls(more)[0] == rolls(more)[2] == 0)
    through = lab(f"wait; run camera-view; wait; {pick(2)}; {lens}; {tilt}")
    check("looked through they take both", through.get("looking_through") is True and 76 < lenses(through)[2] < 84 and rolls(through)[2] > 0.5)

    # The picks count while the playhead stands on one of them.
    for what, slider, at in (("field of view", lens, 0), ("roll", tilt, 1)):
        off = lab(f"wait; {pick(1)}; seek 240; wait; {slider}")
        check(f"with the playhead off the picked key its {what} stays", off.get("picked") == [150] and
              path(off, "Camera 1") == path(start, "Camera 1") and off.get("undo") == start.get("undo"))
        check(f"and the flown camera's is set ({what})", flown(off)[at] == flown(lab(f"wait; {slider}"))[at] != flown(start)[at])
        other = lab(f"wait; {pick(1)}; seek 330; wait; {slider}")
        check(f"on a key that is not picked as well ({what})", path(other, "Camera 1") == path(start, "Camera 1"))
        back = lab(f"wait; {pick(1)}; seek 240; wait; seek 150; wait; {slider}")
        check(f"back on it the key takes it ({what})", back.get("undo") == "Change key")

    # Reset: the picked keys' in one step, and always the picture's.
    for view in ("", "run camera-view; wait; "):
        said = "looked through" if view else "free"
        again = lab(f"wait; {view}{lens}; {tilt}; {pick(0)}; {reset}")
        check(f"Reset on a key that has the game's own brings the lens back ({said})", flown(again) == [55, 0] and
              path(again, "Camera 1") == path(start, "Camera 1") and again.get("undo") == start.get("undo"))
        both = f"wait; {view}{pick(2)}; {lens}; {tilt}; {reset}"
        done = lab(both)
        check(f"Reset puts the key's own back ({said})", lenses(done) == [55, 50, 55, 38] and rolls(done) == level and flown(done) == [55, 0])
        taken_back = lab(f"{both}; run undo; wait")
        check(f"as one step to undo ({said})", 76 < lenses(taken_back)[2] < 84 and rolls(taken_back)[2] > 0.5)
    away = lab(f"wait; {lens}; {tilt}; {pick(1)}; seek 240; wait; {reset}")
    check("Reset off the picked key is the flown camera's", flown(away) == [55, 0] and path(away, "Camera 1") == path(start, "Camera 1"))

    # Picked and let go of in the graph: so for the sliders and the key list too.
    graph = f"wait; {pick(1)}; run timeline-graph; wait; wait; wait; wait"
    opened = lab(graph)
    plot, key = named(opened, "graph"), middle_of(named(opened, "graph-key:2"))
    empty = f"move {plot[0] + (plot[2] - plot[0]) * 0.4:.0f},{plot[1] + 4:.0f}; down; up; wait"
    kept = lab(f"{graph}; {lens}")
    check("the graph opened leaves the key picked", kept.get("picked") == [150] and 76 < lenses(kept)[1] < 84)
    for what, more_steps in (("", ""), (", the graph closed too", "run timeline-graph; wait; ")):
        let_go = lab(f"{graph}; {empty}; {more_steps}seek 150; wait; {lens}; {tilt}")
        check(f"a key let go of in the graph is let go of{what}", let_go.get("picked") == [] and
              path(let_go, "Camera 1") == path(start, "Camera 1") and let_go.get("undo") == start.get("undo"))
    in_graph = lab(f"{graph}; move {key}; down; up; wait; {lens}")
    check("one picked in the graph takes it", in_graph.get("picked") == [330] and in_graph.get("playhead") == 330 and
          lenses(in_graph)[1] == 50 and 76 < lenses(in_graph)[2] < 84)


def test_the_flight_page() -> None:
    page = run("wait; wait", "settings-flight-pad")
    check("the page shows the controller's rows", named(page, "settings:pad-rows")[2] > 0)
    check("as F1 does", len(page.get("sheet", {}).get("Controller", [])) == 12)
    without = run("wait; wait", "settings-flight")
    check("F1 has none without a controller", "Controller" not in without.get("sheet", {}))
    for box, value in (("gentle", "gentle"), ("invert-mouse", "invert_mouse"), ("pad", "pad"), ("pad-invert", "invert_look")):
        pressed = run(f"wait; wait; {click(named(page, 'settings:' + box))}", "settings-flight-pad")
        check(f"{box} is a switch", pressed.get("flight", {}).get(value) is (not page["flight"][value]))
    off = run(f"wait; wait; {click(named(page, 'settings:pad'))}", "settings-flight-pad")
    check("a controller switched off has no rows, there and under F1", named(off, "settings:pad-rows")[2] == 0 and
          "Controller" not in off.get("sheet", {}))
    drone = run(f"wait; wait; {click(named(page, 'settings:pad-layout'), 0.75)}", "settings-flight-pad")
    check("the other layout", drone["flight"]["drone"] is True and
          drone["sheet"]["Controller"][0] != page["sheet"]["Controller"][0])
    for box, value, t, low, high in (("mouse", "mouse", 0.8, 2.3, 2.6), ("pad-look", "look_speed", 0.5, 150, 170),
                                     ("pad-response", "response", 0.75, 2.4, 2.6), ("pad-dead-zone", "dead_zone", 0.5, 0.19, 0.21)):
        rect = named(page, "settings:" + box)
        held = run(f"wait; wait; move {along(rect, 0.2)}; down; move {along(rect, t)}; wait; wait", "settings-flight-pad")
        check(f"{box} is not kept while it is dragged", held["flight"][value] == page["flight"][value])
        slid = run(f"wait; wait; move {along(rect, 0.2)}; down; move {along(rect, t)}; wait; up; wait; wait",
                   "settings-flight-pad")
        check(f"{box} is, once it is let go of", low <= slid["flight"][value] <= high)


    rows = named(drone, "settings:reset-Controller")
    check("Reset is there once something was changed", rows[2] > 0 and named(page, "settings:reset-Controller")[2] == 0)
    reset = run(f"wait; wait; {click(named(page, 'settings:pad-layout'), 0.75)}; {click(rows)}", "settings-flight-pad")
    check("and puts the controller's settings back", reset["flight"] == page["flight"])


def main() -> int:
    if not os.path.exists(editor.LAB):
        print("SKIP camera_editor_tests: the UI lab is not built (scripts/build.ps1 -Target ui)")
        return 0
    if editor.stale():
        print("SKIP camera_editor_tests: the UI lab is older than its sources (scripts/build.ps1 -Target ui)")
        return 0
    tests = [test_a_move, test_its_settings, test_the_other_moves, test_with_something_in_hand,
             test_the_picked_keys_field_of_view, test_the_picked_keys_roll_and_reset, test_the_flight_page]

    def one(test) -> list[str]:
        editor._test.lines = []
        try:
            test()
        except Exception:
            with editor._counting:
                editor.failures += 1
            editor._test.lines.append(f"FAIL {test.__name__} raised\n{traceback.format_exc().rstrip()}")
        return editor._test.lines

    try:
        workers = max(1, int(os.environ.get("GTA6_TEST_JOBS", "3")))
    except ValueError:
        workers = 3
    with ThreadPoolExecutor(max_workers=workers) as pool:
        for lines in pool.map(one, tests):
            for line in lines:
                print(line)
    print(f"{'PASS' if editor.failures == 0 else 'FAIL'} camera_editor_tests ({editor.checks} checks, {editor.failures} failed)")
    return 1 if editor.failures else 0


if __name__ == "__main__":
    sys.exit(main())

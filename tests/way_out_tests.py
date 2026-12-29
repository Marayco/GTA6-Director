"""Offline test: as the director's camera goes, no native of the game is called on the thread that switched it off.

The camera goes, and a recording begins, on the key watcher's thread or the command pipe's, and natives may be called on the
game's script thread only (src/plugin/natives.h). So director::TicksEnded gives the script thread a job for all that asks the
game. A wreck the film still kept in sight had its fires put out outside of it. No unit test links src/plugin/director.cpp:
this reads what TicksEnded calls outside its jobs, through every function of that file it comes to.

    py -3.12 tests/way_out_tests.py
"""

from __future__ import annotations

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRECTOR = os.path.join(ROOT, "src", "plugin", "director.cpp")

# What of the plugin's other files may be called there: read, each only notes it down or posts a job. One that is not here
# asks the game, or nobody has looked yet: look, then give it to the job or write it down here.
QUIET = {"log::Line", "actors::Find", "actors::SetVisible", "travel::Cancel", "vehicles::Remove", "vehicles::SetVisible",
         "walker::Halt", "walker::Hold"}

checks = 0
failures = 0


def check(name: str, condition) -> None:
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print(f"FAIL {name}")


def bare(text: str) -> str:
    """The code without its comments, strings and characters."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', '""', text, flags=re.S)


def closes(text: str, at: int) -> int:
    """Where the bracket that opens at `at` closes; the text's end for one that never does."""
    opens, shuts = text[at], {"(": ")", "{": "}"}[text[at]]
    deep = 0
    for i in range(at, len(text)):
        deep += (text[i] == opens) - (text[i] == shuts)
        if deep == 0:
            return i
    return len(text)


def functions(code: str) -> dict[str, list[str]]:
    """The bodies of the functions at the code's outermost level, by name."""
    found: dict[str, list[str]] = {}
    for head in re.finditer(r"^(?:[\w:<>,&*\[\]]+ +)+[*&]?(\w+)\(", code, flags=re.M):
        after = closes(code, head.end() - 1) + 1
        begins = re.compile(r"\s*\{").match(code, after)
        if begins:
            found.setdefault(head[1], []).append(code[begins.end() - 1:closes(code, begins.end() - 1) + 1])
    return found


def without_jobs(body: str) -> tuple[str, list[str]]:
    """What a body does on its own thread, and the jobs it gives the script thread, written there or named before."""
    jobs = []
    while given := re.search(r"\bscript_tick::(?:Post|Run)\(", body):
        ends = closes(body, given.end() - 1)
        what = body[given.end():ends]
        body = body[:given.start()] + body[ends + 1:]
        name = re.match(r"\w+", what)
        named = name and re.search(rf"\bconst auto {name[0]} = \[[^\]]*\]\s*(?=\{{)", body)
        if named:
            ends = closes(body, named.end())
            what = body[named.end():ends + 1]
            body = body[:named.start()] + body[ends + 1:]
        jobs.append(what)
    return body, jobs


def asks_the_game(code: str, start: str) -> list[str]:
    """What `start` calls outside its jobs that is not known to ask the game nothing, each with the function it stands in."""
    bodies = functions(code)
    found, seen, to_come = [], set(), [start]
    while to_come:
        name = to_come.pop()
        if name in seen:
            continue
        seen.add(name)
        for body in bodies.get(name, []):
            own, _ = without_jobs(body)
            for call in re.finditer(r"(?<![\w.>])((?:[a-z]\w*::)*)([A-Z]\w*)\(", own):
                what = call[1] + call[2]
                if call[1]:
                    # Taken out at once (its second argument) a vehicle goes in the call itself.
                    at_once = what == "vehicles::Remove" and "," in own[call.end():closes(own, call.end() - 1)]
                    if what not in QUIET or at_once:
                        found.append(f"{what} in {name}")
                elif what == "Call":   # natives::Call by a using
                    found.append(f"{what} in {name}")
                elif what in bodies:
                    to_come.append(what)
    return found


def test_a_call_outside_a_job_is_seen() -> None:
    way_out = """
bool WhereItLies(const Parked& wreck, float at[3]) {
  return game::Origin(wreck.entity, at);   // }
}
void LetTheWrecksGo() {
  float at[3];
  %s
  vehicles::Remove(1%s);
}
void TicksEnded() {
  LetTheWrecksGo();
  const auto let_go = [lay] {
    game::Freeze(1, true);
  };
  if (!script_tick::Run(let_go, 1500, &ignored)) script_tick::Post(let_go);
  script_tick::Post([id] { props::Show(id, true); });
  log::Line("game::Show(");
}
"""
    check("what stands in a job is the job's", asks_the_game(bare(way_out % ("", "")), "TicksEnded") == [])
    check("a wreck's fires put out beside it are seen, and the question where it lies",
          sorted(asks_the_game(bare(way_out % ("if (WhereItLies(one, at)) scenery::FiresOut(at, 3);", "")), "TicksEnded")) ==
          ["game::Origin in WhereItLies", "scenery::FiresOut in LetTheWrecksGo"])
    check("and a vehicle taken out at once", asks_the_game(bare(way_out % ("", ", true")), "TicksEnded") ==
          ["vehicles::Remove in LetTheWrecksGo"])
    check("and a native by its number", asks_the_game(bare(way_out % ("Call(0x1);", "")), "TicksEnded") == ["Call in LetTheWrecksGo"])


def test_the_way_out() -> None:
    with open(DIRECTOR, encoding="utf-8") as f:
        code = bare(f.read())
    bodies = functions(code)
    check("TicksEnded and LetTheWrecksGo are found", len(bodies.get("TicksEnded", [])) == 1 and "LetTheWrecksGo" in bodies)
    if len(bodies.get("TicksEnded", [])) != 1:
        return
    own, jobs = without_jobs(bodies["TicksEnded"][0])
    check("TicksEnded lets the kept wrecks go", "LetTheWrecksGo(" in own)
    asks = asks_the_game(code, "TicksEnded")
    check(f"nothing in src/plugin/director.cpp asks the game outside a job as the camera goes, but: {', '.join(asks)}", not asks)
    # From scenery::FlightEnded on what burns is the person's own.
    fires = [job for job in jobs if re.search(r"\bscenery::FiresOut\(.*\bscenery::FlightEnded\(", job, flags=re.S)]
    check("a job puts out what burns where they lay, before the flight's end is told to the scenery", fires)
    check("and waits for no lock of the film's", not any("FilmLock" in job for job in jobs))


if __name__ == "__main__":
    test_a_call_outside_a_job_is_seen()
    test_the_way_out()
    print(f"way_out_tests: {checks - failures}/{checks} checks passed")
    sys.exit(1 if failures else 0)

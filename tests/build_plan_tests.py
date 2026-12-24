"""Offline test for scripts/build.ps1 and scripts/build-steps.ps1: the build's command files, and
its rules for what is out of date.

cmd.exe takes no line longer than 8,191 characters, and it does not say so: the tool is handed what
is left of the line, and the linker answers "cannot open file '||.obj'". A line that lists the
tree's files grows with the tree and with the length of the path the tree sits under, so those
lists go to the compiler and the linker in response files, and a line keeps a handful of paths
whatever the tree holds. This reads the command files the last build wrote (build/obj/<config>/:
plan-<target>.cmd, every step a build of that target can run, and build.cmd, the steps the last
build that had something to do ran) and measures every line as if each path in it were as long as
Windows lets a path be: a line that fits then fits wherever the repository is checked out.

A build compiles and links only what is out of date. The rules are tried here on files made in
the test (a header touched, put back older, or deleted; an object cut short; other flags; a
program's inputs changed), and on the tree itself: right after a build, a dry run of the same
target finds nothing to do.

    py -3.12 tests/build_plan_tests.py
"""

from __future__ import annotations

import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STEPS = os.path.join(ROOT, "scripts", "build-steps.ps1")
BUILD = os.path.join(ROOT, "scripts", "build.ps1")
LIMIT = 8191         # the longest line cmd.exe takes
LONGEST_PATH = 260   # MAX_PATH: what the compiler and the linker can open

checks = 0
failures = 0


def check(name: str, condition) -> None:
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print(f"FAIL {name}")


def quoted(line: str) -> list[str]:
    """Every path of a line: the build script quotes each one."""
    return re.findall(r'"[^"]*"', line)


def longest_it_can_get(line: str) -> int:
    """The line's length if every path in it were as long as a path can be."""
    paths = quoted(line)
    return len(line) - sum(len(p) for p in paths) + len(paths) * (LONGEST_PATH + 2)


def last_build_folder() -> str | None:
    """build/obj/<config> of the last build: the folder with the newest plan."""
    plans = glob.glob(os.path.join(ROOT, "build", "obj", "*", "plan-*.cmd"))
    return os.path.dirname(max(plans, key=os.path.getmtime)) if plans else None


def said_in(path: str) -> str:
    """A list or a command file of the build: UTF-16 with its mark, or UTF-8 (which plain text is too)."""
    with open(path, "rb") as f:
        raw = f.read()
    return (raw.decode("utf-16") if raw.startswith(b"\xff\xfe") else raw.decode("utf-8")).replace("\r\n", "\n")


def test_every_line_fits_wherever_the_tree_sits(plan: str) -> None:
    lines = said_in(plan).splitlines()
    name = os.path.basename(plan)
    check(f"{name} has commands", len(lines) > 3)
    for number, line in enumerate(lines, 1):
        most = longest_it_can_get(line)
        check(f"{name} line {number} ({line[:48]}...): {len(quoted(line))} paths, up to {most} characters of {LIMIT}",
              most < LIMIT)


def test_the_lists_the_lines_name_are_there(plan: str) -> None:
    text = said_in(plan)
    name = os.path.basename(plan)
    lists = re.findall(r'@"([^"]+\.rsp)"', text)
    check(f"{name} hands the files of the tree over in lists", len(lists) > 0)
    for path in sorted(set(lists)):
        there = os.path.exists(path)
        check(f"{name}: the list {os.path.basename(path)} is there", there)
        if not there:
            continue
        entries = [entry.strip() for entry in said_in(path).splitlines() if entry.strip()]
        check(f"{name}: the list {os.path.basename(path)} holds no '?' in a letter's place", "?" not in "".join(entries))
        check(f"{name}: the list {os.path.basename(path)} names files, one a line, each in quotes",
              len(entries) > 0 and all(re.fullmatch(r'"[^"]+"', entry) for entry in entries))


# The rules of scripts/build-steps.ps1, tried in PowerShell on a folder of the test's own. Each
# `say <name> <value>` line becomes one answer; the script changes files between questions the way
# an editor, git or a killed build would.
RULES = r"""
param([string]$Steps, [string]$Dir)
$ErrorActionPreference = 'Stop'
. $Steps
function say([string]$name, $value) { [Console]::Out.WriteLine((ConvertTo-Json -Compress @{ name = $name; value = $value })) }
function stale([string[]]$sources, [string]$objDir, [string]$flags) { @((Get-StaleSources $sources $objDir $flags) | ForEach-Object { [IO.Path]::GetFileName($_[0]) }) -join ' ' }
function touch([string]$path, [long]$ticks) { [IO.File]::SetLastWriteTimeUtc($path, (New-Object DateTime $ticks, 'Utc')) }
function deps([string]$objDir, [string]$source, [string[]]$headers) {
  $list = ($headers | ForEach-Object { '"' + ($_.ToLowerInvariant() -replace '\\', '\\') + '"' }) -join ', '
  Set-Content -Path (Get-DepsPath $objDir $source) -Value ('{ "Version": "1.2", "Data": { "Source": "x", "Includes": [ ' + $list + ' ], "ImportedModules": [] } }') -Encoding ASCII
}

$src = Join-Path $Dir 'src'; $obj = Join-Path $Dir 'obj'
New-Item -ItemType Directory -Force -Path $src, $obj, (Join-Path $obj 'deps') | Out-Null
$a = Join-Path $src 'a.cpp'; $b = Join-Path $src 'b.cpp'; $ah = Join-Path $src 'a.h'; $common = Join-Path $src 'common.h'
foreach ($f in $a, $b, $ah, $common) { Set-Content -Path $f -Value '// x' -Encoding ASCII }
$hour = [TimeSpan]::TicksPerHour
$t0 = [DateTime]::UtcNow.Ticks - 10 * $hour
foreach ($f in $a, $b, $ah, $common) { touch $f $t0 }
$sources = @($a, $b)
$flags = 'cl /O2 | msvc 1'

say 'nothing compiled yet: both' (stale $sources $obj $flags)

# The compile: it started at t0 + 1 h and left both objects and their lists of headers.
$started = $t0 + $hour
foreach ($s in $sources) { Set-Content -Path (Get-ObjectPath $obj $s) -Value 'object' -Encoding ASCII; touch (Get-ObjectPath $obj $s) ($started + $hour) }
deps $obj $a @($ah, $common)
deps $obj $b @($common)
Write-UnitRecord $sources $obj $flags $started
Reset-Stamps
say 'after the compile: none' (stale $sources $obj $flags)
say 'other flags: both' (stale $sources $obj 'cl /Od | msvc 1')
say 'another compiler: both' (stale $sources $obj 'cl /O2 | msvc 2')
say 'flags that differ only in case: both' (stale $sources $obj 'cl /o2 | msvc 1')

touch $ah ($started + 3 * $hour); Reset-Stamps
say 'a header of a only, touched: a' (stale $sources $obj $flags)
touch $ah $t0; Reset-Stamps
say 'touched back as it was: none' (stale $sources $obj $flags)
touch $ah ($t0 - 5 * $hour); Reset-Stamps
say 'a header put back with an older time: a' (stale $sources $obj $flags)
touch $ah $t0
touch $common ($started + 30 * [TimeSpan]::TicksPerSecond); Reset-Stamps
say 'a header both read, written while the compile ran: both' (stale $sources $obj $flags)
touch $common $t0
touch $b ($started + 3 * $hour); Reset-Stamps
say 'a source touched: b' (stale $sources $obj $flags)
touch $b $t0
Move-Item $ah "$ah.away"; Reset-Stamps
say 'a header gone: a' (stale $sources $obj $flags)
Move-Item "$ah.away" $ah; touch $ah $t0
Move-Item (Get-DepsPath $obj $b) "$obj\b.away"; Reset-Stamps
say 'no list of the headers b read: b' (stale $sources $obj $flags)
Move-Item "$obj\b.away" (Get-DepsPath $obj $b)
Set-Content -Path (Get-ObjectPath $obj $a) -Value 'obj' -Encoding ASCII; touch (Get-ObjectPath $obj $a) ($started + $hour); Reset-Stamps
say 'an object cut short: a' (stale $sources $obj $flags)
Remove-Item (Get-ObjectPath $obj $b); Reset-Stamps
say 'an object gone: a b' (stale $sources $obj $flags)
Reset-Stamps
say 'the reasons name what changed' ((Get-StaleSources $sources $obj $flags) | ForEach-Object { $_[1] })

# b compiled again on its own: a keeps its entry, so only a is still out of date.
$again = $t0 + 4 * $hour
Set-Content -Path (Get-ObjectPath $obj $b) -Value 'object' -Encoding ASCII; touch (Get-ObjectPath $obj $b) ($again + $hour)
Write-UnitRecord @($b) $obj $flags $again
Reset-Stamps
say 'b compiled alone, a still cut short: a' (stale $sources $obj $flags)
Set-Content -Path (Get-ObjectPath $obj $a) -Value 'object' -Encoding ASCII; touch (Get-ObjectPath $obj $a) ($again + $hour)
Write-UnitRecord @($a) $obj $flags $again
Reset-Stamps
say 'both compiled: none' (stale $sources $obj $flags)
say 'a source the folder never compiled: c' (stale @($a, $b, (Join-Path $src 'c.cpp')) $obj $flags)

# A header of a only goes back to an older time, then b alone is compiled (as a build of the plugin
# alone compiles part of Dear ImGui's folder): a's entry may not keep a stamp that hides the change.
touch $ah ($t0 - 7 * $hour)
$third = $t0 + 7 * $hour
Set-Content -Path (Get-ObjectPath $obj $b) -Value 'object' -Encoding ASCII; touch (Get-ObjectPath $obj $b) ($third + $hour)
Write-UnitRecord @($b) $obj $flags $third
Reset-Stamps
say 'a header of a kept object put back older while b alone compiled: a' (stale $sources $obj $flags)
Set-Content -Path (Get-ObjectPath $obj $a) -Value 'object' -Encoding ASCII; touch (Get-ObjectPath $obj $a) ($third + $hour)
Write-UnitRecord @($a) $obj $flags $third
Reset-Stamps
say 'a compiled again too: none' (stale $sources $obj $flags)
# The objects as the link below expects them.
foreach ($s in $sources) { touch (Get-ObjectPath $obj $s) ($again + $hour) }

# The list of headers as cl writes it: a path a line, backslashes escaped; a path may hold brackets
# and spaces.
$listed = Join-Path $Dir 'listed.json'
Set-Content -Path $listed -Encoding ASCII -Value @(
  '{',
  '    "Version": "1.2",',
  '    "Data": {',
  '        "Source": "c:\\tree\\a.cpp",',
  '        "ProvidedModule": "",',
  '        "Includes": [',
  '            "c:\\tree [1]\\a.h",',
  '            "c:\\tree\\x]y\\b.h"',
  '        ],',
  '        "ImportedModules": [],',
  '        "ImportedHeaderUnits": []',
  '    }',
  '}')
say 'the headers a list names' ((Read-Includes $listed) -join '|')
Set-Content -Path $listed -Encoding ASCII -Value '{ "Version": "1.2", "Data": { "Source": "c:\\a.cpp", "Includes": [ ], "ImportedModules": [] } }'
$none = Read-Includes $listed
say 'a list of no headers' ($none.Count)
say 'no list at all' ($null -eq (Read-Includes (Join-Path $Dir 'none.json')))

# A program linked from the objects.
$exe = Join-Path $Dir 'out.exe'
$inputs = @((Get-ObjectPath $obj $a), (Get-ObjectPath $obj $b))
$key = Get-StepKey 'link a b' $inputs
say 'a program not linked yet' (Get-MadeProblem $exe $key $inputs)
$linked = $again + 3 * $hour
Set-Content -Path $exe -Value 'program' -Encoding ASCII; touch $exe ($linked + $hour)
Write-MadeRecord $exe $key $inputs $linked
Reset-Stamps
say 'linked: up to date' (Get-MadeProblem $exe $key $inputs)
say 'everything again' (Get-MadeProblem $exe $key $inputs -All)
say 'another command' (Get-MadeProblem $exe (Get-StepKey 'link /DEBUG a b' $inputs) $inputs)
say 'another list of inputs' (Get-MadeProblem $exe (Get-StepKey 'link a b' @($inputs[0])) @($inputs[0]))
touch $inputs[0] ($again + 2 * $hour); Reset-Stamps
say 'an object compiled again' (Get-MadeProblem $exe $key $inputs)
touch $inputs[0] ($again + $hour)
touch $exe ($linked + 2 * $hour); Reset-Stamps
say 'the program is not the one the link left' (Get-MadeProblem $exe $key $inputs)
touch $exe ($linked + $hour)
touch $inputs[1] ($linked + 30 * [TimeSpan]::TicksPerSecond)
Write-MadeRecord $exe $key $inputs $linked
Reset-Stamps
say 'an object written while the link ran' (Get-MadeProblem $exe $key $inputs)
touch $inputs[1] ($again + $hour)
Write-MadeRecord $exe $key $inputs $linked
Reset-Stamps
say 'linked again: up to date' (Get-MadeProblem $exe $key $inputs)
$watched = Join-Path $Dir 'watched'
New-Item -ItemType Directory -Force -Path $watched | Out-Null
Set-Content -Path (Join-Path $watched 'x.h') -Value '// x' -Encoding ASCII; touch (Join-Path $watched 'x.h') $t0
[IO.Directory]::SetLastWriteTimeUtc($watched, (New-Object DateTime $t0, 'Utc'))
Reset-Stamps
say 'a watched folder older than the program' (Get-MadeProblem $exe $key $inputs @($watched))
touch (Join-Path $watched 'x.h') ($linked + 5 * $hour); Reset-Stamps
say 'a watched file newer than the program' (Get-MadeProblem $exe $key $inputs @($watched))
"""


def test_the_rules() -> None:
    with tempfile.TemporaryDirectory() as folder:
        script = os.path.join(folder, "rules.ps1")
        with open(script, "w", encoding="utf-8-sig") as f:
            f.write(RULES)
        done = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script,
                               "-Steps", STEPS, "-Dir", os.path.join(folder, "tree")],
                              capture_output=True, text=True, timeout=120)
    said = {}
    for line in done.stdout.splitlines():
        if line.startswith("{"):
            one = json.loads(line)
            said[one["name"]] = one["value"]
    check("the rules ran", done.returncode == 0 and len(said) > 20)
    if done.returncode != 0:
        print(done.stdout + done.stderr)
    # A compile.
    for name, wanted in [
        ("nothing compiled yet: both", "a.cpp b.cpp"),
        ("after the compile: none", ""),
        ("other flags: both", "a.cpp b.cpp"),
        ("another compiler: both", "a.cpp b.cpp"),
        ("a header of a only, touched: a", "a.cpp"),
        ("touched back as it was: none", ""),
        ("a header put back with an older time: a", "a.cpp"),
        ("a header both read, written while the compile ran: both", "a.cpp b.cpp"),
        ("a source touched: b", "b.cpp"),
        ("a header gone: a", "a.cpp"),
        ("no list of the headers b read: b", "b.cpp"),
        ("an object cut short: a", "a.cpp"),
        ("an object gone: a b", "a.cpp b.cpp"),
        ("b compiled alone, a still cut short: a", "a.cpp"),
        ("both compiled: none", ""),
        ("a source the folder never compiled: c", "c.cpp"),
        ("flags that differ only in case: both", "a.cpp b.cpp"),
        ("a header of a kept object put back older while b alone compiled: a", "a.cpp"),
        ("a compiled again too: none", ""),
    ]:
        check(f"compile: {name} (said {said.get(name)!r})", said.get(name) == wanted)
    # The lists of headers.
    named = said.get("the headers a list names")
    check(f"deps: every header of a list, brackets and spaces and all (said {named!r})",
          named == "c:\\tree [1]\\a.h|c:\\tree\\x]y\\b.h")
    check(f"deps: a list of no headers is empty (said {said.get('a list of no headers')!r})",
          said.get("a list of no headers") == 0)
    check("deps: no list at all is none", said.get("no list at all") is True)
    reasons = said.get("the reasons name what changed") or []
    check(f"compile: the reasons say what is wrong ({reasons})",
          len(reasons) == 2 and "not the one its compile left" in reasons[0] and "no object" in reasons[1])
    # A program made from them.
    for name, up_to_date in [
        ("a program not linked yet", False),
        ("linked: up to date", True),
        ("everything again", False),
        ("another command", False),
        ("another list of inputs", False),
        ("an object compiled again", False),
        ("the program is not the one the link left", False),
        ("an object written while the link ran", False),
        ("linked again: up to date", True),
        ("a watched folder older than the program", True),
        ("a watched file newer than the program", False),
    ]:
        check(f"link: {name} (said {said.get(name)!r})", name in said and (said[name] is None) == up_to_date)


# A tree under a folder with letters past ASCII: what the build writes for the tools names it as it is, and cmd.exe finds
# it. The console's code page is put back as build.ps1 does it.
LETTERS = r"""
param([string]$Steps, [string]$Common, [string]$Dir)
$ErrorActionPreference = 'Stop'
. $Steps
$source = Join-Path $Dir 'a b.cpp'
[IO.File]::WriteAllText($source, '// x')
Write-FileList (Join-Path $Dir 'letters.rsp') @($source, "$Dir\b.cpp")
Write-FileList (Join-Path $Dir 'plain.rsp') @('C:\tree\a.cpp')
$bat = Join-Path $Dir 'letters.cmd'
Write-CommandFile $bat @('@echo off', "if exist `"$source`" echo found", 'echo done')
Write-CommandFile (Join-Path $Dir 'plain.cmd') @('@echo off', 'echo done')
$page = "$(& cmd.exe /d /c 'chcp 2>nul')" -replace '\D', ''
$said = @(& cmd.exe /d /c "`"$bat`"") -join ' '
if ($page) { & cmd.exe /d /c "chcp $page >nul 2>nul" }
[Console]::Out.WriteLine("said: $said")
# local.json as an editor saves it: UTF-8 without a mark.
$scripts = Join-Path $Dir 'scripts'
[IO.Directory]::CreateDirectory($scripts) | Out-Null
[IO.File]::Copy($Common, (Join-Path $scripts 'common.ps1'))
[IO.File]::WriteAllText((Join-Path $Dir 'local.json'), (ConvertTo-Json @{ kinhookRoot = "$Dir\KinHook" }), (New-Object Text.UTF8Encoding $false))
. (Join-Path $scripts 'common.ps1')
[Console]::Out.WriteLine("kinhook: $((Get-Gta6Setting 'kinhookRoot' '') -ceq "$Dir\KinHook")")
"""


def test_a_folder_with_any_letters() -> None:
    with tempfile.TemporaryDirectory() as folder:
        tree = os.path.join(folder, "Jos\u00e9 \u0416 [1]")
        os.mkdir(tree)
        script = os.path.join(folder, "letters.ps1")
        with open(script, "w", encoding="utf-8-sig") as f:
            f.write(LETTERS)
        done = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Steps", STEPS,
                               "-Common", os.path.join(ROOT, "scripts", "common.ps1"), "-Dir", tree],
                              capture_output=True, timeout=120)
        said = done.stdout.decode("ascii", errors="replace")
        check(f"letters: the script ran ({done.stderr[:400]!r})", done.returncode == 0)
        if done.returncode != 0:
            return
        check("letters: the list names the files as they are",
              said_in(os.path.join(tree, "letters.rsp")) == f'"{tree}\\a b.cpp"\n"{tree}\\b.cpp"\n')
        check(f"letters: cmd.exe finds a file of the tree (said {said!r})", "said: found done" in said)
        check("letters: local.json is read as it was saved", "kinhook: True" in said)
        with open(os.path.join(tree, "plain.rsp"), "rb") as f:
            check("letters: a plain list is plain text", f.read() == b'"C:\\tree\\a.cpp"\r\n')
        with open(os.path.join(tree, "plain.cmd"), "rb") as f:
            check("letters: a plain command file is as it was", f.read() == b"@echo off\r\necho done\r\n")


def tree_changed_since(moment: float) -> str | None:
    """A source of the tree written after `moment`, if any: a dry run would rightly find work then."""
    for top in ("src", "tests", "tools/ui-lab", "third_party/imgui", "scripts", "assets/portraits", "assets/vehicle_previews"):
        for folder, _, names in os.walk(os.path.join(ROOT, top)):
            for name in names:
                path = os.path.join(folder, name)
                if os.path.getmtime(path) > moment:
                    return path
    return None


def test_a_build_leaves_nothing_to_do(folder: str) -> None:
    last = os.path.join(folder, "last-build.txt")
    if not os.path.exists(last):
        print("SKIP the dry run: no record of the last build's target")
        return
    with open(last, "r", encoding="utf-8-sig") as f:
        target, config, ticks = f.readline().split()[:3]
        kinhook_root = f.readline().rstrip("\r\n")  # absent on older builds
    started = (int(ticks) - 621355968000000000) / 1e7   # .NET ticks (UTC) to seconds since 1970
    changed = tree_changed_since(started)
    if changed:
        print(f"SKIP the dry run: {os.path.relpath(changed, ROOT)} changed since the last build")
        return
    dry_run = ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", BUILD,
               "-Target", target, "-Config", config, "-DryRun"]
    if kinhook_root:
        dry_run.extend(["-KinHookRoot", kinhook_root])
    done = subprocess.run(dry_run, capture_output=True, text=True, timeout=300, cwd=ROOT)
    said = (done.stdout + done.stderr).strip()
    check(f"a dry run of '{target}' after its build has nothing to do (said: {said[:400]})",
          done.returncode == 0 and said.startswith("Up to date"))
    # The linker takes options from LINK as well: with other ones every program is linked again,
    # and no source is compiled again for them.
    env = dict(os.environ, LINK=(os.environ.get("LINK", "") + " /NOLOGO").strip())
    done = subprocess.run(dry_run, capture_output=True, text=True, timeout=300, cwd=ROOT, env=env)
    lines = (done.stdout + done.stderr).splitlines()
    links = [line for line in lines if re.match(r"\s+link \S+: made another way", line)]
    compiles = [line for line in lines if re.match(r"\s+cl ", line)]
    check(f"a dry run of '{target}' with other LINK options links again and compiles nothing "
          f"({len(links)} links, {len(compiles)} compiles)", done.returncode == 0 and links and not compiles)


def test_a_step_is_recorded_by_the_build_itself() -> None:
    # A step's record was once written by a closure (GetNewClosure) made in the function that added
    # the step. A closure sees the global scope only, where the functions build.ps1 dot-sources are
    # not unless it runs with powershell -File: from a prompt, no record was written and every build
    # made everything again.
    with open(BUILD, "r", encoding="utf-8") as f:
        text = f.read()
    check("build.ps1 makes no closure (it would not see the functions it dot-sourced)", "GetNewClosure" not in text)


if __name__ == "__main__":
    test_the_rules()
    test_a_folder_with_any_letters()
    test_a_step_is_recorded_by_the_build_itself()
    folder = last_build_folder()
    if not folder:
        print("SKIP build_plan_tests' command files: nothing has been built (gta6 build, or scripts/build.ps1)")
    else:
        for plan in sorted(glob.glob(os.path.join(folder, "plan-*.cmd"))) + glob.glob(os.path.join(folder, "build.cmd")):
            test_every_line_fits_wherever_the_tree_sits(plan)
            test_the_lists_the_lines_name_are_there(plan)
        test_a_build_leaves_nothing_to_do(folder)
    if failures:
        print(f"FAIL build_plan_tests ({failures} of {checks} checks failed)")
        sys.exit(1)
    print(f"PASS build_plan_tests ({checks} checks)")

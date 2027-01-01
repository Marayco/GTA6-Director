# What the launcher (scripts\gta6.ps1) tells a person when the plugin cannot go in. gta6d is a stand-in here that answers
# from files: nothing is looked for, started or loaded. It runs as the download does, from a folder whose name has a
# space and letters past ASCII.
#
# Needs no build. Exits non-zero on any failure.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$script:checks = 0
$script:failures = 0
function Check([string]$name, $condition) {
  $script:checks++
  if (-not $condition) { $script:failures++; Write-Host "FAIL $name" }
}

$scratch = Join-Path ([IO.Path]::GetTempPath()) "gta6-launcher-$PID"
$place = Join-Path $scratch ("my ga" + [char]0x00EF + "mes " + [char]0x0416)
$answers = Join-Path $place 'program\tool\answers'
$before = $env:GTA6D_RELEASES
$beforeHome = $env:GTA6D_HOME
$env:GTA6D_RELEASES = 'nowhere'   # GitHub is not asked for a newer version here
try {
  foreach ($d in $answers, (Join-Path $place 'program\plugin'), (Join-Path $place 'scripts')) { [IO.Directory]::CreateDirectory($d) | Out-Null }
  foreach ($f in 'gta6.ps1', 'common.ps1', 'update.ps1', 'report.ps1', 'report-facts.ps1') { [IO.File]::Copy((Join-Path $root "scripts\$f"), (Join-Path $place "scripts\$f")) }
  [IO.File]::WriteAllText((Join-Path $place 'program\version.txt'), '0.0.0')
  [IO.File]::WriteAllText((Join-Path $place 'program\plugin\gta6director.dll'), 'a stand-in')
  $exe = Join-Path $scratch 'stand-in.exe'
  Add-Type -OutputType ConsoleApplication -OutputAssembly $exe -TypeDefinition @'
using System;
using System.IO;
public static class StandIn {
  public static int Main(string[] args) {
    string here = Path.GetDirectoryName(System.Reflection.Assembly.GetExecutingAssembly().Location);
    string whole = Path.Combine(here, "answers", string.Join("-", args));   // for these very words, or for the verb
    string verb = Path.Combine(here, "answers", args[0]);
    string first = (File.Exists(whole + ".first.json") ? whole : verb) + ".first.json";   // said once, before the other
    bool once = File.Exists(first);
    byte[] said = File.ReadAllBytes(once ? first : (File.Exists(whole + ".json") ? whole : verb) + ".json");
    if (once) File.Delete(first);
    using (Stream to = Console.OpenStandardOutput()) { to.Write(said, 0, said.Length); }
    return System.Text.Encoding.UTF8.GetString(said).StartsWith("{\"ok\":true") ? 0 : 1;
  }
}
'@
  [IO.File]::Copy($exe, (Join-Path $place 'program\tool\gta6d.exe'))

  function Answer([string]$verb, [string]$json) { [IO.File]::WriteAllText((Join-Path $answers "$verb.json"), "$json`n", (New-Object Text.UTF8Encoding $false)) }
  # The menu with these keys: its lines as they are on the screen.
  function Menu([string[]]$keys) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { return @($keys | & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $place 'scripts\gta6.ps1') launcher 2>&1 | ForEach-Object { "$_" }) }
    finally { $ErrorActionPreference = $old }
  }
  function Same([string]$name, $is, $wanted) { Check "${name}:`n$(@($is) -join "`n")" ((@($is) -join "`n").TrimEnd() -ceq (@($wanted) -join "`n").TrimEnd()) }
  # What `play` (or another word) says, and how it ends. In the menu, Enter is pressed.
  function Play([string]$verb = 'play', [string[]]$keys = @('')) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $said = ($keys | & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $place 'scripts\gta6.ps1') $verb 2>&1 | ForEach-Object { "$_" }) -join ' ' }
    finally { $ErrorActionPreference = $old }
    [pscustomobject]@{ code = $LASTEXITCODE; said = ($said -replace '\s+', ' ') }
  }
  # PowerShell breaks an error's text at the console's width, inside a word as well.
  function Says($r, [string]$text) { ($r.said -replace '\s', '').Contains(($text -replace '\s', '')) }

  # The first screen, line by line.
  $env:GTA6D_HOME = Join-Path $scratch 'home'
  [IO.Directory]::CreateDirectory($env:GTA6D_HOME) | Out-Null
  $name = 'GTA6 Director  0.0.0'
  $menu = '[Enter] Open Director    [S] Saved scenes    [D] Save diagnostic',
          '[I] Inject               [E] Uninject        [U] Check updates',
          "[N] What's new           [Q] Quit: q"
  Same 'without films it says what to do first' (Menu 'q') (@($name, '', 'Start the game and wait until you can move.', '') + $menu)
  # The first time ever there is no folder of its own yet.
  $report = Join-Path $place 'scripts\report.ps1'
  $whole = [IO.File]::ReadAllText($report)
  [IO.File]::WriteAllText($report, "$whole`r`nfunction Get-Gta6Homes { }`r`n")
  try { $said = Menu 'q' } finally { [IO.File]::WriteAllText($report, $whole) }
  Same 'before there is any folder of its own' $said (@($name, '', 'Start the game and wait until you can move.', '') + $menu)
  $films = Join-Path $env:GTA6D_HOME 'Films'
  foreach ($f in 'Beach run', 'Downtown\Night drive', 'Previews\not this') {
    $path = Join-Path $films "$f.gta6film"
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    [IO.File]::WriteAllText($path, '{}')
    [IO.File]::SetLastWriteTime($path, [DateTime]::new(2026, 12, 26, $(if ($f -eq 'Beach run') { 18 } else { 17 }), 40, 0))
  }
  $day = [DateTime]::new(2026, 12, 26).ToString('MMM d')
  $recent = 'Recent films', "  Beach run  $day, 18:40", "  Downtown/Night drive  $day, 17:40", ''
  Same 'with films' (Menu 'q') (@($name, '') + $recent + $menu)
  Same 'a key that is no choice asks again' (Menu 'x', 'q') (@($name, '') + $recent + $menu[0] + $menu[1] + ($menu[2] -replace 'q$', 'x') + '' + $menu)
  $whole = [IO.File]::ReadAllText($report)
  [IO.File]::WriteAllText($report, "$whole`r`nfunction Test-Gta6EndedBadly { `$true }`r`n")
  try { $said = Menu 'q' } finally { [IO.File]::WriteAllText($report, $whole) }
  Same 'after a crash' $said (@($name, '', 'The game closed unexpectedly last time. D saves a diagnostic.', '') + $recent + $menu)
  # With a newer version: the list is put in place of GitHub's answer.
  $update = Join-Path $place 'scripts\update.ps1'
  $whole = [IO.File]::ReadAllText($update)
  [IO.File]::WriteAllText($update, "$whole`r`nfunction Get-Gta6Update { `$script:Gta6News = @([pscustomobject]@{ version = [version]'0.2.2'; date = 'Dec 26'; notes = @('Fixed the game freezing during a recording with people nearby') }); return [version]'0.2.2' }`r`n")
  try { $said = Menu 'q' } finally { [IO.File]::WriteAllText($update, $whole) }
  Same 'an update is out' $said (@($name, '', '0.2.2 is out', '  - Fixed the game freezing during a recording with people nearby', '') + $recent + $menu[0] + '[I] Inject               [E] Uninject        [U] Update to 0.2.2' + "[N] What's new           [Q] Quit: q")

  Answer 'status' '{"ok":true,"running":true,"supported":true,"build":"1.0","loaded":false,"pipe":false}'
  Answer 'inject' '{"ok":true,"hooked":true}'
  Answer 'eject' '{"ok":true,"unloading":true}'
  $ie = Menu 'i', 'e', 'q'
  Check "launcher menu inject and uninject: $($ie -join ' ')" (($ie -join ' ') -match 'Director is injected' -and ($ie -join ' ') -match 'Director is uninjected')

  Answer 'status' '{"ok":true,"running":false,"several":true,"loading":true,"why":"More than one Tequila is open."}'
  $r = Play
  Check "no game: the reason is gta6d's own: $($r.said)" ($r.code -ne 0 -and (Says $r 'More than one Tequila is open.'))

  Answer 'status' '{"ok":true,"running":true,"supported":false,"build":"unknown","why":"Tequila runs as administrator."}'
  $r = Play
  Check "a game that cannot be seen into: $($r.said)" ($r.code -ne 0 -and (Says $r 'Tequila runs as administrator.') -and -not (Says $r 'unknown'))

  Answer 'status' '{"ok":true,"running":true,"supported":true,"build":"1.0","loaded":false,"pipe":false}'
  Answer 'inject' '{"ok":false,"error":"cannot copy the plugin (error 5)"}'
  $r = Play
  Check "a plugin that did not go in: why is said: $($r.said)" ($r.code -ne 0 -and (Says $r 'cannot copy the plugin (error 5)'))

  Answer 'inject' '{"ok":true,"hooked":false,"problem":"Another script mod holds it."}'
  $r = Play
  Check "a plugin that went in and can do nothing: $($r.said)" ($r.code -ne 0 -and (Says $r 'Another script mod holds it.') -and -not (Says $r 'The director is in the game'))

  # One that stays from before, idle, keeps nothing out.
  Answer 'status' '{"ok":true,"running":true,"supported":true,"build":"1.0","loaded":false,"pipe":false,"stayed":"the game''s window"}'
  Answer 'inject' '{"ok":true,"hooked":true}'
  $r = Play
  Check "all is well: $($r.said)" ($r.code -eq 0 -and (Says $r 'The director is in the game'))

  Answer 'status' '{"ok":true,"running":true,"supported":true,"build":"1.0","loaded":true,"pipe":true,"problem":"Another script mod holds it."}'
  $r = Play
  Check "in already, and it can do nothing: $($r.said)" ($r.code -ne 0 -and (Says $r 'Another script mod holds it.'))
  Check "an error is said in words alone: $($r.said)" (-not (Says $r 'CategoryInfo'))

  # The menu opened before the game: it waits for it, and then for its world.
  Answer 'status.first' '{"ok":true,"running":false,"why":"The game is not running. Start the game."}'
  Answer 'status' '{"ok":true,"running":true,"access":true,"game":true,"supported":true,"build":"1.0","loaded":false,"pipe":false}'
  Answer 'cmd.first' '{"ok":false,"error":"the game''s scripts did not run in time (loading, paused, or in a menu)"}'
  Answer 'cmd' '{"ok":true,"on":true,"visible":true,"bound":true,"frames":5}'
  $r = Play 'launcher'
  Check "the menu waits for the game: $($r.said)" ($r.code -eq 0 -and (Says $r 'The game is not running yet. Start it now.') -and
    (Says $r 'The game is still loading, or in a menu.') -and (Says $r 'Director is ready.'))

  # A launcher may have the game's name too, and the scripts run for a while behind the loading picture.
  Answer 'status.first' '{"ok":true,"running":false,"several":true,"loading":true,"why":"More than one program that runs the game is open, and it is not clear which one has the game."}'
  Answer 'cmd-game-fade.first' '{"ok":true,"known":true,"out":true,"loading":true}'
  Answer 'cmd-game-fade' '{"ok":true,"known":true,"out":false,"loading":false}'
  $r = Play 'launcher'
  Check "the menu waits for the one of two that gets the game, and for the picture: $($r.said)" ($r.code -eq 0 -and
    -not (Says $r 'More than one program') -and (Says $r 'The game is still loading.') -and (Says $r 'The game is still loading, or in a menu.') -and (Says $r 'Director is ready.'))

  # The program is there, and the game is not in it yet.
  Answer 'status.first' '{"ok":true,"running":true,"access":true,"game":false,"loading":true,"why":"The game is not loaded yet."}'
  $r = Play 'launcher'
  Check "the menu waits for the game to be loaded: $($r.said)" ($r.code -eq 0 -and (Says $r 'The game is still loading.') -and (Says $r 'Director is ready.'))

  # What waiting does not mend is not waited for.
  Answer 'status' '{"ok":true,"running":true,"access":true,"game":false,"loading":false,"supported":false,"build":"unknown","why":"This program runs the game in a new way."}'
  $r = Play 'launcher'
  Check "the menu does not wait for a game that is a program of its own: $($r.said)" ($r.code -ne 0 -and (Says $r 'This program runs the game in a new way.') -and -not (Says $r 'still loading'))
  Answer 'status' '{"ok":true,"running":false,"several":true,"loading":false,"why":"Tequila runs as administrator."}'
  $r = Play 'launcher'
  Check "the menu does not wait for what Windows closes: $($r.said)" ($r.code -ne 0 -and (Says $r 'Tequila runs as administrator.') -and -not (Says $r 'not running yet'))
  Answer 'status' '{"ok":true,"running":true,"access":true,"game":true,"supported":false,"build":"unknown","why":"This version of the game is not one Director knows."}'
  $r = Play 'launcher'
  Check "the menu does not wait for another build: $($r.said)" ($r.code -ne 0 -and (Says $r 'This version of the game is not one Director knows.') -and -not (Says $r 'when you can move'))

  # A part of a diagnostic that hangs in Windows: the window does not wait for it, whatever is done next.
  $facts = Join-Path $place 'scripts\report-facts.ps1'
  $own = [IO.File]::ReadAllText($facts), [IO.File]::ReadAllText($update)
  [IO.File]::WriteAllText($facts, "$($own[0])`r`nfunction Start-Gta6Report { Receive-Gta6Part (Start-Gta6Part 1 { [Threading.Thread]::Sleep(40000) }); Write-Host 'It is saved.' }`r`n")
  function Ends([string]$name, [string]$verb, [string[]]$keys, [int]$code, [string]$text) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $r = Play $verb $keys
    Check "after a part that hangs, $name`: $([int]$clock.Elapsed.TotalSeconds) s, $($r.code), $($r.said)" ($clock.Elapsed.TotalSeconds -lt 25 -and $r.code -eq $code -and (Says $r 'It is saved.') -and (Says $r $text))
  }
  try {
    Ends 'the diagnostic alone' 'ask-diagnostic' '' 0 'It is saved.'
    Ends 'the diagnostic for the editor' 'diagnostic' '' 0 'It is saved.'
    Ends '[Q]' 'launcher' @('d', 'q') 0 'It is saved.'
    Ends '[Enter] with another build' 'launcher' @('d', '') 1 'This version of the game is not one Director knows.'
    Answer 'status' '{"ok":true,"running":true,"access":true,"game":true,"supported":true,"build":"1.0","loaded":true,"pipe":true}'
    Ends '[Enter]' 'launcher' @('d', '') 0 'Director is ready.'
    Ends '[S]' 'launcher' @('d', 's') 0 'Director is ready.'
    Answer 'cmd' '{"ok":true,"on":true,"recording":true}'
    Ends 'a recording that runs' 'launcher' @('d', '') 1 'Finish your recording'
    [IO.File]::WriteAllText($update, "$($own[1])`r`nfunction Get-Gta6Update { `$script:Gta6News = @(); [version]'0.2.2' }`r`nfunction Update-Gta6Download { Write-Host 'It is updated.' }`r`n")
    Ends '[U]' 'launcher' @('d', 'u', 'q') 0 'It is updated.'
  } finally { [IO.File]::WriteAllText($facts, $own[0]); [IO.File]::WriteAllText($update, $own[1]) }
} finally {
  $env:GTA6D_RELEASES = $before
  $env:GTA6D_HOME = $beforeHome
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL launcher_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS launcher_tests ($script:checks checks)"
exit 0

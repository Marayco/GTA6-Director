# The report for a bug (scripts\report.ps1): what is in the zip, what is taken out of it, and that it is made as well when
# the game stands still or Director's own program is gone. gta6d is a stand-in; films and settings are made up.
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
Add-Type -AssemblyName System.IO.Compression.FileSystem

$scratch = Join-Path ([IO.Path]::GetTempPath()) "gta6-reports-$PID"
$place = Join-Path $scratch ('my [ga' + [char]0x00EF + 'mes]')
$home6 = Join-Path $scratch 'home [of] films'
$beforeHome = $env:GTA6D_HOME
$beforeReleases = $env:GTA6D_RELEASES
try {
  foreach ($d in 'program\tool', 'program\plugin', 'program\live', 'scripts') { [IO.Directory]::CreateDirectory((Join-Path $place $d)) | Out-Null }
  foreach ($d in 'Films\Night movement', 'Films\Project', 'Movement') { [IO.Directory]::CreateDirectory((Join-Path $home6 $d)) | Out-Null }
  $env:GTA6D_HOME = $home6
  $env:GTA6D_RELEASES = 'nowhere'   # GitHub is not asked for a newer version here
  foreach ($f in 'gta6.ps1', 'common.ps1', 'update.ps1', 'report.ps1', 'report-facts.ps1') { [IO.File]::Copy((Join-Path $root "scripts\$f"), (Join-Path $place "scripts\$f")) }
  [IO.File]::WriteAllText((Join-Path $place 'program\version.txt'), "1.2.3`r`n")
  [IO.File]::WriteAllText((Join-Path $place 'program\plugin\gta6director.dll'), 'a stand-in')
  $exe = Join-Path $place 'program\tool\gta6d.exe'
  $made = Join-Path $scratch 'stand-in.exe'   # the compiler takes no brackets in a path
  Add-Type -OutputType ConsoleApplication -OutputAssembly $made -TypeDefinition @'
using System;
public static class StandIn {
  public static int Main(string[] args) {
    if (Environment.GetEnvironmentVariable("GTA6D_STANDS") == "1") System.Threading.Thread.Sleep(60000);
    string asked = string.Join(" ", args), answers = Environment.GetEnvironmentVariable("GTA6D_ANSWERS");
    string own = answers == null ? null : System.IO.Path.Combine(answers, asked.Replace(' ', '-') + ".json");
    if (own != null && System.IO.File.Exists(own)) { Console.WriteLine(System.IO.File.ReadAllText(own)); return 0; }
    Console.WriteLine(args[0] == "status" ? "{\"ok\":true,\"running\":true,\"pid\":0,\"host\":\"Tequila\",\"build\":\"1.0\",\"loaded\":true,\"pipe\":true}" : "{\"ok\":true,\"asked\":\"" + asked + "\"}");
    return 0;
  }
}
'@
  [IO.File]::Copy($made, $exe)
  $utf8 = New-Object Text.UTF8Encoding $false
  $user = Split-Path $env:USERPROFILE -Leaf
  $log = Join-Path $place 'program\live\gta6director.log'
  [IO.File]::WriteAllText($log, ("an early line`r`n" + ('x' * 120 + "`r`n") * 60000 + "film: opened $env:USERPROFILE\Documents\Night.gta6film`r`nC:\Users\Some One\x on $env:COMPUTERNAME, some.one@example.com`r`nC:/Users/$user/OneDrive - A Company/y`r`nthe last line`r`n"), $utf8)
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), "{`"folder`": `"C:\\Users\\$user\\Videos`"}", $utf8)
  $small = '00000000000000aa'
  $large = '00000000000000bb'
  [IO.File]::WriteAllText((Join-Path $home6 'Films\Night.gta6film'), "{`"file`": `"$small`", `"x`": {`"file`": `"$large`"}, `"y`": {`"file`": `"00000000000000cc`"}, `"lut`": `"C:\\Users\\$user\\a.cube`"}", $utf8)
  [IO.File]::WriteAllText((Join-Path $home6 'Films\Project\Day.gta6film'), '{}', $utf8)
  (Get-Item -LiteralPath (Join-Path $home6 'Films\Project\Day.gta6film')).LastWriteTime = (Get-Date).AddHours(-1)
  [IO.File]::WriteAllText((Join-Path $home6 'Movement\00000000000000aa.g6move'), 'a small recording')
  $noise = New-Object byte[] 12000000
  (New-Object Random 1).NextBytes($noise)
  [IO.File]::WriteAllBytes((Join-Path $home6 "Films\Night movement\$large.g6move"), $noise)

  $script:to = Join-Path $home6 'Diagnostics'
  # What the menu or a command says, and the zip it made: its entries with their texts.
  function Report([string[]]$words, [string[]]$keys = @(''), [string]$start) {
    $folder = $script:to
    if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
      if ($start) { $said = ($keys | & (Join-Path $place $start) @words 2>&1 | ForEach-Object { "$_" }) -join ' ' }
      else { $said = ($keys | & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $place 'scripts\gta6.ps1') @words 2>&1 | ForEach-Object { "$_" }) -join ' ' }
    }
    finally { $ErrorActionPreference = $old }
    $code = $LASTEXITCODE
    $has = @{}
    $zips = @(Get-ChildItem -LiteralPath $folder -File -ErrorAction SilentlyContinue)
    if ($zips.Count -eq 1) {
      $open = [IO.Compression.ZipFile]::OpenRead($zips[0].FullName)
      try {
        foreach ($entry in $open.Entries) {
          $reader = New-Object IO.StreamReader $entry.Open(), $utf8
          $has[$entry.FullName] = $reader.ReadToEnd()
          $reader.Dispose()
        }
      } finally { $open.Dispose() }
    }
    [pscustomobject]@{ code = $code; said = ($said -replace '\s+', ' '); zips = $zips; has = $has }
  }

  $r = Report @('launcher') @('d', 'the car lost its paint', '9', '1', 'q')
  Check "the menu makes one zip and goes on: $($r.said)" ($r.code -eq 0 -and $r.zips.Count -eq 1 -and $r.said -match 'The diagnostic is saved' -and $r.zips[0].Name -like 'GTA6 Director diagnostic *.zip')
  Check 'what the person wrote, the version and the game are in it' ($r.has['report.txt'] -match 'the car lost its paint' -and $r.has['report.txt'] -match '1\.2\.3, zip download' -and $r.has['report.txt'] -match 'Tequila 1\.0, Director answers')
  Check 'what this PC is' ($r.has['report.txt'] -match 'Windows  +\S' -and $r.has['report.txt'] -match 'Memory  +\d')
  Check 'Director is asked, and only asked' ($r.has['now.txt'] -match 'cmd film state' -and $r.has['now.txt'] -match 'cmd tick state')
  Check 'the end of the log, not all of it' ($r.has['log/gta6director.log'] -match 'the last line' -and $r.has['log/gta6director.log'] -notmatch 'an early line')
  Check 'the settings' ($r.has['settings/settings.json'] -match 'Videos')
  Check 'the film that was picked, and only that' ($r.has.ContainsKey('film/Night.gta6film') -and -not $r.has.ContainsKey('film/Day.gta6film'))
  Check "its recording, without what is too large to send: $($r.has['report.txt'] -split 'Left out' | Select-Object -Last 1) $($r.has.Keys -join ', ')" ($r.has["film/movement/$small.g6move"] -eq 'a small recording' -and -not $r.has.ContainsKey("film/movement/$large.g6move") -and $r.has['report.txt'] -match "Left out[\s\S]*$large\.g6move: no room left")
  Check 'a zip that can be sent' ($r.zips[0].Length -lt 9MB)
  $all = $r.has.Values -join "`n"
  Check 'no user name, PC name, other person, company or mail address' ($all -notmatch [regex]::Escape($user) -and $all -notmatch "\b$([regex]::Escape($env:COMPUTERNAME))\b" -and $all -notmatch 'Some One|A Company|example\.com')
  Check 'the film itself is as it was' ([IO.File]::ReadAllText((Join-Path $home6 'Films\Night.gta6film')) -match [regex]::Escape($user))

  $held = [IO.File]::Open($log, 'Open', 'Write', 'Read')   # as the plugin holds it
  try { $r = Report @('launcher') @('r', '', '', 'q') } finally { $held.Dispose() }
  Check "a log that is being written, no words and no film: $($r.said) $($r.has.Keys -join ', ')" ($r.zips.Count -eq 1 -and $r.has['log/gta6director.log'] -match 'the last line' -and -not @($r.has.Keys -like 'film/*').Count)

  # As the editor asks for it (src/plugin/diagnostic.cpp): the file by its name, and the open film with it.
  [IO.File]::WriteAllText((Join-Path $home6 'kept-film.json'), '{"open": "now"}')
  $script:to = Join-Path $home6 ('B' + [char]0x00FC + 'cher [x]')
  $named = Join-Path $script:to 'GTA6 Director diagnostic now.zip'
  $r = Report @('diagnostic', $named)
  Check "the editor's own: $($r.said) $($r.has.Keys -join ', ')" ($r.code -eq 0 -and $r.zips.Count -eq 1 -and $r.zips[0].FullName -eq $named -and $r.has['film/kept-film.json'] -match 'now')

  Check "it says when that film was written: $($r.has['report.txt'] -split "`n" -match '^Film')" ($r.has['report.txt'] -match "Film +kept-film\.json, written $(Get-Date -Format 'yyyy-MM-dd') \d\d:\d\d:\d\d,")

  # The film as it stands in the editor, which the plugin writes into a folder of its own: that one, and the folder goes.
  $given = Join-Path ([IO.Path]::GetTempPath()) "gta6-report-film-$PID-1"
  [IO.Directory]::CreateDirectory($given) | Out-Null
  $open = Join-Path $given 'open-film.gta6film'
  [IO.File]::WriteAllText($open, "{`"open`": `"later`", `"file`": `"$small`"}")
  $r = Report @('diagnostic', $named, $open)
  Check "the film given with it: $($r.said) $($r.has.Keys -join ', ')" ($r.zips.Count -eq 1 -and $r.has['film/open-film.gta6film'] -match 'later' -and -not $r.has.ContainsKey('film/kept-film.json') -and $r.has.ContainsKey("film/movement/$small.g6move"))
  Check 'which is said to be the one in the editor' ($r.has['report.txt'] -match 'Film +open-film\.gta6film, as it is in the editor, written \d{4}-\d\d-\d\d \d\d:\d\d:\d\d, 1 recorded')
  Check 'its folder is gone' (-not (Test-Path -LiteralPath $given))
  $mine = Join-Path $home6 'mine.gta6film'
  [IO.File]::WriteAllText($mine, '{"mine": 1}')
  $r = Report @('diagnostic', $named, $mine)
  Check 'a film from anywhere else stays where it is' ($r.has['film/mine.gta6film'] -match 'mine' -and (Test-Path -LiteralPath $mine))

  # A kept film that could not be opened is not the one that is open.
  [IO.File]::Delete((Join-Path $home6 'kept-film.json'))
  [IO.File]::WriteAllText((Join-Path $home6 'kept-film-unread-2026-12-24.json'), 'not a film')
  $r = Report @('diagnostic', $named)
  Check "one that could not be opened: $($r.has.Keys -join ', ')" ($r.zips.Count -eq 1 -and -not @($r.has.Keys -like 'film/*').Count)

  # A film with much recorded movement: it is packed once, with as many of its files as fit.
  $many = 1..30 | ForEach-Object { '{0:x16}' -f $_ }
  $part = New-Object byte[] 1000000
  foreach ($id in $many) { (New-Object Random ([int]"0x$id")).NextBytes($part); [IO.File]::WriteAllBytes((Join-Path $home6 "Movement\$id.g6move"), $part) }
  [IO.File]::WriteAllText((Join-Path $home6 'kept-film.json'), ('[' + (($many | ForEach-Object { '{"file": "' + $_ + '"}' }) -join ',') + ']'))
  [IO.File]::WriteAllText((Join-Path $home6 "Movement\$($many[0]).g6move"), 'the smallest')
  $held = [IO.File]::Open((Join-Path $home6 "Movement\$($many[0]).g6move"), 'Open', 'ReadWrite', 'None')
  $clock = [Diagnostics.Stopwatch]::StartNew()
  try { $r = Report @('diagnostic', $named) } finally { $held.Dispose() }
  $fits = @($r.has.Keys -like 'film/movement/*').Count
  Check "a long film: $fits files in $([int]$clock.Elapsed.TotalSeconds) s, $($r.zips[0].Length) bytes" ($r.zips.Count -eq 1 -and $fits -ge 7 -and $r.zips[0].Length -le 9MB -and $clock.Elapsed.TotalSeconds -lt 25)
  Check "and the rest is named: $($r.has['report.txt'] -split 'Left out' | Select-Object -Last 1)" ([regex]::Matches($r.has['report.txt'], 'g6move: no room left').Count -eq 29 - $fits -and $r.has['report.txt'] -match ", $fits recorded movement")
  Check 'so is one that cannot be read' ($r.has['report.txt'] -match "$($many[0])\.g6move: (?!no room left)\S")

  $chosen = Join-Path $home6 'My bugs'
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = $chosen } | ConvertTo-Json), $utf8)
  $script:to = $chosen
  $r = Report @('diagnostic')
  Check "the folder chosen in the editor: $($r.said)" ($r.zips.Count -eq 1 -and -not @($r.has.Keys -like 'film/*').Count)
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = '?:\gone' } | ConvertTo-Json), $utf8)
  $script:to = Join-Path $home6 'Diagnostics'
  $r = Report @('report')
  Check "one that is not there any more, and the command's old name: $($r.said)" ($r.zips.Count -eq 1)

  # A folder that is there and takes no files (nobody may make one in it).
  $shut = Join-Path $home6 'Shut'
  [IO.Directory]::CreateDirectory($shut) | Out-Null
  & icacls.exe $shut /deny '*S-1-1-0:(WD)' | Out-Null
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = $shut } | ConvertTo-Json), $utf8)
  try { $r = Report @('diagnostic') } finally { & icacls.exe $shut /remove:d '*S-1-1-0' | Out-Null }
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), '{}')
  Check "one nothing can be written to: $($r.said)" ($r.code -eq 0 -and $r.zips.Count -eq 1)

  # The download in a folder that is closed for writing runs from a copy, and the editor finds the launcher's scripts
  # beside that one: two folders above the plugin's own.
  $shutPlace = Join-Path $scratch 'closed'
  Copy-Item -LiteralPath $place -Destination $shutPlace -Recurse
  Remove-Item -LiteralPath (Join-Path $shutPlace 'program\live') -Recurse -Force
  [IO.File]::WriteAllText((Join-Path $shutPlace 'program\live'), '')
  $beforeData = $env:LOCALAPPDATA
  $env:LOCALAPPDATA = Join-Path $scratch 'app data'
  try {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $shutPlace 'scripts\gta6.ps1') status | Out-Null
    $copied = Join-Path $env:LOCALAPPDATA 'GTA6 Director'
    Check 'the copy has the scripts' (-not @('gta6.ps1', 'common.ps1', 'update.ps1', 'report.ps1', 'report-facts.ps1' | Where-Object { -not (Test-Path -LiteralPath (Join-Path $copied "scripts\$_")) }).Count)
    [IO.Directory]::CreateDirectory((Join-Path $copied 'program\live')) | Out-Null
    [IO.File]::WriteAllText((Join-Path $copied 'program\live\gta6director.log'), 'the log of the copy')
    $there = $place
    $place = $copied
    try { $r = Report @('diagnostic') } finally { $place = $there }
    Check "and they make the zip: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['log/gta6director.log'] -match 'the log of the copy' -and $r.has['report.txt'] -match '1\.2\.3, zip download')
  } finally { $env:LOCALAPPDATA = $beforeData }

  # The file beside the launcher does what D does, and its window stays open.
  $script:to = Join-Path $home6 'Diagnostics'
  [IO.File]::Copy((Join-Path $root 'Save diagnostic.cmd'), (Join-Path $place 'Save diagnostic.cmd'))
  $r = Report @() @('it froze', '', '') 'Save diagnostic.cmd'
  Check "the file to double-click: $($r.said)" ($r.code -eq 0 -and $r.zips.Count -eq 1 -and $r.said -match 'The diagnostic is saved.*Press any key' -and $r.has['report.txt'] -match 'it froze')
  $alone = Join-Path $scratch 'alone'
  [IO.Directory]::CreateDirectory($alone) | Out-Null
  [IO.File]::Copy((Join-Path $root 'Save diagnostic.cmd'), (Join-Path $alone 'Save diagnostic.cmd'))
  $said = ('' | & (Join-Path $alone 'Save diagnostic.cmd') 2>&1) -join ' '
  Check "alone it says to unpack the zip: $said" ($LASTEXITCODE -ne 0 -and $said -match 'Unpack the whole zip')

  # Whether the last session ended by a crash. What Windows wrote down is made up here.
  & {
    . (Join-Path $root 'scripts\common.ps1')
    . (Join-Path $root 'scripts\report.ps1')
    $live = Join-Path $scratch 'ended'
    [IO.Directory]::CreateDirectory((Join-Path $live 'live')) | Out-Null
    $end = (Get-Date).AddHours(-2)
    $script:ended = @()
    function Get-Gta6Endings([DateTime]$since) { $script:ended | Where-Object { $_.time -ge $since } }
    function New-Ending([string]$name = 'vodka.exe', [int]$id = 4242, $started = $end.AddHours(-1), $time = $end.AddSeconds(1), [switch]$Hang) { [pscustomobject]@{ name = $name; pid = $id; started = $started; time = $time; hang = [bool]$Hang } }
    function Set-Log([string]$last = 'film: saved', $when = $end) {
      [IO.File]::WriteAllText((Join-Path $live 'live\gta6director.log'), "2026-01-01T10:00:00.000 [pid 1] loaded`r`n$($when.ToString('yyyy-MM-ddTHH:mm:ss.fff')) [pid 4242] $last`r`n")
    }
    function Clear-Zips { foreach ($f in 'Diagnostics', 'Reports') { Remove-Item -LiteralPath (Join-Path $home6 $f) -Recurse -Force -ErrorAction SilentlyContinue } }
    function Set-Zip([string]$name, $when) {
      $path = Join-Path $home6 $name
      [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
      [IO.File]::WriteAllText($path, 'a zip')
      [IO.File]::SetLastWriteTime($path, $when)
    }
    function Ended { [bool](Test-Gta6EndedBadly $live) }
    Clear-Zips
    Check 'no log: nothing is said' (-not (Ended))
    Set-Log
    Check 'a normal close or a killed launcher: nothing is said' (-not (Ended))
    $script:ended = @(New-Ending)
    Check 'a crash' (Ended)
    $script:ended = @(New-Ending -Hang -time $end.AddMinutes(20))
    Check 'a freeze that Windows closed later' (Ended)
    $script:ended = @(New-Ending 'Vodka.exe')
    Check 'its name in other letters' (Ended)
    $script:ended = @(New-Ending 'notepad.exe')
    Check 'another program' (-not (Ended))
    $script:ended = @(New-Ending -id 4243)
    Check 'the game crashed in a session without Director' (-not (Ended))
    $script:ended = @(New-Ending -started $end.AddMinutes(5) -time $end.AddMinutes(9))
    Check 'a later program with the same number' (-not (Ended))
    $script:ended = @(New-Ending)
    Set-Log 'unloading on request'
    Check 'Director was out before' (-not (Ended))
    Set-Log
    Set-Zip 'Diagnostics\GTA6 Director diagnostic 1.zip' $end.AddMinutes(-5)
    Check 'a diagnostic from before the crash' (Ended)
    Set-Zip 'Diagnostics\GTA6 Director diagnostic 2.zip' $end.AddMinutes(5)
    Check 'one that was saved since' (-not (Ended))
    Clear-Zips
    Set-Zip 'Reports\GTA6 Director report 1.zip' $end.AddMinutes(5)
    Check 'a report of 0.2.1' (-not (Ended))
    Clear-Zips
    [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = (Join-Path $home6 'My bugs') } | ConvertTo-Json), $utf8)
    Set-Zip 'My bugs\GTA6 Director diagnostic 3.zip' $end.AddMinutes(5)
    Check 'one in the chosen folder' (-not (Ended))
    [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), '{}')
    Check 'which is not looked at any more' (Ended)
    $script:ended = @(New-Ending -Hang -time $end.AddMinutes(20))
    Set-Zip 'Diagnostics\GTA6 Director diagnostic 4.zip' $end.AddMinutes(10)
    Check 'one saved while it stood still' (-not (Ended))
    Clear-Zips
    $old = (Get-Date).AddDays(-4)
    Set-Log -when $old
    $script:ended = @(New-Ending -started $old.AddHours(-1) -time $old.AddSeconds(1))
    Check 'too long ago for the diagnostic to have it' (-not (Ended))
    [IO.File]::WriteAllText((Join-Path $live 'live\gta6director.log'), 'no line with a time')
    Check 'a log that cannot be read' (-not (Ended))
  }
  # What the zip says of the setup and of what does not work, from answers and a log made up here.
  $answers = Join-Path $scratch 'answers'
  $hostFolder = Join-Path $scratch 'host [of] game'
  foreach ($d in $answers, (Join-Path $hostFolder 'plugins')) { [IO.Directory]::CreateDirectory($d) | Out-Null }
  [IO.File]::Copy($made, (Join-Path $hostFolder 'tequila.exe'))
  [IO.File]::Copy($made, (Join-Path $hostFolder 'dxgi.dll'))
  [IO.File]::WriteAllText((Join-Path $hostFolder 'plugins\another mod.asi'), 'nothing')
  [IO.File]::WriteAllText((Join-Path $hostFolder 'plugins\readme.txt'), 'a secret of the other mod')
  [IO.File]::WriteAllText((Join-Path $hostFolder 'CHANGELOG.md'), "# Changes`n`n## Unreleased`n`n## [3.4.5] - 2026-12-20`n`n## 3.4.4`n", $utf8)
  $status = @{ ok = $true; running = $true; pid = 0; exe = (Join-Path $hostFolder 'tequila.exe'); host = 'Tequila'; build = '1.0'; loaded = $true; pipe = $true; title = 'TEQUILA 51 fps 19.6 ms/frame' }
  $health = @{
    ok = $true
    parts = @(
      @{ part = 'natives'; state = 'works'; why = '6000 bound' },
      @{ part = 'skeleton pose'; state = 'off'; why = 'the routines are not as they are known'; routines = @(@{ name = 'pose'; at = 'game+0x4DA5740'; bytes = 'E9 01 02 03 04 90'; leads_to = 'another mod.asi' }) },
      @{ part = 'faces'; state = 'not tried yet' },
      @{ part = 'steering'; state = 'not tried yet'; routines = @(@{ name = 'steer bias'; at = 'game+0x4A9C210'; bytes = 'E9 05'; leads_to = 'no module' }) })
    switched_off = 'overlays'
    world = @{ people_and_traffic = 'held back'; by = 'a recording brought the street in'; parked_cars = 'left there'; hour = 21.5; clock_runs = $false; weather = 'Cloudy'; wetness = 0.25 }
    camera = @{ on = $true; recording = $false }
    scripts_run = $true
    ticks_per_second = 50.5
  }
  function Answer([string]$name, $what) { [IO.File]::WriteAllText((Join-Path $answers "$name.json"), ($what | ConvertTo-Json -Depth 8 -Compress), $utf8) }
  Answer 'status' $status
  Answer 'cmd-health' $health
  Answer 'defaults' @{ ok = $true; settings = @{ accent = '#FFB224'; hold_people = $false; interface_size = 1; keys = @{ pause = @('N', '') }; export = @{ fps = 0; height = 0 } } }
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), '{"accent": "#FFB224", "hold_people": true, "interface_size": 1.0000001, "keys": {"pause": ["P", ""]}, "export": {"fps": 60, "height": 0}, "panels": {"timeline": 266}}', $utf8)
  $story = @'
2026-12-26T10:00:00.000 [pid 100] loaded 0.2.0 in tequila.exe: game image.dll, build Xbox Series 1.0.2.1, base 0x7FF000000000
2026-12-26T10:00:00.001 [pid 100] in the game: early.asi
2026-12-26T10:01:00.000 [pid 100] take started
2026-12-26T10:01:10.000 [pid 100] take: Recording 9 kept
2026-12-26T10:02:00.000 [pid 100] unloading on request
2026-12-26T11:00:00.000 [pid 200] loaded 0.2.1 in tequila.exe: game image.dll, build Xbox Series 1.0.2.1, base 0x7FF000000000
2026-12-26T11:00:00.001 [pid 200] host: HOSTEXE
2026-12-26T11:00:00.001 [pid 200] in the game: tequila-core.dll, another mod.asi
2026-12-26T11:01:00.000 [pid 200] take started
2026-12-26T11:01:00.010 [pid 200] poser: the game's skeleton routines are not where 1.0.2.1 has them
2026-12-26T11:01:00.020 [pid 200] movement: not taken: it needs game build 1.0.2.1, with no other mod on its skeletons
2026-12-26T11:01:05.000 [pid 200] record: a shot 3.10 s in, weapon 0x0000AAAA, aimed at nothing, the line met nothing
2026-12-26T11:01:34.000 [pid 200] movement: 0 tracks, 0 samples, 0.0 MB in 0.0 s; 0 read off the skeleton
2026-12-26T11:01:34.010 [pid 200] recording: Cypher is the film's vehicle 3, Recording 1 from frame 0: 1020 samples, 34.0 s, its origin 0.39 m over the ground; 0 other vehicles, the actor rides 1 times
2026-12-26T11:01:34.020 [pid 200] recording: 2 of the 3 people and vehicles followed around came into the film
2026-12-26T11:01:34.021 [pid 200] population: the city's people and traffic held back
2026-12-26T11:01:34.030 [pid 200] take ended: 34.0 s, 1020 ticks, 1020 of the character, 1020 of a vehicle, 3 others around; on the timeline
2026-12-26T11:01:34.031 [pid 200]   person 0x01: 386 samples from 0.0 s to 11.1 s, 13.9 m
2026-12-26T11:01:34.031 [pid 200]   vehicle 0x02 with a driver: 386 samples from 0.0 s to 11.1 s, 138.9 m
2026-12-26T11:01:34.031 [pid 200]   vehicle 0x03: 386 samples from 0.0 s to 11.1 s, 0.0 m
2026-12-26T11:01:40.000 [pid 200] take: Recording 1 kept
2026-12-26T11:02:00.000 [pid 200] take started
2026-12-26T11:02:10.000 [pid 200] movement: 3 tracks, 900 samples, 2.0 MB in 10.0 s; 0 read off the skeleton
2026-12-26T11:02:10.010 [pid 200] take ended: 10.0 s, 500 ticks, 500 of the character, 0 of a vehicle, 0 others around; on the timeline
2026-12-26T11:02:12.000 [pid 200] take: Recording 2 discarded, the playhead back at frame 0
2026-12-26T11:03:00.000 [pid 200] pass: notice: The recording is in the film.
2026-12-26T11:04:00.000 [pid 200] tick: the camera faulted (0xC0000005)
2026-12-26T11:05:00.000 [pid 200] tick: the camera faulted (0xC0000005)
'@ -replace 'HOSTEXE', (Join-Path $hostFolder 'tequila.exe')
  [IO.File]::WriteAllText($log, ($story -replace "`r?`n", "`r`n") + "`r`nhalf a li", $utf8)
  $env:GTA6D_ANSWERS = $answers
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $r = Report @('report')
  $t = $r.has['report.txt'] -replace '\s+', ' '
  Check "in $($clock.Elapsed.TotalSeconds) s: $($r.said)" ($r.zips.Count -eq 1 -and $clock.Elapsed.TotalSeconds -lt 20)
  Check "the summary is above this PC: $($r.has['report.txt'])" ($t.IndexOf('Not working') -gt 0 -and $t.IndexOf('Not working') -lt $t.IndexOf('Processor') -and $t.IndexOf('Recordings') -lt $t.IndexOf('Not working'))
  Check 'the game starts, each with its version and end' ($t -match '10:00 Director 0\.2\.0, [^.]*taken out' -and $t -match '11:00 Director 0\.2\.1')
  Check 'a recording in a vehicle' ($t -match '11:01 34\.0 s, in a vehicle \(Cypher\); 1 person and 2 vehicles around, 2 of 3 came into the film; no body movement: it needs game build 1\.0\.2\.1[^!]*1 shot; 30 frames a second; kept')
  Check 'a recording on foot' ($t -match '11:02 10\.0 s, on foot; nobody around; body movement of 3; no shots; 50 frames a second; discarded')
  Check 'a recording without an end' ($t -match '10:01 [^!]*has no end in the log')
  Check 'faults, once each' ($t -match 'the camera faulted \(0xC0000005\), 2 times')
  Check 'frames per second' ($t -match '51 frames a second')
  Check 'what is off, why, and who has the routine' ($t -match 'skeleton pose: the routines are not as they are known' -and $t -match 'pose at game\+0x4DA5740 begins with E9 01 02 03 04 90, a jump into another mod\.asi')
  Check 'what will be off when it is tried, and what is switched off' ($t -match 'steering: not tried yet[^!]*no module' -and $t -match 'Switched off by the person: overlays' -and $t -notmatch 'faces: ')
  Check 'the host' ($t -match 'Tequila \(tequila\.exe\)' -and $t -match '3\.4\.5' -and $t -match '\d+ bytes, made \d{4}-\d\d-\d\d' -and $t -match '[0-9a-f]{64}')
  Check 'libraries beside it, by name' ($t -match 'dxgi\.dll[^!]*in place of Windows' -and $t -match 'plugins\\another mod\.asi' -and ($r.has.Values -join '') -notmatch 'a secret of')
  Check 'the world' ($t -match 'People and traffic held back: a recording brought the street in' -and $t -match '21:30' -and $t -match 'Cloudy')
  Check 'the camera' ($t -match "Editor's camera on")
  Check 'settings that were changed, and only those' ($t -match 'hold_people = true' -and $t -match 'export\.fps = 60' -and $t -match 'keys\.pause = \["P",""\]' -and $t -notmatch 'accent =|interface_size =|panels|export\.height =')
  Check 'notices with their time' ($t -match '11:03:00 The recording is in the film\.')

  # What Windows writes down of a crash, and the options of a program, read by themselves.
  . (Join-Path $root 'scripts\report-facts.ps1')
  Check 'a process by its number and as Windows once wrote it' ((ConvertTo-Gta6ProcessId 39328) -eq 39328 -and (ConvertTo-Gta6ProcessId '8b30') -eq 35632 -and (ConvertTo-Gta6ProcessId '0x8B30') -eq 35632 -and (ConvertTo-Gta6ProcessId 'x') -eq 0)
  $began = [pscustomobject]@{ at = [DateTime]'2026-12-26 15:29:30'; last = [DateTime]'2026-12-26 15:29:33'; id = 35632; refused = ''; fatal = ''; out = $false; closed = $false }
  $crash = [pscustomobject]@{ at = [DateTime]'2026-12-26 15:29:35'; hang = $false; id = 35632; module = 'image.dll'; code = '0x80000003' }
  Check 'a crash and its game start' ((Get-Gta6HowItEnded $began @($crash) $null) -eq '3 s: crashed in image.dll, 0x80000003')
  $crash.id = 1
  Check 'the crash of another one' ((Get-Gta6HowItEnded $began @($crash) $null) -notmatch 'crashed')
  $options = @(Get-Gta6Options '"C:\Some One\tequila.exe" --game "C:\Users\Some One\Games\image.exe" --width=1920 -fps 120 --user someone --token=abc /session 12 0123456789abcdef0123456789 --vsync') -join ' '
  Check "options without what is private: $options" ($options -eq '--game (a path)\image.exe --width=1920 -fps 120 --user (left out) --token=(left out) /session (left out) (left out) --vsync')

  # The game is gone, as after a crash: the same from the log.
  Answer 'status' @{ ok = $true; running = $false; why = 'no game is open' }
  $r = Report @('report')
  $t = $r.has['report.txt'] -replace '\s+', ' '
  Check "without the game: $($r.has['report.txt'])" ($t -match '3\.4\.5' -and $t -match 'dxgi\.dll' -and $t -match 'held back' -and $t -match "Not working[^!]*skeleton routines are not where" -and $t -match 'another mod\.asi')
  Check 'nothing old for something new' ($t -notmatch 'early\.asi')
  # A plugin that does not know the question.
  Answer 'status' $status
  Answer 'cmd-health' @{ ok = $false; error = 'unknown command: health' }
  $r = Report @('report')
  $t = $r.has['report.txt'] -replace '\s+', ' '
  Check 'an older plugin' ($r.zips.Count -eq 1 -and $t -match "Not working[^!]*skeleton routines are not where")
  # Any text where the log is.
  [IO.File]::WriteAllText($log, "2026-99-99T99:99:99.000 [pid 1] loaded  in : game`r`n2026-12-26T11:01:34.030 [pid 99999999999999] take ended: x`r`n[pid ] take started`r`n", $utf8)
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), 'not a setting', $utf8)
  $r = Report @('report')
  Check "a damaged log and settings: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['report.txt'] -match 'Processor')
  [IO.File]::WriteAllText($log, "the last line`r`n", $utf8)
  $env:GTA6D_ANSWERS = $null

  $env:GTA6D_STANDS = '1'
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $r = Report @('report')
  $env:GTA6D_STANDS = $null
  Check "no answer from the game: after $($clock.Elapsed.TotalSeconds) s: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['now.txt'] -match 'no answer' -and $clock.Elapsed.TotalSeconds -lt 20)

  [IO.File]::Delete($exe)
  $r = Report @('report')
  Check "a file an antivirus took: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['report.txt'] -match 'gta6d\.exe  MISSING' -and $r.has['log/gta6director.log'] -match 'the last line')
  Check 'nothing is left behind' (-not (Get-ChildItem ([IO.Path]::GetTempPath()) -Directory -Filter 'gta6-report-*' | Where-Object { $_.CreationTime -gt (Get-Date).AddMinutes(-1) }))
} finally {
  $env:GTA6D_HOME = $beforeHome
  $env:GTA6D_RELEASES = $beforeReleases
  $env:GTA6D_STANDS = $null
  $env:GTA6D_ANSWERS = $null
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL report_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS report_tests ($script:checks checks)"
exit 0

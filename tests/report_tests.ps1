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
    if (asked == Environment.GetEnvironmentVariable("GTA6D_STANDS_AT")) System.Threading.Thread.Sleep(60000);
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
  Check 'Director is asked, and only asked' ($r.has['now.txt'] -match 'cmd film state' -and $r.has['now.txt'] -match 'cmd hud state' -and $r.has['now.txt'] -match 'cmd tick state' -and $r.has['now.txt'] -match 'cmd insides state')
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
    memory = '12.2 GB private, 9.0 GB of 11.5 GB on the graphics card'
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
2026-12-26T11:06:00.000 [pid 200] hang: the game stands still for 8 s: no script ran, and its window does not answer
2026-12-26T11:06:00.001 [pid 200] hang:   #0 ntdll.dll+0x1234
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
  Check 'the memory the game holds' ($t -match "Game's memory 12\.2 GB private, 9\.0 GB of 11\.5 GB on the graphics card")
  Check 'what is off, why, and who has the routine' ($t -match 'skeleton pose: the routines are not as they are known' -and $t -match 'pose at game\+0x4DA5740 begins with E9 01 02 03 04 90, a jump into another mod\.asi')
  Check 'what will be off when it is tried, and what is switched off' ($t -match 'steering: not tried yet[^!]*no module' -and $t -match 'Switched off by the person: overlays' -and $t -notmatch 'faces: ')
  Check 'the host' ($t -match 'Tequila \(tequila\.exe\)' -and $t -match '3\.4\.5' -and $t -match '\d+ bytes, made \d{4}-\d\d-\d\d' -and $t -match '[0-9a-f]{64}')
  Check 'libraries beside it, by name' ($t -match 'dxgi\.dll[^!]*in place of Windows' -and $t -match 'plugins\\another mod\.asi' -and ($r.has.Values -join '') -notmatch 'a secret of')
  Check 'the world' ($t -match 'People and traffic held back: a recording brought the street in' -and $t -match '21:30' -and $t -match 'Cloudy')
  Check 'the camera' ($t -match "Editor's camera on")
  Check 'settings that were changed, and only those' ($t -match 'hold_people = true' -and $t -match 'export\.fps = 60' -and $t -match 'keys\.pause = \["P",""\]' -and $t -notmatch 'accent =|interface_size =|panels|export\.height =')
  Check 'where the game stood still' ($t -match 'Stood still 12-26 11:06:00, Director 0\.2\.1 the game stands still for 8 s: [^!]* #0 ntdll\.dll\+0x1234')
  Check 'notices with their time' ($t -match '11:03:00 The recording is in the film\.')

  # What Windows writes down of a crash, and the options of a program, read by themselves.
  . (Join-Path $root 'scripts\report-facts.ps1')
  Check 'a process by its number and as Windows once wrote it' ((ConvertTo-Gta6ProcessId 39328) -eq 39328 -and (ConvertTo-Gta6ProcessId '8b30') -eq 35632 -and (ConvertTo-Gta6ProcessId '0x8B30') -eq 35632 -and (ConvertTo-Gta6ProcessId 'x') -eq 0)
  $began = [pscustomobject]@{ at = [DateTime]'2026-12-26 15:29:30'; last = [DateTime]'2026-12-26 15:29:33'; id = 35632; refused = ''; fatal = ''; out = $false; closed = $false }
  $crash = [pscustomobject]@{ at = [DateTime]'2026-12-26 15:29:35'; hang = $false; id = 35632; module = 'image.dll'; code = '0x80000003' }
  Check 'a crash and its game start' ((Get-Gta6HowItEnded $began @($crash) $null) -eq '3 s: crashed in image.dll, 0x80000003')
  $crash.id = 1
  Check 'the crash of another one' ((Get-Gta6HowItEnded $began @($crash) $null) -notmatch 'crashed')
  $opened = @{ id = 4243; at = (Get-Date).AddMinutes(-20); last = (Get-Date).AddMinutes(-16) }
  Check 'an open game is as long as it has been open' ((Get-Gta6HowItEnded $opened @() @{ running = $true; pid = 4243 }) -match '^(20|21) min: open now$')
  $options = @(Get-Gta6Options '"C:\Some One\tequila.exe" --game "C:\Users\Some One\Games\image.exe" --width=1920 -fps 120 --user someone --token=abc /session 12 0123456789abcdef0123456789 --vsync') -join ' '
  Check "options without what is private: $options" ($options -eq '--game (a path)\image.exe --width=1920 -fps 120 --user (left out) --token=(left out) /session (left out) (left out) --vsync')

  Check 'words that may be a name, links and folders are left out of the options' ((@(Get-Gta6Options ('"C:\t.exe" https://a.b/c?token=abcdef --nick Johnny --player=John --home "C:\Users\Another" ' +
    '--game C:\Users\Some One\Games\image.exe --config vodka.toml --size 1920x1080 --api vulkan --hdr=off --room 5551234567 --mail a@b')) -join ' ') -eq
    ('(left out) --nick (left out) --player=(left out) --home (a path) --game (a path) (a path)\image.exe --config vodka.toml --size 1920x1080 --api vulkan --hdr=off --room (left out) --mail (left out)'))

  # What a log says, by itself: the lines of one, with their time and process.
  . (Join-Path $root 'scripts\report.ps1')
  $logs = Join-Path $scratch 'logs'
  [IO.Directory]::CreateDirectory($logs) | Out-Null
  function Story([string[]]$lines, [string]$old = '') {
    [IO.File]::WriteAllText((Join-Path $logs 'gta6director.log'), ((($lines | ForEach-Object { "2026-12-26T$($_ -replace '^(\S+) (\d+) ', '$1.000 [pid $2] ')" }) -join "`r`n") + "`r`n"), $utf8)
    if ($old) { [IO.File]::WriteAllText((Join-Path $logs 'gta6director.log.old'), $old, $utf8) } else { [IO.File]::Delete((Join-Path $logs 'gta6director.log.old')) }
    Read-Gta6Story $logs
  }
  function Told($story, $health = $null, $crashes = @()) { (@(Get-Gta6Summary $story $crashes $null $health) -join "`n") -replace '[ \t]+', ' ' }
  $in = 'loaded 0.2.1 in tequila.exe: game image.dll, build Xbox Series 1.0.2.1, base 0x7FF000000000'

  $t = Told (Story "15:00:00 7 $in", '15:00:01 7 tick: cannot route PLAYER_PED_ID through the plugin: PreimageMismatch it differs',
    "15:00:01 7 tick: Another script mod (ViceHook, for one) holds the game's script function, or an earlier copy of Director does. Take the other mod out and restart the game.",
    "15:00:02 7 interface: the swap chain's Direct3D 12 command queue was not found", '15:00:02 7 interface: shown', '15:00:02 7 depth: Enhanced barriers are unavailable.',
    "15:00:03 7 controller: holding the game's controls is switched off: a controller stays the game's", '15:00:03 7 controller: number 1 flies the camera',
    '15:00:04 7 overlays: not drawn: no room', '15:00:04 7 tick: the near detour did not go in (x y): trying the long one', '15:00:05 7 switched off by C:\x\switched-off.txt: nothing', "15:00:06 7 poser: the game's skeletons go through the plugin")
  Check "reasons in an older log, by where they come from: $t" ($t -match 'Another script mod' -and $t -match 'command queue was not found' -and $t -match 'Enhanced barriers' -and
    $t -match 'controls is switched off' -and $t -match 'not drawn: no room' -and $t -notmatch 'interface: shown|flies the camera|near detour|: nothing|go through the plugin')

  $lines = "15:00:00 7 $in", '15:00:01 7 off: skeleton pose: something else has changed the game''s skeleton pose routine (another mod.asi)', '15:00:01 7 off: depth of the picture: no barriers',
    '15:00:02 7 off: steering: the first', '15:00:03 7 off: steering: the last', '15:00:04 7 off: mouse pointer: gone', '15:00:05 7 works again: mouse pointer',
    '15:00:06 7 off: picture (the editor on screen): drawing faulted (0xC0000005) and has been switched off',
    "15:00:07 7 routines: the game's bone number routine, game+0x746E0, is hooked by somebody else, and used as it is: E9 01: a jump (E9) to other.asi+0x10; the rest is its own"
  $t = Told (Story $lines)
  Check "reasons as the plugin logs them: $t" ($t -match 'skeleton pose: something else has changed' -and $t -match 'depth of the picture: no barriers' -and $t -match 'steering: the last' -and
    $t -match 'screen\): drawing faulted' -and $t -notmatch 'the first|mouse pointer|used as it is')
  $t = Told (Story $lines) ([pscustomobject]@{ parts = @([pscustomobject]@{ part = 'skeleton pose'; state = 'off'; why = 'as it is now' }, [pscustomobject]@{ part = 'steering'; state = 'works' },
    [pscustomobject]@{ part = 'wardrobe'; state = 'not tried yet'; routines = @([pscustomobject]@{ name = 'remove'; at = 'game+0x1'; bytes = 'E9'; leads_to = 'tequila.exe'; used = $true }) }) })
  Check "what the plugin says now goes before its log, and a hook it goes along with is nothing: $t" ($t -match 'skeleton pose: as it is now' -and $t -notmatch 'something else has changed|steering|wardrobe' -and $t -match 'depth of the picture: no barriers')
  $t = Told (Story "15:00:00 7 $in", '15:01:00 7 memory: 10.0 GB private, graphics card not known', '15:02:00 7 memory: 12.2 GB private, 9.0 GB on the graphics card')
  Check "the last the log has of the memory, for a game that is gone: $t" ($t -match "Game's memory 12\.2 GB private, 9\.0 GB on the graphics card \(from the log\)" -and $t -notmatch '10\.0 GB')
  $t = Told (Story "15:00:00 7 $in")
  Check "a log without a reason is not said to be all well: $t" ($t -match 'the log names no reason' -and $t -notmatch 'has nothing')

  $t = Told (Story '15:00:00 7 loaded by a mod loader: waiting for the game', "15:00:30 7 $in", '15:00:31 7 off: steering: a reason', '15:01:00 7 loaded a second copy: x', '15:05:30 7 window: the game is asked to close', '16:00:00 8 loaded by a mod loader: waiting for the game')
  Check "a mod loader's start is one, and one that got no game is said to be that: $t" ([regex]::Matches($t, '\n 12-26 1[56]:').Count -eq 2 -and $t -match '15:00 Director 0\.2\.1, 5 min: closed from Director' -and $t -match '16:00 the mod loader started it, and no game came' -and
    $t -match 'last game start \(12-26 15:00\):\n steering: a reason')
  $crash = [pscustomobject]@{ at = [DateTime]'2026-12-26 15:00:40'; hang = $false; id = 77; module = 'x.dll'; code = '0xc0000005' }
  $r = Story '15:00:00 77 loaded by a mod loader: waiting for the game'
  $t = Told $r $null @($crash)
  Check "one that crashed before it had a game: $t" ($t -match '15:00 the mod loader started it, and before the game came it crashed in x\.dll, 0xc0000005' -and $t -notmatch 'no game came')
  $crash.hang = $true
  Check 'or stood still' ((Told $r $null @($crash)) -match 'before the game came it did not answer any more')
  $crash.id = 78
  Check 'or not that one' ((Told $r $null @($crash)) -match 'and no game came')

  $t = Told (Story "15:00:00 7 $in", "15:00:05 7 population: the city's people and traffic held back (the open film holds a recorded street)", '15:00:06 7 population: the parked cars around are cleared away')
  Check "that the city is held back is at the top: $t" ($t.IndexOf('held back: the open film holds a recorded street') -ge 0 -and $t.IndexOf('held back') -lt $t.IndexOf('Last game starts') -and $t -match 'parked cars around are cleared away')
  $t = Told (Story "15:00:00 7 $in", "15:00:05 7 population: the city's people and traffic are hidden while the camera is on (the open film holds a recorded street)")
  Check "... and that it is only hidden: $t" ($t -match 'people and traffic are hidden while the camera is on: the open film holds a recorded street')
  $t = Told (Story "15:00:00 7 $in") ([pscustomobject]@{ parts = @(); world = [pscustomobject]@{ people_and_traffic = 'held back'; by = 'a recording'; parked_cars = 'left there' } })
  Check "... as the plugin says it now: $t" ($t -match 'people and traffic are held back: a recording' -and $t -notmatch 'parked cars')

  $r = Story "15:00:00 7 $in", '15:01:00 7 take started', '15:01:00 7 off: recorded movement: another mod', '15:01:00 7 movement: not taken: another mod', '15:01:10 7 movement: 0 tracks, 0 samples',
    '15:01:10 7 take ended: 10.0 s, 500 ticks, 500 of the character, 0 of a vehicle, 0 others around; on the timeline', '15:02:00 7 take started', '15:02:05 7 movement: not taken from here on: another mod has taken the plugin''s hook out',
    '15:02:06 7 movement: the own character is not followed: the ped has no skeleton yet', '15:02:10 7 movement: 2 tracks, 90 samples', '15:02:10 7 take ended: 10.0 s, 500 ticks, 500 of the character, 0 of a vehicle, 0 others around; on the timeline'
  $t = Told $r
  Check "body movement, in the plugin's words: $t" ($t -match '15:01 [^\n]*no body movement: another mod;' -and $t -match "15:02 [^\n]*body movement of 2, not of the person's character: the ped has no skeleton yet, and from a moment on of nobody: another mod has taken" -and
    [regex]::Matches($t, '\n +recorded movement: another mod').Count -eq 1 -and $t -notmatch 'movement: not taken: another mod')

  $r = Story "15:00:00 7 $in", '15:01:00 7 hang: the game stands still for 8 s: x', '15:01:00 7 hang:   #0 early.dll+0x1', '15:01:09 7 hang: it runs again after 11 s', '15:02:00 7 hang: the game stands still for 8 s: y',
    '15:02:00 7 hang:   #0 late.dll+0x2 ?', '15:02:01 7 film: saved, and could not be hung: x', '15:02:12 7 hang: after 12 s once more: z', '15:02:12 7 hang:   #0 late.dll+0x3', '15:02:20 7 hang: it runs again after 27 s'
  $t = (@(Get-Gta6StandLines $r) -join "`n") -replace '[ \t]+', ' '
  Check "the last stand, all of it and nothing else: $t" ($t -eq "Stood still`n 12-26 15:02:00, Director 0.2.1`n the game stands still for 8 s: y`n #0 late.dll+0x2 ?`n after 12 s once more: z`n #0 late.dll+0x3`n it runs again after 27 s")
  Check 'a game that never stood still has no such part' (-not @(Get-Gta6StandLines (Story "15:00:00 7 $in")).Count)

  # What works again is not said to be off, whatever else the plugin wrote down of it.
  $back = @("15:00:00 7 $in", '15:00:01 7 tick: cannot route PLAYER_PED_ID through the plugin: PreimageMismatch x', "15:00:01 7 off: the game's scripts (tick): another script mod holds it",
    '15:00:05 7 tick: on PLAYER_PED_ID at game+0x1', "15:00:05 7 works again: the game's scripts (tick)", '15:01:00 7 take started',
    '15:01:01 7 routines: the game''s skeleton pose routine, game+0x4DA5740, is not as 1.0.2.1 has it: E9 01: a jump (E9) to other.asi+0x10; what comes after the jump is not the routine',
    '15:01:01 7 movement: not taken from here on: another mod has taken the hook out', '15:01:01 7 off: recorded movement: another mod has taken the hook out')
  $t = Told (Story $back)
  Check "one that is off is told once, and the routine with it: $t" ($t -match '\n recorded movement: another mod has taken' -and $t -match 'skeleton pose routine, game\+0x4DA5740, is not as' -and $t -notmatch 'cannot route|\n movement: not taken')
  $back += '15:02:00 7 take started', '15:02:00 7 works again: recorded movement'
  $works = [pscustomobject]@{ parts = @([pscustomobject]@{ part = "the game's scripts (tick)"; state = 'works' }, [pscustomobject]@{ part = 'recorded movement'; state = 'works' }) }
  $t = Told (Story $back)
  Check "parts that work again: $t" ($t -match 'the log names no reason' -and $t -notmatch 'In the log of the last|cannot route|\n movement:')
  $t = Told (Story $back) $works
  Check "... and the plugin says so too: $t" ($t -match 'Not working\n nothing that Director knows of')
  $t = Told (Story ($back[0..1] + $back[5..7])) $works
  Check "what the plugin says now goes before every line of its log on that part: $t" ($t -match 'Not working\n nothing that Director knows of')
  $t = Told (Story "15:00:00 7 $in", '15:01:00 7 take started', '15:01:10 7 movement: not taken: the game showed no pose of anybody', '15:01:10 7 movement: 0 tracks, 0 samples',
    '15:01:10 7 take ended: 10.0 s, 500 ticks, 500 of the character, 0 of a vehicle, 0 others around; on the timeline')
  Check "a recording nobody was seen in is no part that is off: $t" ($t -match 'no body movement: the game showed no pose of anybody' -and $t -notmatch 'In the log of the last')

  # A session longer than what is read of its log: what it began with is found all the same.
  $filling = "2026-12-26T15:10:00.000 [pid 7] recording: nothing of note, again and again and again and again`r`n" * 75000
  [IO.File]::WriteAllText((Join-Path $logs 'gta6director.log'), "2026-12-26T15:00:00.000 [pid 7] $in`r`n2026-12-26T15:00:01.000 [pid 7] poser: the game's skeleton routines are not where 1.0.2.1 has them`r`n$filling", $utf8)
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $t = Told (Read-Gta6Story $logs)
  Check "a long log, in $([int]$clock.Elapsed.TotalSeconds) s: $t" ($t -match 'Director 0\.2\.1, 10 min' -and $t -match 'skeleton routines are not where')
  $filling = $null
  $t = Told (Story "15:00:05 7 population: the city's people and traffic held back (x)", '15:00:06 7 off: steering: a reason', '15:09:00 7 unloading on request')
  Check "one whose beginning is not there: $t" ($t -match '15:00 began before this log, [^\n]*taken out' -and $t -match 'steering: a reason')

  $culture = [Threading.Thread]::CurrentThread.CurrentCulture
  try {
    [Threading.Thread]::CurrentThread.CurrentCulture = New-Object Globalization.CultureInfo 'fa-IR'
    $t = Told (Story "15:00:00 7 $in", '15:01:00 7 take started', '15:01:10 7 tick: x faulted')
  } finally { [Threading.Thread]::CurrentThread.CurrentCulture = $culture }
  Check "dates as in the log, whatever the PC's calendar: $t" ([regex]::Matches($t, '12-26 15:0\d').Count -eq 3)

  # Windows does not hand out its records: the report is made, says so, and the program ends.
  $facts = Join-Path $place 'scripts\report-facts.ps1'
  $own = [IO.File]::ReadAllText($facts)
  [IO.File]::WriteAllText($facts, $own + "`r`nfunction Get-Gta6Crashes { [Threading.Thread]::Sleep(70000) }`r`nfunction Get-Gta6CrashFacts { [Threading.Thread]::Sleep(70000) }`r`n")
  $clock = [Diagnostics.Stopwatch]::StartNew()
  try { $r = Report @('diagnostic') } finally { [IO.File]::WriteAllText($facts, $own) }
  $t = $r.has['report.txt'] -replace '\s+', ' '
  Check "a part that cannot be stopped does not keep the program open: $([int]$clock.Elapsed.TotalSeconds) s, $($r.code), $($r.said)" ($clock.Elapsed.TotalSeconds -lt 60 -and $r.code -eq 0 -and $r.zips.Count -eq 1 -and $r.said -match 'is saved')
  Check "crash records that were not read are not none: $($r.has['report.txt'] -split "`n" -match 'rash')" ($t -match 'Crashes not known \(took longer' -and $t -match "Windows' records of crashes were not read" -and $t -notmatch '\b0 in the last three days')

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
  Check "no answer from the game: after $($clock.Elapsed.TotalSeconds) s: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['now.txt'] -match 'no answer' -and $clock.Elapsed.TotalSeconds -lt 40)

  $env:GTA6D_STANDS_AT = 'cmd ui state'
  $r = Report @('report')
  $env:GTA6D_STANDS_AT = $null
  Check "one question without an answer leaves the others theirs: $($r.has['now.txt'])" ($r.has['now.txt'] -match '> ui state\s+\(no answer' -and $r.has['now.txt'] -match 'asked":"cmd tick state' -and $r.has['now.txt'] -match 'asked":"cmd game fade')

  [IO.File]::Delete($exe)
  $r = Report @('report')
  Check "a file an antivirus took: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['report.txt'] -match 'gta6d\.exe  MISSING' -and $r.has['log/gta6director.log'] -match 'the last line')
  Check 'nothing is left behind' (-not (Get-ChildItem ([IO.Path]::GetTempPath()) -Directory -Filter 'gta6-report-*' | Where-Object { $_.CreationTime -gt (Get-Date).AddMinutes(-1) }))
} finally {
  $env:GTA6D_HOME = $beforeHome
  $env:GTA6D_RELEASES = $beforeReleases
  $env:GTA6D_STANDS = $null
  $env:GTA6D_STANDS_AT = $null
  $env:GTA6D_ANSWERS = $null
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL report_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS report_tests ($script:checks checks)"
exit 0

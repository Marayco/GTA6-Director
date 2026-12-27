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
  foreach ($f in 'gta6.ps1', 'common.ps1', 'update.ps1', 'report.ps1') { [IO.File]::Copy((Join-Path $root "scripts\$f"), (Join-Path $place "scripts\$f")) }
  [IO.File]::WriteAllText((Join-Path $place 'program\version.txt'), "1.2.3`r`n")
  [IO.File]::WriteAllText((Join-Path $place 'program\plugin\gta6director.dll'), 'a stand-in')
  $exe = Join-Path $place 'program\tool\gta6d.exe'
  $made = Join-Path $scratch 'stand-in.exe'   # the compiler takes no brackets in a path
  Add-Type -OutputType ConsoleApplication -OutputAssembly $made -TypeDefinition @'
using System;
public static class StandIn {
  public static int Main(string[] args) {
    if (Environment.GetEnvironmentVariable("GTA6D_STANDS") == "1") System.Threading.Thread.Sleep(60000);
    Console.WriteLine(args[0] == "status" ? "{\"ok\":true,\"running\":true,\"pid\":0,\"host\":\"Tequila\",\"build\":\"1.0\",\"loaded\":true,\"pipe\":true}" : "{\"ok\":true,\"asked\":\"" + string.Join(" ", args) + "\"}");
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
  function Report([string[]]$words, [string[]]$keys = @('')) {
    $folder = $script:to
    if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $said = ($keys | & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $place 'scripts\gta6.ps1') @words 2>&1 | ForEach-Object { "$_" }) -join ' ' }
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
  Check "its recording, without what is too large to send: $($r.has['report.txt'] -split 'Left out' | Select-Object -Last 1) $($r.has.Keys -join ', ')" ($r.has["film/movement/$small.g6move"] -eq 'a small recording' -and -not $r.has.ContainsKey("film/movement/$large.g6move") -and $r.has['report.txt'] -match "Left out[\s\S]*$large\.g6move: too large")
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

  $chosen = Join-Path $home6 'My bugs'
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = $chosen } | ConvertTo-Json), $utf8)
  $script:to = $chosen
  $r = Report @('diagnostic')
  Check "the folder chosen in the editor: $($r.said)" ($r.zips.Count -eq 1 -and -not @($r.has.Keys -like 'film/*').Count)
  [IO.File]::WriteAllText((Join-Path $home6 'settings.json'), (@{ diagnostics_folder = '?:\gone' } | ConvertTo-Json), $utf8)
  $script:to = Join-Path $home6 'Diagnostics'
  $r = Report @('report')
  Check "one that is not there any more, and the command's old name: $($r.said)" ($r.zips.Count -eq 1)

  $env:GTA6D_STANDS = '1'
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $r = Report @('report')
  $env:GTA6D_STANDS = $null
  Check "no answer from the game: after $($clock.Elapsed.TotalSeconds) s: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['now.txt'] -match 'no answer' -and $clock.Elapsed.TotalSeconds -lt 30)

  [IO.File]::Delete($exe)
  $r = Report @('report')
  Check "a file an antivirus took: $($r.said)" ($r.zips.Count -eq 1 -and $r.has['report.txt'] -match 'gta6d\.exe  MISSING' -and $r.has['log/gta6director.log'] -match 'the last line')
  Check 'nothing is left behind' (-not (Get-ChildItem ([IO.Path]::GetTempPath()) -Directory -Filter 'gta6-report-*' | Where-Object { $_.CreationTime -gt (Get-Date).AddMinutes(-1) }))
} finally {
  $env:GTA6D_HOME = $beforeHome
  $env:GTA6D_RELEASES = $beforeReleases
  $env:GTA6D_STANDS = $null
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL report_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS report_tests ($script:checks checks)"
exit 0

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
try {
  foreach ($d in $answers, (Join-Path $place 'program\plugin'), (Join-Path $place 'scripts')) { [IO.Directory]::CreateDirectory($d) | Out-Null }
  foreach ($f in 'gta6.ps1', 'common.ps1') { [IO.File]::Copy((Join-Path $root "scripts\$f"), (Join-Path $place "scripts\$f")) }
  [IO.File]::WriteAllText((Join-Path $place 'program\version.txt'), '0.0.0')
  [IO.File]::WriteAllText((Join-Path $place 'program\plugin\gta6director.dll'), 'a stand-in')
  $exe = Join-Path $scratch 'stand-in.exe'
  Add-Type -OutputType ConsoleApplication -OutputAssembly $exe -TypeDefinition @'
using System;
using System.IO;
public static class StandIn {
  public static int Main(string[] args) {
    string here = Path.GetDirectoryName(System.Reflection.Assembly.GetExecutingAssembly().Location);
    byte[] said = File.ReadAllBytes(Path.Combine(here, "answers", args[0] + ".json"));
    using (Stream to = Console.OpenStandardOutput()) { to.Write(said, 0, said.Length); }
    return System.Text.Encoding.UTF8.GetString(said).StartsWith("{\"ok\":true") ? 0 : 1;
  }
}
'@
  [IO.File]::Copy($exe, (Join-Path $place 'program\tool\gta6d.exe'))

  function Answer([string]$verb, [string]$json) { [IO.File]::WriteAllText((Join-Path $answers "$verb.json"), "$json`n", (New-Object Text.UTF8Encoding $false)) }
  # What `play` says, and how it ends.
  function Play {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $said = (& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $place 'scripts\gta6.ps1') play 2>&1 | ForEach-Object { "$_" }) -join ' ' }
    finally { $ErrorActionPreference = $old }
    [pscustomobject]@{ code = $LASTEXITCODE; said = ($said -replace '\s+', ' ') }
  }
  # PowerShell breaks an error's text at the console's width, inside a word as well.
  function Says($r, [string]$text) { ($r.said -replace '\s', '').Contains(($text -replace '\s', '')) }

  Answer 'status' '{"ok":true,"running":false,"why":"More than one Vodka is open."}'
  $r = Play
  Check "no game: the reason is gta6d's own: $($r.said)" ($r.code -ne 0 -and (Says $r 'More than one Vodka is open.'))

  Answer 'status' '{"ok":true,"running":true,"supported":false,"build":"unknown","why":"Vodka runs as administrator."}'
  $r = Play
  Check "a game that cannot be seen into: $($r.said)" ($r.code -ne 0 -and (Says $r 'Vodka runs as administrator.') -and -not (Says $r 'unknown'))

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
} finally {
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL launcher_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS launcher_tests ($script:checks checks)"
exit 0

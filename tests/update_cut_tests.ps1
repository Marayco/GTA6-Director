# An update of the ready-made download that is cut off (scripts\update.ps1): the process ends before each file that goes in,
# and before each that goes back, and several windows start at once afterwards. The next start has to leave every file of
# the older version as it was. GitHub is not asked: the download is read from this machine.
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

$scratch = Join-Path ([IO.Path]::GetTempPath()) "gta6-cut-$PID"
$before = $env:GTA6D_RELEASES
try {
  [IO.Directory]::CreateDirectory($scratch) | Out-Null
  $env:GTA6D_RELEASES = 'nowhere'

  # A download of a version. Every file but the scripts says which version it is of.
  function New-Download([string]$version, [string]$to) {
    foreach ($d in 'scripts', 'program\tool', 'program\plugin', 'licences') { [IO.Directory]::CreateDirectory((Join-Path $to $d)) | Out-Null }
    foreach ($f in 'GTA6 Director.cmd', 'Save diagnostic.cmd', 'scripts\gta6.ps1', 'scripts\common.ps1', 'scripts\update.ps1', 'scripts\report.ps1', 'scripts\report-facts.ps1') {
      $mark = if ($f -like '*.cmd') { 'rem' } else { '#' }
      [IO.File]::WriteAllText((Join-Path $to $f), [IO.File]::ReadAllText((Join-Path $root $f)) + "`r`n$mark $version`r`n")
    }
    foreach ($f in 'program\version.txt', 'program\tool\gta6d.exe', 'program\plugin\gta6director.dll', 'READ ME FIRST.txt', "licences\$version.txt") { [IO.File]::WriteAllText((Join-Path $to $f), $version) }
  }
  $name = 'GTA6-Director-1.0.1-win-x64'
  New-Download '1.0.1' (Join-Path $scratch "made\$name")
  [IO.Compression.ZipFile]::CreateFromDirectory((Join-Path $scratch 'made'), (Join-Path $scratch 'new.zip'))
  $first = Join-Path $scratch 'first'
  New-Download '1.0.0' $first
  [IO.File]::WriteAllText((Join-Path $first 'my notes.txt'), 'mine')

  # Updates the folder, or puts it back, and ends the process before the file with this number.
  $cut = Join-Path $scratch 'cut.ps1'
  [IO.File]::WriteAllText($cut, @'
param([string]$place, [string]$what, [int]$number)
$ErrorActionPreference = 'Stop'
. (Join-Path $place 'scripts\common.ps1')
. (Join-Path $place 'scripts\update.ps1')
$zip = Join-Path $PSScriptRoot 'new.zip'
function Get-Gta6Web([string]$address) { if ($address -like '*.sha256') { return , [Text.Encoding]::ASCII.GetBytes((Get-Gta6Hash $zip)) } else { return , [IO.File]::ReadAllBytes($zip) } }
$script:whole = ${function:Set-Gta6File}
$script:done = 0
function Set-Gta6File([string]$from, [string]$to, [string]$work) {
  $script:done++
  if ($script:done -eq $number) { [Environment]::Exit(9) }
  & $script:whole $from $to $work
}
if ($what -eq 'update') { Update-Gta6Download ([version]'1.0.1') } else { Clear-Gta6Update }
exit 0
'@)
  function Cut([string]$place, [string]$what, [int]$number) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File $cut $place $what $number | Out-Null
    return $LASTEXITCODE
  }
  function Get-All([string]$place) { (Get-ChildItem -LiteralPath $place -Recurse -File | Sort-Object FullName | ForEach-Object { "$($_.FullName.Substring($place.Length)) $((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join "`n" }
  function Copy-Place([string]$from, [string]$to) { Copy-Item -LiteralPath $from -Destination (Join-Path $scratch $to) -Recurse; Join-Path $scratch $to }
  function Start-It([string]$place) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { return (& (Join-Path $place 'GTA6 Director.cmd') check-update 2>&1 | ForEach-Object { "$_" }) -join ' ' } finally { $ErrorActionPreference = $old }
  }
  $all = Get-All $first

  $count = 0
  for ($n = 1; $n -le 30; $n++) {
    $place = Copy-Place $first "in-$n"
    if ((Cut $place 'update' $n) -ne 9) { break }
    $count = $n
    $said = Start-It $place
    Check "cut off before file $n goes in: $said" ((Get-All $place) -eq $all -and $said -match 'Version 1\.0\.0')
  }
  Check "every file was tried ($count)" ($count -eq 12)
  Check 'and one that is not cut off is through' ([IO.File]::ReadAllText((Join-Path $place 'program\version.txt')) -eq '1.0.1' -and [IO.File]::ReadAllText((Join-Path $place 'program\plugin\gta6director.dll')) -eq '1.0.1' -and -not (Test-Path -LiteralPath (Join-Path $place 'program\update')))

  # The most there is to put back: all of it but the last file went in.
  $half = Copy-Place $first 'half'
  [void](Cut $half 'update' $count)
  $back = 0
  for ($n = 1; $n -le 30; $n++) {
    $place = Copy-Place $half "back-$n"
    if ((Cut $place 'back' $n) -ne 9) { break }
    $back = $n
    $said = Start-It $place
    Check "cut off before file $n goes back: $said" ((Get-All $place) -eq $all)
  }
  Check "every file was tried on the way back ($back)" ($back -eq 11)

  # Several windows at once on such a folder: whoever is first puts it back, the others wait or find it done.
  foreach ($n in 1..3) {
    $place = Copy-Place $half "windows-$n"
    $windows = 1..3 | ForEach-Object { Start-Process powershell -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$place\scripts\gta6.ps1`" check-update" -WindowStyle Hidden -PassThru }
    $windows | ForEach-Object { $_.WaitForExit() }
    [void](Start-It $place)
    Check "three windows at once ($n)" ((Get-All $place) -eq $all)
  }

  # Cut off, and then the person unpacks the new version over the folder: that stays.
  $place = Copy-Place $half 'by-hand'
  Copy-Item -Path (Join-Path $scratch "made\$name\*") -Destination $place -Recurse -Force
  [void](Start-It $place)
  Check 'a zip that was unpacked over it stays' ([IO.File]::ReadAllText((Join-Path $place 'program\version.txt')) -eq '1.0.1' -and [IO.File]::ReadAllText((Join-Path $place 'program\tool\gta6d.exe')) -eq '1.0.1' -and -not (Test-Path -LiteralPath (Join-Path $place 'program\update')))
} finally {
  $env:GTA6D_RELEASES = $before
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL update_cut_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS update_cut_tests ($script:checks checks)"
exit 0

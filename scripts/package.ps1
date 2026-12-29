# Makes the downloads people run without Visual Studio or Python: GTA6-Director-<version>-win-x64.zip, and
# GTA6-Director-<version>-plugin.zip for a mod loader (VISE).
#
#   scripts/package.ps1                     build the plugin and gta6d, then pack them
#   scripts/package.ps1 -NoBuild            pack what is built already
#   scripts/package.ps1 -Out <folder>       where the zip goes (build\release by default)
#   scripts/package.ps1 -Tag wip1           a word after the version, for a trial build
#
# The zip holds one folder that runs from anywhere: the start file, the one that saves a diagnostic, program\ (gta6d.exe, the plugin,
# which carries the lists of data\ in it), the scripts the start file needs, and the licences. Nothing is
# taken from the machine it is made on: the files are named one by one here, and each is searched
# for this machine's names before it is packed.
#
# The plugin's zip is unpacked into the folder the loader is in: plugins\gta6director.asi is the same plugin under the
# ending a loader goes by, and plugins\gta6director\ has gta6d.exe, which records the game's sound, and the licences.

param(
  [string]$Out,
  [string]$KinHookRoot,
  [ValidatePattern('^[a-z0-9]{0,16}$')][string]$Tag = '',
  [switch]$NoBuild
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$root = $script:Gta6Root
if (-not $Out) { $Out = Join-Path $root 'build\release' }
if (-not $KinHookRoot) { $KinHookRoot = Get-Gta6Setting 'kinhookRoot' 'KINHOOK_ROOT' }
if (-not $KinHookRoot) { throw 'KinHook not found: its licence goes into the zip. Set kinhookRoot in local.json.' }

if (-not $NoBuild) {
  & (Join-Path $PSScriptRoot 'build.ps1') -Target plugin -NoTests -KinHookRoot $KinHookRoot
  if ($LASTEXITCODE -ne 0) { throw 'the build failed' }
}

$header = [IO.File]::ReadAllText((Join-Path $root 'src\plugin\commands.h'))
if ($header -notmatch 'kPluginVersion\[\]\s*=\s*"(\d+\.\d+\.\d+(?:-beta\d+)?)"') { throw 'no version in src\plugin\commands.h' }
$version = $Matches[1]
if ($Tag) { $version += "-$Tag" }
$name = "GTA6-Director-$version-win-x64"

# What goes in: its name in the folder, and where it is taken from.
$licence = @('LICENSE', 'LICENSE.txt', 'LICENSE.md') | Where-Object { Test-Path -LiteralPath (Join-Path $root $_) } | Select-Object -First 1
$files = [ordered]@{
  'GTA6 Director.cmd'                 = Join-Path $root 'GTA6 Director.cmd'
  'Save diagnostic.cmd'               = Join-Path $root 'Save diagnostic.cmd'
  'program\tool\gta6d.exe'            = Join-Path $root 'build\tool\gta6d.exe'
  'program\plugin\gta6director.dll'   = Join-Path $root 'build\plugin\gta6director.dll'
  'scripts\gta6.ps1'                  = Join-Path $root 'scripts\gta6.ps1'
  'scripts\common.ps1'                = Join-Path $root 'scripts\common.ps1'
  'scripts\update.ps1'                = Join-Path $root 'scripts\update.ps1'
  'scripts\report.ps1'                = Join-Path $root 'scripts\report.ps1'
  'scripts\report-facts.ps1'          = Join-Path $root 'scripts\report-facts.ps1'
  'scripts\drive.ps1'                 = Join-Path $root 'scripts\drive.ps1'
  'licences\THIRD_PARTY_NOTICES.md'   = Join-Path $root 'THIRD_PARTY_NOTICES.md'
  'licences\Dear ImGui.txt'           = Join-Path $root 'third_party\imgui\LICENSE.txt'
  'licences\KinHook.txt'              = Join-Path $KinHookRoot 'LICENSE'
  'licences\VISE.txt'                 = Join-Path $root 'third_party\vise\LICENSE'
}
if ($licence) { $files['LICENSE.txt'] = Join-Path $root $licence }
else { Write-Warning 'The repository has no LICENSE file yet: the zip is made without one.' }
foreach ($entry in $files.GetEnumerator()) {
  if (-not (Test-Path -LiteralPath $entry.Value)) { throw "missing: $($entry.Value)" }
}
function Read-Text([string]$file) {
  [IO.File]::ReadAllText((Join-Path $PSScriptRoot $file)).Replace('{version}', $version) -replace "`r?`n", "`r`n"
}
$written = [ordered]@{ 'READ ME FIRST.txt' = Read-Text 'package-readme.txt'; 'program\version.txt' = "$version`r`n" }
# Zydis (in KinHook) keeps its licence at the head of its own header.
$zydis = [IO.File]::ReadAllText((Join-Path $KinHookRoot 'third_party\zydis\amalgamated-dist\Zydis.h'))
$head = if ($zydis -match '(?s)/\*{10,}(.{200,3000}?)\*{10,}/') { $Matches[1] }
if ("$head" -notmatch 'Permission is hereby granted') { throw 'no licence at the head of Zydis.h' }
$written['licences\Zydis.txt'] = (($head -split "`r?`n" | ForEach-Object { $_ -replace '^\s*\*? ?', '' }) -join "`r`n").Trim() + "`r`n"

# This machine's names, as plain and as wide text. None of them may be in what is packed. Those of the account and the
# computer only as a part of a path: an account may be called "User", which is in "USER32.dll".
$private = @("\Users\$env:USERNAME", "\$env:USERNAME\", "\\$env:COMPUTERNAME\", $env:USERPROFILE, $root, $KinHookRoot) |
  Where-Object { $_ -and $_.Length -ge 4 } | Select-Object -Unique
$mail = if (Get-Command git.exe -ErrorAction SilentlyContinue) { & git.exe -C $root config user.email } else { $null }
$global:LASTEXITCODE = 0   # git answers 1 when no address is set, which is fine here
if ($mail -and $mail -notmatch 'noreply') { $private += $mail }
$latin = [Text.Encoding]::GetEncoding(28591)
function Test-Private([string]$what, [byte[]]$bytes) {
  $plain = $latin.GetString($bytes)
  foreach ($word in $private) {
    foreach ($form in $word, ($word -replace '\\', '/'), ($word -replace '\\', '\\')) {
      $wide = $latin.GetString([Text.Encoding]::Unicode.GetBytes($form))
      if ($plain.IndexOf($form, [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $plain.IndexOf($wide, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
        throw "$what holds a name of this machine: nothing was packed"
      }
    }
  }
}

# Packs files (a name in the zip and where each is taken from) and texts (a name and what it says) into $Out.
[IO.Directory]::CreateDirectory($Out) | Out-Null
Add-Type -AssemblyName System.IO.Compression
function Write-Zip([string]$name, $files, $written, [string]$folder) {
  $zip = Join-Path $Out "$name.zip"
  $fresh = "$zip.new"
  if (Test-Path -LiteralPath $fresh) { Remove-Item -LiteralPath $fresh }
  $stream = [IO.File]::Open($fresh, [IO.FileMode]::CreateNew)
  try {
    $archive = New-Object IO.Compression.ZipArchive $stream, ([IO.Compression.ZipArchiveMode]::Create)
    try {
      $all = New-Object Collections.Generic.List[object]
      foreach ($entry in $files.GetEnumerator()) { $all.Add(@($entry.Key, [IO.File]::ReadAllBytes($entry.Value))) }
      foreach ($entry in $written.GetEnumerator()) { $all.Add(@($entry.Key, [Text.Encoding]::ASCII.GetBytes($entry.Value))) }
      foreach ($one in $all) {
        Test-Private $one[0] $one[1]
        $made = $archive.CreateEntry("$folder$($one[0] -replace '\\', '/')", [IO.Compression.CompressionLevel]::Optimal)
        $to = $made.Open()
        try { $to.Write($one[1], 0, $one[1].Length) } finally { $to.Dispose() }
      }
    } finally { $archive.Dispose() }
  } catch {
    $stream.Dispose()
    Remove-Item -LiteralPath $fresh -ErrorAction SilentlyContinue
    throw
  } finally { $stream.Dispose() }
  Move-Item -LiteralPath $fresh -Destination $zip -Force
  $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
  [IO.File]::WriteAllText("$zip.sha256", "$hash  $name.zip`n")
  Write-Host "Packed $zip ($([Math]::Round((Get-Item -LiteralPath $zip).Length / 1MB, 1)) MB)" -ForegroundColor Green
  Write-Host "SHA-256 $hash"
}
Write-Zip $name $files $written "$name/"

$beside = 'plugins\gta6director'
$pluginFiles = [ordered]@{
  'plugins\gta6director.asi' = $files['program\plugin\gta6director.dll']
  "$beside\gta6d.exe"        = $files['program\tool\gta6d.exe']
}
foreach ($entry in $files.GetEnumerator()) { if ($entry.Key -match '^(licences\\|LICENSE)') { $pluginFiles["$beside\$($entry.Key)"] = $entry.Value } }
$pluginTexts = [ordered]@{ "$beside\READ ME FIRST.txt" = Read-Text 'package-plugin-readme.txt'; "$beside\licences\Zydis.txt" = $written['licences\Zydis.txt'] }
Write-Zip "GTA6-Director-$version-plugin" $pluginFiles $pluginTexts ''

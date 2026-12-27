# The download (scripts\package.ps1), made from the last build and used as a stranger would: unpacked in a
# folder with spaces and brackets, asked for its help and the state of the game, and with its program
# folder closed for writing. It loads nothing into any game.
#
# Needs a full build (scripts/build.ps1). Exits non-zero on any failure.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $root 'scripts\common.ps1')
$kinhook = Get-Gta6Setting 'kinhookRoot' 'KINHOOK_ROOT'
if (-not $kinhook -or -not (Test-Path -LiteralPath (Join-Path $kinhook 'LICENSE'))) {
  Write-Host 'SKIP package_tests: this KinHook checkout has no LICENSE file (update it)'
  exit 0
}
$script:checks = 0
$script:failures = 0
function Check([string]$name, $condition) {
  $script:checks++
  if (-not $condition) { $script:failures++; Write-Host "FAIL $name" }
}

# From here a program's error text is read, not thrown.
$ErrorActionPreference = 'Continue'
$scratch = Join-Path $root 'build\tests\package [a b]'
if (Test-Path -LiteralPath $scratch) { Remove-Item -LiteralPath $scratch -Recurse -Force }
[IO.Directory]::CreateDirectory($scratch) | Out-Null
$appData = Join-Path $scratch 'app data'
try {
  $said = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'scripts\package.ps1') -NoBuild -Tag test -Out (Join-Path $scratch 'out') -KinHookRoot $kinhook 2>&1
  $made = $LASTEXITCODE
  $zip = @(Get-ChildItem -LiteralPath (Join-Path $scratch 'out') -Filter 'GTA6-Director-*-test-win-x64.zip' -ErrorAction SilentlyContinue)
  Check "the zip is made: $said" ($made -eq 0 -and $zip.Count -eq 1)
  if ($zip.Count -eq 1) {
    $hash = (Get-FileHash -LiteralPath $zip[0].FullName -Algorithm SHA256).Hash
    Check 'its SHA-256 is beside it' ((Get-Content -LiteralPath "$($zip[0].FullName).sha256" -TotalCount 1) -eq "$($hash.ToLowerInvariant())  $($zip[0].Name)")
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($zip[0].FullName)
    $names = @($archive.Entries | ForEach-Object { $_.FullName })
    $archive.Dispose()
    $folder = $zip[0].BaseName
    Check 'everything is under one folder, with forward slashes' (@($names | Where-Object { -not $_.StartsWith("$folder/") -or $_.Contains('\') }).Count -eq 0)
    $wanted = 'GTA6 Director.cmd', 'Save diagnostic.cmd', 'READ ME FIRST.txt', 'program/tool/gta6d.exe', 'program/plugin/gta6director.dll', 'program/version.txt',
      'scripts/gta6.ps1', 'scripts/common.ps1', 'scripts/update.ps1', 'scripts/report.ps1', 'scripts/report-facts.ps1', 'LICENSE.txt', 'licences/THIRD_PARTY_NOTICES.md', 'licences/Dear ImGui.txt', 'licences/KinHook.txt', 'licences/Zydis.txt', 'licences/VISE.txt'
    Check 'it has what it needs' (@($wanted | Where-Object { "$folder/$_" -notin $names }).Count -eq 0)
    Check 'it has nothing of a session' (@($names | Where-Object { $_ -match '\.(log|map|pdb|gta6film|json|png|mp4|lib|obj)$|/live/' }).Count -eq 0)

    # The other one, for a mod loader's folder: no folder of its own, and the plugin is the same file.
    $mod = $zip[0].FullName -replace '-win-x64\.zip$', '-plugin.zip'
    Check 'the plugin for a mod loader is made too' ((Test-Path -LiteralPath $mod) -and (Test-Path -LiteralPath "$mod.sha256"))
    [IO.Compression.ZipFile]::ExtractToDirectory($mod, (Join-Path $scratch 'loader'))
    $modNames = @(Get-ChildItem -LiteralPath (Join-Path $scratch 'loader') -Recurse -File | ForEach-Object { $_.FullName.Substring((Join-Path $scratch 'loader').Length + 1) })
    Check 'it writes only into plugins' (@($modNames | Where-Object { $_ -notmatch '^plugins\\gta6director(\.asi$|\\)' }).Count -eq 0)
    $modWanted = 'plugins\gta6director.asi', 'plugins\gta6director\gta6d.exe', 'plugins\gta6director\READ ME FIRST.txt',
      'plugins\gta6director\licences\KinHook.txt', 'plugins\gta6director\licences\Zydis.txt', 'plugins\gta6director\licences\Dear ImGui.txt', 'plugins\gta6director\licences\VISE.txt',
      'plugins\gta6director\licences\THIRD_PARTY_NOTICES.md', 'plugins\gta6director\LICENSE.txt'
    Check 'it has what it needs' (@($modWanted | Where-Object { $_ -notin $modNames }).Count -eq 0)

    [IO.Compression.ZipFile]::ExtractToDirectory($zip[0].FullName, (Join-Path $scratch 'my games'))
    $home6 = Join-Path $scratch "my games\$folder"
    $licences = @(Get-ChildItem -LiteralPath (Join-Path $home6 'licences'), (Join-Path $scratch 'loader\plugins\gta6director\licences') -File)
    Check 'every licence in them has its text' ($licences.Count -ge 10 -and @($licences | Where-Object { [IO.File]::ReadAllText($_.FullName) -notmatch 'Permission is hereby granted' }).Count -eq 0)
    $start = Join-Path $home6 'GTA6 Director.cmd'
    $help = (& $start help 2>&1) -join "`n"
    Check 'help is said' ($LASTEXITCODE -eq 0 -and $help -match 'open Director or its saved film picker')
    Check "help offers nothing the download cannot do: $help" ($help -notmatch '(?m)^  (build|package|reload)' -and $help -notmatch 'package\.ps1')
    $status = (& $start status 2>&1) -join "`n"
    Check "the state of the game is read: $status" ($LASTEXITCODE -eq 0 -and $status -match '"ok":true')
    $build = (& $start build 2>&1) -join ' '
    Check 'a build is refused in words' ($LASTEXITCODE -ne 0 -and $build -match 'ready-made download' -and $build -notmatch 'CategoryInfo')

    # Started from inside the zip: Windows unpacks that one file alone.
    $alone = Join-Path $scratch 'alone'
    [IO.Directory]::CreateDirectory($alone) | Out-Null
    [IO.File]::Copy($start, (Join-Path $alone 'GTA6 Director.cmd'))
    $lone = (& (Join-Path $alone 'GTA6 Director.cmd') play 2>&1) -join ' '
    Check "the start file alone says to unpack the zip: $lone" ($LASTEXITCODE -ne 0 -and $lone -match 'Unpack the whole zip')

    # A program folder nothing can be written to: a file stands where its live folder would be made.
    $live = Join-Path $home6 'program\live'
    if (Test-Path -LiteralPath $live) { Remove-Item -LiteralPath $live -Recurse -Force }
    [IO.File]::WriteAllText($live, '')
    $own = $env:LOCALAPPDATA
    $env:LOCALAPPDATA = $appData
    try { $closed = (& $start status 2>&1) -join ' ' } finally { $env:LOCALAPPDATA = $own }
    Check "a closed folder: it runs from the local app data: $closed" ($closed -match '"ok":true' -and
      (Test-Path -LiteralPath (Join-Path $appData 'GTA6 Director\program\tool\gta6d.exe')) -and
      (Test-Path -LiteralPath (Join-Path $appData 'GTA6 Director\program\plugin\gta6director.dll')) -and
      (Test-Path -LiteralPath (Join-Path $appData 'GTA6 Director\scripts\gta6.ps1')) -and (Test-Path -LiteralPath (Join-Path $appData 'GTA6 Director\scripts\report.ps1')))
    [IO.File]::Delete($live)

    # A program an antivirus took away is said in words.
    [IO.File]::Delete((Join-Path $home6 'program\plugin\gta6director.dll'))
    $gone = (& $start status 2>&1) -join ' '
    Check 'a missing file is said in words' ($LASTEXITCODE -ne 0 -and $gone -match 'is missing')
  }
} finally {
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "package_tests: $script:failures of $script:checks checks FAILED"; exit 1 }
Write-Host "package_tests: $script:checks checks passed"
exit 0

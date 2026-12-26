# Shared helpers for the GTA6 Director scripts. Dot-source this file.
#
# Machine-specific values (the KinHook checkout) live in local.json at the repository root, which
# git ignores. local.example.json documents the keys.

$script:Gta6Root = Split-Path -Parent $PSScriptRoot

# Started from PowerShell 7, this one is given the module folders of that one, and finds none of its own commands there.
$env:PSModulePath = "$PSHOME\Modules;$env:PSModulePath"

# The SHA-256 of a file (its path) or of bytes, in small letters.
function Get-Gta6Hash($what) {
  $sha = [Security.Cryptography.SHA256]::Create()
  try {
    if ($what -is [string]) {
      $file = [IO.File]::Open($what, 'Open', 'Read', 'ReadWrite, Delete')
      try { $hash = $sha.ComputeHash($file) } finally { $file.Dispose() }
    } else { $hash = $sha.ComputeHash([byte[]]$what) }
  } finally { $sha.Dispose() }
  return [BitConverter]::ToString($hash).Replace('-', '').ToLowerInvariant()
}

function Get-Gta6Local {
  $path = Join-Path $script:Gta6Root 'local.json'
  if (Test-Path -LiteralPath $path) { return Get-Content -Raw -LiteralPath $path -Encoding UTF8 | ConvertFrom-Json }
  return $null
}

# Value of a local setting: the environment variable wins, then local.json, then $Default.
function Get-Gta6Setting([string]$Key, [string]$EnvName, $Default = $null) {
  if ($EnvName) {
    $fromEnv = [Environment]::GetEnvironmentVariable($EnvName)
    if ($fromEnv) { return $fromEnv }
  }
  $local = Get-Gta6Local
  if ($local -and ($local.PSObject.Properties.Name -contains $Key) -and $local.$Key) { return $local.$Key }
  return $Default
}

# Is this the ready-made download? Its version file says so, also when an antivirus took a program out of it.
function Test-Gta6Packaged { Test-Path -LiteralPath (Join-Path $script:Gta6Root 'program\version.txt') }

# Where the ready-made download (scripts\package.ps1) runs from: its own program folder, or, when nothing can be
# written there (unpacked under Program Files, say), a copy of it in the person's local app data. The plugin
# writes its log and loads from there, and finds gta6d.exe beside it.
function Get-Gta6Program {
  $own = Join-Path $script:Gta6Root 'program'
  $live = Join-Path $own 'live'
  try {
    [IO.Directory]::CreateDirectory($live) | Out-Null
    $try = Join-Path $live "write-$PID.tmp"
    [IO.File]::WriteAllText($try, '')
    [IO.File]::Delete($try)
    return $own
  } catch {
    $copy = Join-Path $env:LOCALAPPDATA 'GTA6 Director\program'
    foreach ($name in 'tool\gta6d.exe', 'plugin\gta6director.dll', 'version.txt') {
      $from = Join-Path $own $name
      $to = Join-Path $copy $name
      if (-not (Test-Path -LiteralPath $from)) { continue }
      if ((Test-Path -LiteralPath $to) -and (Get-Gta6Hash $to) -eq (Get-Gta6Hash $from)) { continue }
      [IO.Directory]::CreateDirectory((Split-Path -Parent $to)) | Out-Null
      [IO.File]::Copy($from, $to, $true)
    }
    return $copy
  }
}

function Get-Gta6Tool {
  $exe = Join-Path $(if (Test-Gta6Packaged) { Get-Gta6Program } else { Join-Path $script:Gta6Root 'build' }) 'tool\gta6d.exe'
  if (-not (Test-Path -LiteralPath $exe)) { throw "gta6d.exe is not built. Run scripts/build.ps1 first." }
  return $exe
}

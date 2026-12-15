# Shared helpers for the GTA6 Director scripts. Dot-source this file.
#
# Machine-specific values (game folder, xHook checkout, shared machine lock) live in
# local.json at the repository root, which git ignores. local.example.json documents the keys.

$script:Gta6Root = Split-Path -Parent $PSScriptRoot

function Get-Gta6Local {
  $path = Join-Path $script:Gta6Root 'local.json'
  if (Test-Path $path) { return Get-Content -Raw -Path $path | ConvertFrom-Json }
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

function Get-Gta6Tool {
  $exe = Join-Path $script:Gta6Root 'build\tool\gta6d.exe'
  if (-not (Test-Path $exe)) { throw "gta6d.exe is not built. Run scripts/build.ps1 first." }
  return $exe
}

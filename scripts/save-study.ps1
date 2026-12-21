# Archive the current test setup before starting a new film. Never clear the editor or replace a film.
[CmdletBinding()]
param(
  [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,58}$')][string]$Name,
  [string]$Directory,
  [switch]$Depth
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
$tool = Get-Gta6Tool
function Invoke-StudyCommand {
  $response = & $tool cmd @args | ConvertFrom-Json
  if (!$response.ok) { throw "Director failed ($args) $($response.error)" }
  return $response
}
if ((Invoke-StudyCommand video state).busy) { throw 'Another video is exporting.' }
$film = Invoke-StudyCommand film state
if ($film.playing -or $film.keys.Count -lt 2) { throw 'Pause on a camera with at least two keys.' }
if (!$Directory) {
  $Directory = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'GTA6 Director\Videos\Studies'
}
$folder = [IO.Directory]::CreateDirectory($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Directory)).FullName
$video = Join-Path $folder "$Name.mp4"
foreach ($suffix in '.mp4','.gta6film','_color.png','_depth.png','_depth.json') {
  if (Test-Path -LiteralPath (Join-Path $folder "$Name$suffix")) { throw 'Choose a new study name.' }
}
$saved = (Invoke-StudyCommand film copy $Name).path
$copy = Join-Path $folder "$Name.gta6film"
Copy-Item -LiteralPath $saved -Destination $copy
if ((Get-FileHash -LiteralPath $copy).Hash -ne (Get-FileHash -LiteralPath $saved).Hash) {
  throw 'The film copy failed verification.'
}
Write-Output "Saved $saved"
# Models can still be streaming after placement. Keep the editable copy even
# when the game cannot complete the setup in time for a useful test render.
$limit = [DateTime]::UtcNow.AddSeconds(60)
while ($film.cast.Count -lt $film.actors -or @($film.vehicles | Where-Object { !$_.vehicle }).Count) {
  if ([DateTime]::UtcNow -gt $limit) { throw 'Film saved. The cast or vehicles have not loaded.' }
  Start-Sleep -Milliseconds 500
  $film = Invoke-StudyCommand film state
}
foreach ($mode in 'color','depth') {
  if ($mode -eq 'depth' -and !$Depth) { continue }
  $stem = "$($Name)_$mode"
  try {
    if ($mode -eq 'depth') {
      $image = Invoke-StudyCommand frame save $stem depth
      $image | ConvertTo-Json | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $folder "$stem.json")
    } else {
      $image = Invoke-StudyCommand frame save $stem
    }
    Copy-Item -LiteralPath $image.path -Destination (Join-Path $folder "$stem.png")
  } catch { Write-Warning "Could not capture $mode. $_" }
}
$job = Invoke-StudyCommand video export range=camera fps=24 height=1080 format=mp4 quality=best samples=1 audio=off settle=100 $video
$lastChange = [DateTime]::UtcNow
while ($job.busy) {
  Start-Sleep -Milliseconds 1000
  $before = $job.frame
  $job = Invoke-StudyCommand video state
  if ($before -ne $job.frame) { $lastChange = [DateTime]::UtcNow }
  if (([DateTime]::UtcNow - $lastChange).TotalMinutes -gt 3) { throw 'Export stopped progressing. Check Director.' }
}
if ($job.failed) { throw $job.note }
$info = Invoke-StudyCommand video info $video
if ($info.frames -lt 2 -or $info.frames -ne $job.frames -or $info.fps -ne 24 -or $info.height -ne 1080) {
  throw "Unexpected export metadata for $video"
}
Write-Output "Verified $video ($($info.frames) frames)"

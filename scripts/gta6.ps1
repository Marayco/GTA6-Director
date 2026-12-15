# The live workflow in one command. Run `gta6 help` (gta6.cmd at the repository root).
#
#   gta6 play                     attach the director to the running game, building it first if it
#                                 was never built (also "GTA6 Director.cmd" at the root)
#   gta6 build | test             build; build and run the offline tests
#   gta6 attach | eject           load the plugin into the running game; take it out again
#   gta6 reload                   rebuild the plugin and swap it into the running game
#   gta6 cmd <command...>         one plugin command (ping, tick, game, freecam, film, fly, ui, ...)
#   gta6 shot [file.png]          screenshot of the game window
#   gta6 drive "<steps>"          real mouse and keyboard input to the game window (scripts/drive.ps1)
#   gta6 key|click|type|focus ... synthetic input to the game window (gta6d)
#   gta6 status | log             state of the game and the plugin; the end of the plugin's log
#
# The game is started by the person, through Vodka; nothing here starts or closes it. Nothing is
# ever written into the game's or Vodka's folder: the plugin is loaded from build\live.

param(
  [Parameter(Position = 0)][string]$Verb = 'help',
  [switch]$NoBuild,
  [Parameter(ValueFromRemainingArguments = $true)]$Rest
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$root = $script:Gta6Root
$gta6d = Join-Path $root 'build\tool\gta6d.exe'
$dll = Join-Path $root 'build\plugin\gta6director.dll'
$log = Join-Path $root 'build\live\gta6director.log'
$build = Join-Path $PSScriptRoot 'build.ps1'

function Invoke-Build([string]$target, [switch]$tests) {
  # The game is running next to the compiler: three compiles at a time leave it its frames.
  if (-not $env:_CL_) { $env:_CL_ = '/MP3' }
  if ($tests) { & $build -Target $target } else { & $build -Target $target -NoTests }
  if ($LASTEXITCODE -ne 0) { throw "the build failed ($target)" }
}

function Need-Tool {
  if (-not (Test-Path $gta6d) -or -not (Test-Path $dll)) {
    Write-Host 'Building GTA6 Director (first time)...'
    Invoke-Build 'plugin'
    Invoke-Build 'tool'
  }
}

function Tool { & $gta6d @args; if ($LASTEXITCODE -ne 0) { throw "gta6d $($args[0]) failed" } }

function Get-Status {
  $text = & $gta6d status
  try { return $text | ConvertFrom-Json } catch { throw "gta6d status said: $text" }
}

switch ($Verb) {
  'help' {
    Get-Content -Path $PSCommandPath -TotalCount 15 | ForEach-Object { $_ -replace '^# ?', '' }
  }
  'build' { Invoke-Build 'all' }
  'test' { Invoke-Build 'all' -tests }
  { $_ -in 'play', 'attach' } {
    Need-Tool
    $status = Get-Status
    if (-not $status.running) {
      Write-Host 'The game is not running. Start Grand Theft Auto VI through Vodka, get into the game, then run this again.'
      exit 1
    }
    if (-not $status.supported) {
      Write-Host "This build of the game is not one the director knows ($($status.build)). Nothing was loaded."
      exit 1
    }
    if ($status.loaded) {
      Write-Host 'The director is already in the game.'
    } else {
      Tool inject --dll $dll | Out-Null
      Write-Host "The director is in the game ($($status.build))."
    }
    Write-Host ''
    Write-Host '  F2            the editor and the free camera, on and off'
    Write-Host '  right mouse   hold it over the picture to fly: W A S D, Space/E up, Ctrl/Q down, Shift fast'
    Write-Host '  K             key the camera where it is, at the playhead'
    Write-Host '  F3            play the camera from its first key to its last'
    Write-Host '  + (Actors)    choose an actor, then click the ground in the picture'
  }
  'eject' { Need-Tool; Tool eject }
  'reload' {
    if (-not $NoBuild) { Invoke-Build 'plugin' }
    Need-Tool
    Tool reload --dll $dll
  }
  'cmd' { Need-Tool; & $gta6d cmd @Rest }
  'shot' {
    Need-Tool
    $out = if ($Rest) { [string]$Rest[0] } else { Join-Path $root ('build\live\shot-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.png') }
    Tool shot --out $out
  }
  'drive' { & (Join-Path $PSScriptRoot 'drive.ps1') (($Rest | ForEach-Object { [string]$_ }) -join ' ') }
  { $_ -in 'key', 'click', 'type', 'focus' } { Need-Tool; & $gta6d $Verb @Rest }
  'status' { Need-Tool; & $gta6d status }
  'log' {
    if (Test-Path $log) { Get-Content -Path $log -Tail 40 } else { Write-Host 'No log yet: the plugin has not been loaded.' }
  }
  default { throw "unknown verb '$Verb' (try: gta6 help)" }
}

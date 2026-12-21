# Double-click GTA6 Director.cmd for the menu. In PowerShell use & ".\GTA6 Director.cmd" followed by a command.
#
#   play                     attach the director to the running game, building it first if it
#                                 was never built
#   editor | scenes          open Director or its saved film picker (launcher for the menu)
#   build | test             build; build and run the offline tests
#   attach | eject           load the plugin into the running game; take it out again
#   reload                   rebuild the plugin and swap it into the running game
#   cmd <command...>         one plugin command (ping, tick, game, freecam, film, fly, ui, ...)
#   shot [file.png]          screenshot of the game window
#   drive "<steps>"          real mouse and keyboard input to the game window (scripts/drive.ps1)
#   key|click|type|focus ... synthetic input to the game window (gta6d)
#   status | log             state of the game and the plugin; the end of the plugin's log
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
  try { $state = $text | ConvertFrom-Json } catch { throw "gta6d status said: $text" }
  if (!$state.ok) { throw "Could not check the game. $text" }
  return $state
}

function Invoke-DirectorCommand {
  $text = & $gta6d cmd @args
  $reply = $text | ConvertFrom-Json
  if (!$reply.ok) { throw "Director could not run '$args'. $text" }
  return $reply
}

# Source installs only. Never prompt for credentials, block an offline launch,
# switch a branch, discard edits or run code from a different remote.
function Test-DirectorOrigin {
  if (-not (Get-Command git.exe -ErrorAction SilentlyContinue) -or
      -not (Test-Path -LiteralPath (Join-Path $root '.git'))) { return $false }
  $url = & git.exe -C $root remote get-url origin 2>$null
  return $LASTEXITCODE -eq 0 -and $url -match '^https://github\.com/Marayco/GTA6-Director(\.git)?/?$'
}

function Show-DirectorVersion {
  try {
    if (-not (Test-DirectorOrigin)) { return }
    $local = & git.exe -C $root rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { return }
    Write-Host "Build $($local.Substring(0,7))" -ForegroundColor DarkGray
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = 'git.exe'
    $info.Arguments = 'ls-remote --heads origin main'
    $info.WorkingDirectory = $root
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.CreateNoWindow = $true
    $info.EnvironmentVariables['GIT_TERMINAL_PROMPT'] = '0'
    $info.EnvironmentVariables['GCM_INTERACTIVE'] = 'Never'
    $check = [Diagnostics.Process]::Start($info)
    try {
      if (-not $check.WaitForExit(1800)) { $check.Kill(); return }
      if ($check.ExitCode -ne 0) { return }
      $remote = ($check.StandardOutput.ReadToEnd() -split '\s+')[0]
      if ($remote -match '^[a-f0-9]{40}$' -and $remote -ne $local) {
        Write-Host "GitHub main differs ($($remote.Substring(0,7))). Press U to check and update." -ForegroundColor Yellow
      }
    } finally { $check.Dispose() }
  } catch { Write-Host 'Version check unavailable.' -ForegroundColor DarkGray }
}

function Update-DirectorSource {
  if (-not (Test-DirectorOrigin)) { throw 'Update requires the original GitHub checkout.' }
  $branch = & git.exe -C $root branch --show-current
  if ($LASTEXITCODE -ne 0 -or $branch -ne 'main') { throw 'Update only works on main.' }
  $changes = & git.exe -C $root status --porcelain
  if ($LASTEXITCODE -ne 0 -or $changes) { throw 'Local edits found. Update stopped to keep your work.' }
  & git.exe -C $root fetch --no-tags origin refs/heads/main
  if ($LASTEXITCODE -ne 0) { throw 'Could not fetch main. Your working files are unchanged.' }
  & git.exe -C $root merge --ff-only FETCH_HEAD
  if ($LASTEXITCODE -ne 0) { throw 'Branches diverged. No reset or rebase was attempted.' }
  Invoke-Build 'plugin'
  Invoke-Build 'tool'
  Write-Host 'Build ready. Reopen Director to load it.' -ForegroundColor Green
}

if ($Verb -eq 'launcher') {
  Write-Host 'GTA6 Director' -ForegroundColor Cyan
  Show-DirectorVersion
  Write-Host 'Start GTA VI through Vodka and wait until you can move in game.'
  $films = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'GTA6 Director\Films'
  if (Test-Path -LiteralPath $films) {
    Write-Host 'Recent films' -ForegroundColor Cyan
    Get-ChildItem -LiteralPath $films -File -Filter '*.gta6film' |
      Sort-Object LastWriteTime -Descending | Select-Object -First 5 |
      ForEach-Object { Write-Host "  $($_.BaseName)  $($_.LastWriteTime.ToString('MMM d, HH:mm'))" }
  }
  do {
    $choice = Read-Host '[Enter] Open Director    [S] Saved scenes    [U] Update    [Q] Quit'
  } until ($choice -in '', 's', 'u', 'q')
  if ($choice -eq 'u') { Update-DirectorSource; Read-Host 'Press Enter to close' | Out-Null; exit 0 }
  if ($choice -eq 'q') { exit 0 }
  $Verb = if ($choice -eq 's') { 'scenes' } else { 'editor' }
}

switch ($Verb) {
  'help' {
    Get-Content -Path $PSCommandPath -TotalCount 16 | ForEach-Object { $_ -replace '^# ?', '' }
  }
  'check-update' { Show-DirectorVersion }
  'update' { Update-DirectorSource }
  'build' { Invoke-Build 'all' }
  'test' { Invoke-Build 'all' -tests }
  { $_ -in 'play', 'attach', 'editor', 'scenes' } {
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
      if (!$status.pipe) { throw 'Director is loaded but is not responding. Let the game finish loading and try again.' }
      Write-Host 'The director is already in the game.'
    } else {
      Tool inject --dll $dll | Out-Null
      Write-Host "The director is in the game ($($status.build))."
    }
    if ($Verb -in 'editor', 'scenes') {
      $camera = Invoke-DirectorCommand freecam state
      if ($camera.recording) { throw 'Finish your recording with F2 before opening the editor.' }
      if (!$camera.on) { Invoke-DirectorCommand freecam on | Out-Null }
      elseif (!(Invoke-DirectorCommand ui state).visible) { Invoke-DirectorCommand ui show | Out-Null }
      $deadline = [DateTime]::UtcNow.AddSeconds(12)
      do {
        Start-Sleep -Milliseconds 250
        $ui = Invoke-DirectorCommand ui state
        if ($ui.visible -and $ui.bound -and $ui.frames -gt 0) { break }
        if ([DateTime]::UtcNow -ge $deadline) { throw 'Director loaded. Return to the game and press F2 if the editor is hidden. Ctrl+O opens saved films.' }
      } while ($true)
      if ($Verb -eq 'scenes') { Invoke-DirectorCommand ui action open-film | Out-Null }
      Write-Host 'Director is ready. F2 toggles the editor. Ctrl+O opens saved films.'
      break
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
  default { throw "unknown verb '$Verb' (try the help command)" }
}

# Double-click GTA6 Director.cmd for the menu. In PowerShell use & ".\GTA6 Director.cmd" followed by a command.
#
#   play                     attach the director to the running game, building it first if it
#                                 was never built
#   editor | scenes          open Director or its saved film picker (launcher for the menu)
#   build | test             build; build and run the offline tests
#   package                  build and pack the download that needs no build tools (scripts/package.ps1)
#   attach | eject           load the plugin into the running game; take it out again
#   reload                   rebuild the plugin and swap it into the running game
#   cmd <command...>         one plugin command (ping, tick, game, freecam, film, fly, ui, ...)
#   shot [file.png]          screenshot of the game window
#   drive "<steps>"          real mouse and keyboard input to the game window (scripts/drive.ps1)
#   key|click|type|focus ... synthetic input to the game window (gta6d)
#   status | log             state of the game and the plugin; the end of the plugin's log
#   update | check-update    get the newest version from GitHub; say whether there is one
#   diagnostic [file.zip [film]]
#                            one zip for a bug report: the logs, the settings, this PC and the mods in a few lines, and a film
#
# You start the game yourself; nothing here starts or closes it. Nothing is
# ever written into the game's folder: the plugin is loaded from build\live, or from
# program\live in the ready-made download (scripts\package.ps1), which has nothing to build.

param(
  [Parameter(Position = 0)][string]$Verb = 'help',
  [switch]$NoBuild,
  [Parameter(ValueFromRemainingArguments = $true)]$Rest
)

$ErrorActionPreference = 'Stop'
# A person reads what went wrong, not where in this file it did.
trap { Write-Host $_.Exception.Message -ForegroundColor Yellow; if ($script:Gta6GivenUp) { Exit-Gta6 1 }; exit 1 }
$script:Gta6GivenUp = $false   # a part of a diagnostic: then every way out of here is Exit-Gta6 (report-facts.ps1)
function Exit-Gta6([int]$code) {
  if ($script:Gta6GivenUp) { [Console]::Out.Flush(); [Environment]::Exit($code) }
  exit $code
}
. (Join-Path $PSScriptRoot 'common.ps1')

$root = $script:Gta6Root
$packaged = Test-Gta6Packaged
$hasPendingUpdate = $packaged -and (Test-Path -LiteralPath (Join-Path $root 'program\update'))
$updateLoaded = $false
$reportLoaded = $false
if ($Verb -in 'launcher', 'check-update', 'update' -or $hasPendingUpdate) {
  . (Join-Path $PSScriptRoot 'update.ps1')
  $updateLoaded = $true
}
if ($Verb -in 'launcher', 'ask-diagnostic', 'diagnostic', 'report') {
  . (Join-Path $PSScriptRoot 'report.ps1')
  . (Join-Path $PSScriptRoot 'report-facts.ps1')
  $reportLoaded = $true
}
if ($hasPendingUpdate) { Clear-Gta6Update }
$program = if ($packaged) {
  $ownProgram = Join-Path $root 'program'
  if (Test-Gta6Writable (Join-Path $ownProgram 'live')) { $ownProgram }
  else {
    if (-not $updateLoaded) { . (Join-Path $PSScriptRoot 'update.ps1'); $updateLoaded = $true }
    Get-Gta6Program
  }
} else { Join-Path $root 'build' }
$gta6d = Join-Path $program 'tool\gta6d.exe'
$dll = Join-Path $program 'plugin\gta6director.dll'
$log = Join-Path $program 'live\gta6director.log'
$build = Join-Path $PSScriptRoot 'build.ps1'

function Invoke-Build([string]$target, [switch]$tests) {
  if ($packaged) { throw 'This is the ready-made download: there is nothing to build. The source is at https://github.com/Marayco/GTA6-Director' }
  # The game is running next to the compiler: three compiles at a time leave it its frames.
  if (-not $env:_CL_) { $env:_CL_ = '/MP3' }
  if ($tests) { & $build -Target $target } else { & $build -Target $target -NoTests }
  if ($LASTEXITCODE -ne 0) { throw "the build failed ($target)" }
}

function Need-Tool {
  if (-not (Test-Path -LiteralPath $gta6d) -or -not (Test-Path -LiteralPath $dll)) {
    if ($packaged) { throw "A file of this download is missing: $gta6d or $dll. An antivirus may have taken it; unpack the zip again." }
    Write-Host 'Building GTA6 Director (first time)...'
    Invoke-Build 'plugin'
    Invoke-Build 'tool'
  }
}

# A source checkout whose files are newer than what was built from them (an update whose build failed, a git pull):
# it is built before it is loaded, so that an old Director never goes in unnoticed.
function Update-Build {
  if ($packaged -or $NoBuild) { return }
  $built = (Get-Item -LiteralPath $dll).LastWriteTimeUtc
  $record = Join-Path $root 'build\obj\Release\last-build.txt'   # a build that found nothing to link counts too
  if (Test-Path -LiteralPath $record) {
    # From when it began: a file saved while it ran may not be in it.
    if ((Get-Content -LiteralPath $record -TotalCount 1) -match '^(plugin|all) Release (\d+)') { $built = [DateTime]::new([long]$Matches[2], [DateTimeKind]::Utc) }
  }
  $newer = 'src', 'data', 'assets', 'third_party' | ForEach-Object { Join-Path $root $_ } | Where-Object { Test-Path -LiteralPath $_ } |
    ForEach-Object { Get-ChildItem -LiteralPath $_ -Recurse -File } | Where-Object { $_.LastWriteTimeUtc -gt $built } | Select-Object -First 1
  if (-not $newer) { return }
  Write-Host 'The source is newer than the built Director. Building it...'
  try { Invoke-Build 'plugin' }
  catch { throw "The source is newer than the built Director, and building it failed: $($_.Exception.Message) To load the older build all the same, use: play -NoBuild" }
}

function Tool { & $gta6d @args; if ($LASTEXITCODE -ne 0) { throw "gta6d $($args[0]) failed" } }

# What gta6d answers: one line of JSON, in UTF-8 whatever the console is set to (a path may hold any letter).
function Read-Tool {
  $page = $null
  try { $page = [Console]::OutputEncoding; [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false } catch { }
  try { $text = (& $gta6d @args) -join "`n" }
  finally { if ($page) { try { [Console]::OutputEncoding = $page } catch { } } }
  try { $reply = $text | ConvertFrom-Json } catch { $reply = $null }
  if (-not $reply) { throw "gta6d $($args[0]) gave no answer that can be read. An antivirus may be holding it. It said: $text" }
  return $reply
}

function Get-Status {
  $state = Read-Tool status
  if (!$state.ok) { throw "Could not check the game. $($state.error)" }
  return $state
}

function Invoke-DirectorCommand {
  $reply = Read-Tool cmd @args
  if (!$reply.ok) { throw "Director could not run '$args'. $($reply.error)" }
  return $reply
}

# The menu was opened before the game: its window stays and looks again, so nothing has to be started twice. Anything
# that waiting does not mend (another build, a game run as administrator) is said, and that is the end.
function Wait-Game {
  $told = $null
  $long = [DateTime]::UtcNow.AddMinutes(2)
  while ($true) {
    $status = Get-Status
    $loading = [bool]$status.loading   # not in the program that runs it, or in none of several yet (its launcher may be one)
    if (-not $loading -and ($status.running -or $status.several)) { return }
    $now = if ($loading) { 'The game is still loading.' } else { 'The game is not running yet. Start it now.' }
    if ($now -ne $told) { Write-Host "$now Director opens by itself when you can move. Close this window to stop waiting."; $told = $now }
    if ($long -and [DateTime]::UtcNow -ge $long) {
      Write-Host $(if ($loading) { $status.why } else { 'Still waiting. If you are in the game already, the program that runs it is not one Director knows.' })
      $long = $null
    }
    Start-Sleep -Seconds 2
  }
}

# Director goes in while the game still loads, but nothing can be asked of the game before its world runs. Its scripts
# then run for half a minute behind the loading picture: the editor waits for the picture too, though not for ever, as a
# mission held at the start leaves the screen black until the editor lifts it.
function Wait-World {
  $until = [DateTime]::UtcNow.AddMinutes(20)
  $picture = $null
  $told = $false
  while ($true) {
    $reply = Read-Tool cmd game
    if ([DateTime]::UtcNow -ge $until) { return }
    if ($reply.ok) {
      $fade = Read-Tool cmd game fade
      if ($fade.ok -and -not $fade.out -and -not $fade.loading) { return }
      if (-not $picture) { $picture = [DateTime]::UtcNow.AddMinutes(2) }
      if ([DateTime]::UtcNow -ge $picture) { return }
    } elseif ($reply.error -notmatch 'did not run in time') { return }
    if (-not $told) { Write-Host 'The game is still loading, or in a menu. The editor opens by itself when you can move.'; $told = $true }
    Start-Sleep -Seconds 1
  }
}

# Loads the plugin (inject, or reload: the one that is in goes out first), and says why it cannot when it cannot.
function Add-Director([string]$how = 'inject') {
  $reply = Read-Tool $how --dll $dll
  if (!$reply.ok) { throw "Director could not be loaded: $($reply.error)" }
  if ($reply.problem) { throw "Director was loaded, but it cannot work. $($reply.problem)" }
}

# Source installs only. Never prompt for credentials, block an offline launch,
# switch a branch, discard edits or run code from a different remote.
function Test-DirectorOrigin {
  if (-not (Get-Command git.exe -ErrorAction SilentlyContinue) -or
      -not (Test-Path -LiteralPath (Join-Path $root '.git'))) { return $false }
  $url = & git.exe -C $root remote get-url origin 2>$null
  return $LASTEXITCODE -eq 0 -and $url -match '^https://github\.com/Marayco/GTA6-Director(\.git)?/?$'
}

# What is built here, by its commit.
function Get-DirectorBuild {
  try {
    if (-not (Test-DirectorOrigin)) { return }
    $local = & git.exe -C $root rev-parse HEAD
    if ($LASTEXITCODE -eq 0) { "Build $($local.Substring(0,7))" }
  } catch { }
}

# Whether GitHub has another commit: a line to show and its color, or nothing.
function Get-DirectorHint {
  try {
    if (-not (Test-DirectorOrigin)) { return }
    $local = & git.exe -C $root rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { return }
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
        @{ text = "GitHub main differs ($($remote.Substring(0,7))). Press U to check and update."; color = 'Yellow' }
      }
    } finally { $check.Dispose() }
  } catch { @{ text = 'Version check unavailable.'; color = 'DarkGray' } }
}

function Show-DirectorVersion {
  $build = Get-DirectorBuild
  if ($build) { Write-Host $build -ForegroundColor DarkGray }
  $hint = Get-DirectorHint
  if ($hint) { Write-Host $hint.text -ForegroundColor $hint.color }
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

# The ready-made download: its version, and the newer one if there is one.
function Show-DownloadVersion([int]$most = 2500) {
  Write-Host "Version $(Get-Content -LiteralPath (Join-Path $root 'program\version.txt') -TotalCount 1)" -ForegroundColor DarkGray
  $newer = Get-Gta6Update $most
  if ($newer) { Write-Host "Version $newer is out." -ForegroundColor Yellow }
  return $newer
}

# Asked for by name, GitHub gets longer to answer than the menu waits for it, and no answer is not taken for no news.
function Say-NothingNewer {
  Write-Host $(if ($script:Gta6Answered) { 'No newer version was found.' } else { 'GitHub did not answer. Check your connection and try again, or look at https://github.com/Marayco/GTA6-Director/releases' })
}

# For a report: the download's version, or the commit of a source checkout and whether files of it were changed.
function Get-ReportVersion {
  if ($packaged) { return "$(Get-Content -LiteralPath (Join-Path $root 'program\version.txt') -TotalCount 1 -ErrorAction SilentlyContinue), zip download" }
  $version = if ((Get-Content -Raw -LiteralPath (Join-Path $root 'src\plugin\commands.h') -ErrorAction SilentlyContinue) -match 'kPluginVersion\[\]\s*=\s*"([^"]+)"') { $Matches[1] } else { 'unknown' }
  $commit = 'no Git'
  if (Get-Command git.exe -ErrorAction SilentlyContinue) {
    $ErrorActionPreference = 'Continue'   # what git says on the side is no error here
    $head = & git.exe -C $root rev-parse --short HEAD 2>$null
    if ($head) { $commit = "commit $head$(if (& git.exe -C $root status --porcelain 2>$null) { ', with changes of its own' })" }
  }
  return "$version, built from source, $commit"
}

# The menu's D, and the file "Save diagnostic.cmd".
function Save-Diagnostic {
  try { Start-Gta6Report $program (Get-ReportVersion) -Ask; return }
  catch { Write-Host "The diagnostic could not be saved: $($_.Exception.GetBaseException().Message)" -ForegroundColor Yellow }
}

function Clear-Screen {
  try { if (-not [Console]::IsOutputRedirected) { Clear-Host; return } } catch { }
  Write-Host ''
}

function Show-Title([string]$here) {
  Write-Host 'GTA6 Director' -ForegroundColor Cyan -NoNewline
  Write-Host $(if ($here) { "  $here" }) -ForegroundColor DarkGray
}

# What is under the title: each part with an empty line above it, and only if there is something to say.
function Show-Start($newer, $hint) {
  if ($newer) {
    Write-Host ''
    Write-Host "$newer is out" -ForegroundColor Yellow
    Show-Gta6Notes ($script:Gta6News | Where-Object { $_.version -eq $newer }).notes
  }
  if ($hint) {
    Write-Host ''
    Write-Host $hint.text -ForegroundColor $hint.color
  }
  if (Test-Gta6EndedBadly $program) {
    Write-Host ''
    Write-Host 'The game closed unexpectedly last time. D saves a diagnostic.' -ForegroundColor Yellow
  }
  Write-Host ''
  $place = @(Get-Gta6Homes)[0]   # none before the first time
  $films = if ($place) { Join-Path $place 'Films' }
  $recent = @(if ($films -and (Test-Path -LiteralPath $films)) {
    # A folder in Films is a project; the previews and the LUTs have folders of their own there.
    $folders = @($films) + @(Get-ChildItem -LiteralPath $films -Directory | Where-Object Name -notin 'Previews', 'LUTs' | ForEach-Object FullName)
    $folders | ForEach-Object { Get-ChildItem -LiteralPath $_ -File -Filter '*.gta6film' } | Sort-Object LastWriteTime -Descending | Select-Object -First 5
  })
  if ($recent) {
    Write-Host 'Recent films' -ForegroundColor Cyan
    foreach ($film in $recent) {
      $project = if ($film.DirectoryName -ne $films) { "$($film.Directory.Name)/" }
      Write-Host "  $project$($film.BaseName)  $($film.LastWriteTime.ToString('MMM d, HH:mm'))"
    }
  } else { Write-Host 'Start the game and wait until you can move.' }   # the first time; with films the menu says it when it waits
}

# The keys in rows of three, in columns.
function Read-Menu($newer) {
  $keys = New-Object Collections.Generic.List[string]
  foreach ($k in '[Enter] Open Director', '[S] Saved scenes', '[D] Save diagnostic', '[I] Inject', '[E] Uninject') { $keys.Add($k) }
  if ($newer) { $keys.Add("[U] Update to $newer") }
  elseif ($packaged) { $keys.Add('[U] Check updates') }
  else { $keys.Add('[U] Update') }
  $keys.Add("[N] What's new")
  $keys.Add('[Q] Quit')
  $wide = 0..2 | ForEach-Object {
    $col = $_
    $max = 0
    for ($i = $col; $i -lt $keys.Count; $i += 3) {
      if ($keys[$i].Length -gt $max) { $max = $keys[$i].Length }
    }
    $max + 4
  }
  $rows = New-Object Collections.Generic.List[string]
  for ($r = 0; $r -lt $keys.Count; $r += 3) {
    $c0 = $keys[$r]
    $c1 = if ($r + 1 -lt $keys.Count) { $keys[$r + 1] } else { '' }
    $c2 = if ($r + 2 -lt $keys.Count) { $keys[$r + 2] } else { '' }
    $line = if ($c2) { "$($c0.PadRight($wide[0]))$($c1.PadRight($wide[1]))$c2" }
            elseif ($c1) { "$($c0.PadRight($wide[0]))$c1" }
            else { $c0 }
    $rows.Add($line.TrimEnd())
  }
  Write-Host ''
  for ($i = 0; $i -lt $rows.Count - 1; $i++) { Write-Host $rows[$i] }
  Write-Host "$($rows[$rows.Count - 1]): " -NoNewline
  return Read-Host
}

function Invoke-MenuInject {
  try {
    Need-Tool
    $status = Get-Status
    if (-not $status.running -or -not $status.supported) {
      Write-Host $(if ($status.why) { $status.why } else { "Director cannot go into this game ($($status.build))." }) -ForegroundColor Yellow
      return
    }
    if ($status.loaded) {
      if ($status.problem) { Write-Host "Director is loaded, but it cannot work. $($status.problem)" -ForegroundColor Yellow }
      else { Write-Host 'Director is already injected in the game.' -ForegroundColor Green }
      return
    }
    Update-Build
    Add-Director
    Write-Host "Director is injected in the game ($($status.build)). Press F2 in-game to open it." -ForegroundColor Green
  } catch {
    Write-Host $_.Exception.Message -ForegroundColor Yellow
  }
}

function Invoke-MenuEject {
  try {
    Need-Tool
    $reply = Read-Tool eject
    if (!$reply.ok) { Write-Host $reply.error -ForegroundColor Yellow; return }
    Write-Host 'Director is uninjected from the game.' -ForegroundColor Green
  } catch {
    Write-Host $_.Exception.Message -ForegroundColor Yellow
  }
}

# The last three versions with their notes, until Enter is pressed.
function Show-News {
  if (-not $script:Gta6News) { Write-Host 'Asking GitHub...' }
  $news = @(Get-Gta6News 12000)
  Clear-Screen
  Write-Host "What's new" -ForegroundColor Cyan
  Write-Host ''
  foreach ($one in $news) {
    Write-Host $one.version -ForegroundColor Cyan -NoNewline
    Write-Host "  $($one.date)" -ForegroundColor DarkGray
    Show-Gta6Notes $one.notes
    Write-Host ''
  }
  if (-not $news) {
    Write-Host "GitHub did not answer. The releases are at $script:Gta6Releases"
    Write-Host ''
  }
  Write-Host 'Press Enter to go back: ' -NoNewline
  Read-Host | Out-Null
}

# If Director is already injected into a running game, hot-reload the newly installed plugin automatically.
function Reload-IfRunning([string]$version) {
  try {
    if (-not (Test-Path -LiteralPath $gta6d) -or -not (Test-Path -LiteralPath $dll)) { return }
    $status = Get-Status
    if ($status.running -and $status.supported -and $status.loaded) {
      Write-Host "Reloading Director $version into the running game..." -ForegroundColor Cyan
      Add-Director reload
      Write-Host "Director $version is now active in the game." -ForegroundColor Green
    }
  } catch {
    Write-Host "Updated on disk; reload or restart the game to activate $version ($($_.Exception.Message))." -ForegroundColor Yellow
  }
}

if ($Verb -eq 'launcher') {
  $here = if ($packaged) { Read-Gta6VersionText } else { Get-DirectorBuild }
  Show-Title $here
  $newer = if ($packaged) { Get-Gta6Update }
  $hint = if (-not $packaged) { Get-DirectorHint }
  Show-Start $newer $hint
  do {
    $choice = Read-Menu $newer
    if ($choice -in 'd', 'r') { Save-Diagnostic }   # R until 0.2.1
    if ($choice -eq 'i') { Invoke-MenuInject }
    if ($choice -eq 'e') { Invoke-MenuEject }
    if ($choice -eq 'n') {
      Show-News
      Clear-Screen
      Show-Title $here
      Show-Start $newer $hint
    }
    if ($choice -eq 'u' -and $packaged -and -not $newer) {
      Write-Host 'Checking for updates...'
      $script:Gta6News = @()
      $newer = Get-Gta6Update 12000
      if (-not $newer) {
        Say-NothingNewer
        $choice = 'stay'
      }
    }
  } until ($choice -in '', 's', 'q' -or ($choice -eq 'u' -and ($newer -or -not $packaged)))
  if ($choice -eq 'u' -and $packaged) {
    Update-Gta6Download $newer
    Reload-IfRunning "$newer"
    Write-Host ''
    & $PSCommandPath launcher   # the new version's own menu
    Exit-Gta6 $LASTEXITCODE
  }
  if ($choice -eq 'u') { Update-DirectorSource; Read-Host 'Press Enter to close' | Out-Null; Exit-Gta6 0 }
  if ($choice -eq 'q') { Exit-Gta6 0 }
  $Verb = if ($choice -eq 's') { 'scenes' } else { 'editor' }
  Need-Tool
  Wait-Game
}

switch ($Verb) {
  'help' {
    $lines = Get-Content -LiteralPath $PSCommandPath -TotalCount 20 | ForEach-Object { $_ -replace '^# ?', '' }
    # The ready-made download builds nothing: it does not offer to.
    if ($packaged) {
      $lines = $lines | Where-Object { $_ -notmatch '^  (build \||package |reload )|was never built' } |
        ForEach-Object { $_ -replace ', building it first if it$', '' -replace '^ever written into.*$', 'ever written into the game''s folder: the plugin is loaded from program\live.' } |
        Where-Object { $_ -notmatch '^program\\live in the ready-made' }
    }
    $lines
  }
  'check-update' { if ($packaged) { if (-not (Show-DownloadVersion 12000)) { Say-NothingNewer } } else { Show-DirectorVersion } }
  'channel' {
    $want = if ($Rest) { "$($Rest[0])".Trim().ToLowerInvariant() } else { '' }
    $homeDir = if ($env:GTA6D_HOME) { $env:GTA6D_HOME } else { Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'GTA6 Director' }
    $settingsPath = Join-Path $homeDir 'settings.json'
    if ($want -notin 'stable', 'beta') {
      if (-not $updateLoaded) { . (Join-Path $PSScriptRoot 'update.ps1'); $updateLoaded = $true }
      Write-Host "Update channel: $(Get-Gta6UpdateChannel) (use 'channel beta' or 'channel stable' to switch)"
      break
    }
    [IO.Directory]::CreateDirectory($homeDir) | Out-Null
    $obj = $null
    if ([IO.File]::Exists($settingsPath)) {
      try { $obj = Get-Content -Raw -LiteralPath $settingsPath | ConvertFrom-Json } catch { $obj = $null }
    }
    if (-not $obj) { $obj = [pscustomobject]@{ format = 'gta6-director-settings'; version = 2 } }
    if ($obj.PSObject.Properties['update_channel']) { $obj.update_channel = $want }
    else { Add-Member -InputObject $obj -MemberType NoteProperty -Name 'update_channel' -Value $want }
    [IO.File]::WriteAllText($settingsPath, ($obj | ConvertTo-Json -Depth 10) + "`r`n", (New-Object Text.UTF8Encoding $false))
    Write-Host "Update channel set to $want." -ForegroundColor Green
  }
  'update' {
    if (-not $packaged) { Update-DirectorSource; break }
    $newer = Show-DownloadVersion 12000
    if ($newer) {
      Update-Gta6Download $newer
      Reload-IfRunning "$newer"
    } else { Say-NothingNewer }
  }
  'build' { Invoke-Build 'all' }
  'test' { Invoke-Build 'all' -tests }
  'package' {
    if ($packaged) { throw 'This is the ready-made download: there is nothing to pack.' }
    & (Join-Path $PSScriptRoot 'package.ps1')
  }
  { $_ -in 'play', 'attach', 'inject', 'editor', 'scenes' } {
    Need-Tool
    $status = Get-Status
    if (-not $status.running -or -not $status.supported) {
      Write-Host $(if ($status.why) { $status.why } else { "Director cannot go into this game ($($status.build)). Build it again, then try again." })
      Exit-Gta6 1
    }
    # Loaded a moment ago and still starting: with little memory free that takes a while.
    for ($i = 0; $i -lt 60 -and $status.loaded -and -not $status.pipe; $i++) {
      if ($i -eq 4) { Write-Host 'Director is loaded and still starting...' }
      Start-Sleep -Milliseconds 500
      $status = Get-Status
    }
    if ($status.loaded) {
      if (!$status.pipe) { throw 'Director is loaded but does not answer. Let the game finish loading and try again. If it stays like this, restart the game.' }
      if ($status.problem) { throw "Director is loaded, but it cannot work. $($status.problem)" }
      Write-Host 'The director is already in the game.'
      if ($packaged) {
        if (-not $updateLoaded) { . (Join-Path $PSScriptRoot 'update.ps1'); $updateLoaded = $true }
        $inside = "$((Read-Tool cmd ping).plugin)"
        $own = if ((Read-Gta6VersionText) -match '-beta') { Read-Gta6VersionText } else { "$(Get-Gta6Version)" }   # as its plugin says it
        if ($inside -and $own -and $inside -ne $own) {
          Write-Host "Updating Director in the game from $inside to $own..." -ForegroundColor Cyan
          try {
            Add-Director reload
            Write-Host "Director $own is now active in the game." -ForegroundColor Green
          } catch {
            Write-Host "It is version $inside. Restart the game to use $own." -ForegroundColor Yellow
          }
        }
      }
    } else {
      Update-Build
      # One that could not be taken out cleanly stays, idle: a new one goes in beside it.
      Add-Director
      Write-Host "The director is in the game ($($status.build))."
    }
    if ($Verb -in 'editor', 'scenes') {
      Wait-World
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
  { $_ -in 'eject', 'uninject' } {
    Need-Tool
    $reply = Read-Tool eject
    if (!$reply.ok) { throw $reply.error }
    Write-Host 'Director is out of the game.'
    $homes = [Environment]::GetFolderPath('MyDocuments'), $env:LOCALAPPDATA | Where-Object { $_ } | ForEach-Object { [IO.Path]::Combine($_, "GTA6 Director\left-behind-$($reply.pid).txt") }
    if ($reply.pid -and @($homes | Where-Object { Test-Path -LiteralPath $_ }).Count) {
      Write-Host 'The game stood still (a menu, a notice or a load), so the camera or some of the film may still be there. Load Director again and they go.'
    }
  }
  { $_ -in 'reload', 'reinject' } {
    if (-not $NoBuild -and -not $packaged) { Invoke-Build 'plugin' }
    Need-Tool
    Add-Director reload
    Write-Host 'The new Director is in the game.'
  }
  'cmd' { Need-Tool; & $gta6d cmd @Rest }
  'shot' {
    Need-Tool
    $out = if ($Rest) { [string]$Rest[0] } else { Join-Path $program ('live\shot-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.png') }
    Tool shot --out $out
  }
  'drive' { & (Join-Path $PSScriptRoot 'drive.ps1') (($Rest | ForEach-Object { [string]$_ }) -join ' ') }
  { $_ -in 'key', 'click', 'type', 'focus' } { Need-Tool; & $gta6d $Verb @Rest }
  'status' { Need-Tool; & $gta6d status }
  'ask-diagnostic' { Save-Diagnostic }   # Save diagnostic.cmd
  { $_ -in 'diagnostic', 'report' } { Start-Gta6Report $program (Get-ReportVersion) $(if ($Rest) { [string]@($Rest)[0] }) $(if (@($Rest).Count -gt 1) { [string]@($Rest)[1] }) }
  'log' {
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Tail 40 } else { Write-Host 'No log yet: the plugin has not been loaded.' }
  }
  default { throw "unknown verb '$Verb' (try the help command)" }
}
if ($script:Gta6GivenUp) { Exit-Gta6 0 }

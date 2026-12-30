# What report.txt in the diagnostic (report.ps1) says of the setup and of what does not work: a summary out of the logs, the
# program that runs the game, the mods beside it and the libraries in it, the World page, and the settings that were changed.
# Dot-sourced by gta6.ps1, after report.ps1.
#
# Everything is only read. Of other programs' files it gives names, sizes, dates and versions, never what is in them. Every
# part is read at the same time as the others and has a limit of its own: one that takes longer is left out with a word, so
# that a game or a Windows service that does not answer holds nothing up. Without the game most of it comes from the log.

# Libraries of Windows that a mod puts beside a program under the same name, so that the program loads the mod's.
$script:Gta6Proxies = 'dxgi', 'd3d9', 'd3d11', 'd3d12', 'version', 'winmm', 'dinput8', 'dsound', 'winhttp', 'xinput1_3', 'xinput1_4', 'xinput9_1_0'
$script:Gta6PluginFolders = 'plugins', 'scripts', 'mods', 'asi', 'addons', '.vise-hot', 'reshade-shaders'

# ---- Parts read side by side ----

$script:Gta6Pool = $null

function Get-Gta6Pool {
  if ($null -eq $script:Gta6Pool) {
    $state = [Management.Automation.Runspaces.InitialSessionState]::CreateDefault2()
    foreach ($one in Get-ChildItem function: | Where-Object { $_.Name -like '*-Gta6*' }) {
      $state.Commands.Add((New-Object Management.Automation.Runspaces.SessionStateFunctionEntry $one.Name, $one.Definition))
    }
    foreach ($one in Get-Variable -Name 'Gta6*' -ErrorAction SilentlyContinue | Where-Object { $_.Name -ne 'Gta6Pool' }) {
      $state.Variables.Add((New-Object Management.Automation.Runspaces.SessionStateVariableEntry $one.Name, $one.Value, ''))
    }
    $pool = [Management.Automation.Runspaces.RunspaceFactory]::CreateRunspacePool($state)
    [void]$pool.SetMinRunspaces(1)
    [void]$pool.SetMaxRunspaces(4)
    $pool.Open()
    $script:Gta6Pool = $pool
  }
  return $script:Gta6Pool
}

function Close-Gta6Pool {
  if ($null -ne $script:Gta6Pool) {
    if (-not $script:Gta6GivenUp) {
      try { $script:Gta6Pool.Dispose() } catch { }
    }
    $script:Gta6Pool = $null
  }
}

# Runs a script block by itself on the shared pool, with the functions of these scripts. Receive-Gta6Part gives what it said in its time.
function Start-Gta6Part([int]$seconds, [scriptblock]$what, [object[]]$with = @()) {
  $shell = [PowerShell]::Create()
  $shell.RunspacePool = Get-Gta6Pool
  [void]$shell.AddScript('param($what, $with) $ErrorActionPreference = "Stop"; & ([scriptblock]::Create($what)) @with').AddArgument("$what").AddArgument($with)
  $in = New-Object 'Management.Automation.PSDataCollection[psobject]'
  $in.Complete()
  $out = New-Object 'Management.Automation.PSDataCollection[psobject]'
  [pscustomobject]@{ shell = $shell; out = $out; run = $shell.BeginInvoke($in, $out); clock = [Diagnostics.Stopwatch]::StartNew(); seconds = $seconds; said = ''; done = $null }
}

# What it gave, all of it or as far as it came; `said` tells what was wrong.
function Receive-Gta6Part($part) {
  if ($null -eq $part) { return }
  if ($null -eq $part.done) {
    $left = [Math]::Max(0, $part.seconds * 1000 - $part.clock.ElapsedMilliseconds)
    if ($part.run.AsyncWaitHandle.WaitOne([int]$left)) {
      try { [void]$part.shell.EndInvoke($part.run) } catch { $part.said = "(could not be read: $($_.Exception.GetBaseException().Message))" }
      $part.done = @($part.out.ReadAll())
      $part.shell.Dispose()
    } else {
      $part.said = "(took longer than $($part.seconds) seconds: the rest is left out)"
      $part.done = @($part.out.ReadAll())
      [void]$part.shell.BeginStop($null, $null)   # not waited for: a call into Windows does not stop
      $script:Gta6GivenUp = $true
    }
  }
  $part.done
}

# Ends the program. PowerShell itself would wait for a part that was given up and still runs.
function Exit-Gta6([int]$code) {
  if ($script:Gta6GivenUp) { [Console]::Out.Flush(); [Environment]::Exit($code) }
  exit $code
}

# ---- The log ----

function ConvertTo-Gta6Time([string]$text) {
  $time = [DateTime]::MinValue
  if ([DateTime]::TryParseExact($text, 'yyyy-MM-ddTHH:mm:ss', [Globalization.CultureInfo]::InvariantCulture, 'None', [ref]$time)) { return $time }
}

# The end of a log, and of all before it only the lines that say how a session began, what is off in it and how it ended.
function Read-Gta6Log([string]$path, [long]$most) {
  $before = ''
  $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
  try {
    if ($file.Length -gt $most) {
      $bytes = New-Object byte[] ([Math]::Min(32MB, $file.Length - $most))
      if ($file.Length - $most -gt $bytes.Length) { $file.Position = $file.Length - $most - $bytes.Length }
      $have = 0
      while ($have -lt $bytes.Length -and ($got = $file.Read($bytes, $have, $bytes.Length - $have)) -gt 0) { $have += $got }
      $early = [regex]::Matches([Text.Encoding]::UTF8.GetString($bytes, 0, $have), "(?m)^\d{4}-[^\r\n\]]{1,60}\] (?:loaded |refusing|host: |in the game: |off: |works again: |unloading |window: the game is asked|fatal: |population: |hang: |$script:Gta6Reasons)[^\r\n]*|^[^\r\n]*(?:could not be|cannot be|not where|not offered)[^\r\n]*|^[^\r\n]*(?=\r?\n[^\r\n\]]{1,60}\] loaded \d)")
      $before = (@($early | ForEach-Object Value) -join "`n") + "`n"
    }
  } finally { $file.Dispose() }
  return $before + (Read-Gta6Tail $path $most) + "`n"
}

# How the lines begin in which versions up to 0.2.2 say why something is off. Later ones say "off: <part>: <reason>"
# (src/core/health.h OffBook), and "works again: <part>".
$script:Gta6Reasons = "tick: (?:Another script mod|The game's script function|cannot route|PLAYER_PED_ID, GET_FRAME_COUNT)|interface: (?:the swap chain|Direct3D 12 gives|Windows gives|Dear ImGui cannot|cannot route)|" +
  "depth: |grade: (?:Direct3D 12 gives|the picture's format|Could not allocate)|overlays: not drawn: |controller: (?:Windows has no|holding the game's controls|this build of the game|the game's controls)|" +
  'movement: not taken(?!: the game showed no pose)|mission: cannot|studio lights: not offered'
# ... and which part each beginning is of, as the later ones call it.
$script:Gta6ReasonParts = @{ 'tick' = "the game's scripts (tick)"; 'interface' = 'picture (the editor on screen)'; 'depth' = 'depth of the picture'; 'grade' = 'look (colours and grain)'; 'overlays' = 'overlays'
  'controller' = 'controller'; 'movement' = 'recorded movement'; 'mission' = 'holding missions back'; 'studio lights' = 'studio lights' }

# Whether a line of the log says once more what is known better of one of these parts: it is there still when the part works
# again. A line on a routine does not name its part: `routines` says whether those go too.
function Test-Gta6SaidOf([string]$line, $parts, [bool]$routines) {
  if ($line -match '^routines: (?:no call of |.*(?:is not as 1\.0\.2\.1|could not be hooked|: it stays out))') { return $routines }
  return $line -match "^(?:$script:Gta6Reasons)" -and $script:Gta6ReasonParts[($line -split ':')[0]] -in $parts
}

# The game starts, recordings, notices, faults and what could not be done, out of the plugin's logs.
function Read-Gta6Story([string]$live) {
  $text = ''
  foreach ($name in @{ is = 'gta6director.log.old'; most = 2MB }, @{ is = 'gta6director.log'; most = 6MB }) {
    try { $text += Read-Gta6Log (Join-Path $live $name.is) $name.most } catch { }
  }
  $starts = New-Object Collections.ArrayList
  $takes = New-Object Collections.ArrayList
  $notices = New-Object Collections.ArrayList
  $faults = [ordered]@{}
  $exe = ''
  $before = ''
  $of = @{}      # the last start of each process
  $waits = [ordered]@{}   # processes a mod loader started Director in, and no game was there yet
  $new = { param($at, $id, $index) [pscustomobject]@{ at = $at; id = $id; version = ''; host = ''; index = $index; last = $at; out = $false; closed = $false; fatal = ''; refused = ''; cut = $false; waited = $false
      modules = New-Object Collections.ArrayList; problems = New-Object Collections.ArrayList; off = [ordered]@{}; told = @{}; hooks = New-Object Collections.ArrayList; city = ''; cityWhy = ''; parked = ''; memory = '' } }
  $take = $null
  $stand = $null   # the last time the game stood still (src/plugin/hang_watch.h)
  $line = '(?m)^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)\.\d+ \[pid (\d{1,10})\] ((?:loaded |host: |in the game: |unloading |not taken out|refusing|window: the game is asked|fatal: |take started|take ended: |take dropped|' +
    "take: [^\r\n]{1,120} (?:kept|discarded)|  (?:person|vehicle) 0x|recording: |movement: |poser: |routines: |record: a |population: |pass: notice: |switched off|off: |works again: |hang: |memory: |another copy of Director|$script:Gta6Reasons)[^\r\n]*|" +
    '[^\r\n]*(?:faulted|could not be|cannot be|not where|not offered)[^\r\n]*)'
  foreach ($match in [regex]::Matches($text, $line)) {
    $at = ConvertTo-Gta6Time $match.Groups[1].Value
    if (-not $at) { continue }
    $id = [long]$match.Groups[2].Value
    $says = $match.Groups[3].Value
    $start = $of[$id]
    if ($says -like 'loaded by a mod loader*') { $waits["$id"] = & $new $at $id $match.Index; $waits["$id"].waited = $true; continue }
    if ($says -like 'another copy of Director*') { $waits.Remove("$id"); continue }
    if ($says -match '^loaded (\d\S*) in (.+?)(:|$)|^refusing') {
      $start = & $new $at $id $match.Index
      if ($matches[1]) { $start.version = $matches[1]; $start.host = $matches[2] } else { $start.refused = $says -replace '^refusing:?\s*', '' }
      $of[$id] = $start
      $waits.Remove("$id")
      [void]$starts.Add($start)
      $before = $says
      continue
    }
    if (-not $start -and -not $waits.Contains("$id") -and $says -notlike 'loaded *') {
      # Its beginning is not in the log.
      $start = & $new $at $id $match.Index
      $start.cut = $true
      $of[$id] = $start
      [void]$starts.Add($start)
    }
    if ($says -match '^off: (.+?): (.+?)\s*$') { if ($start) { $start.told[$matches[1]] = $true; $start.off.Remove($matches[1]); $start.off[$matches[1]] = $matches[2] }; continue }
    if ($says -match '^works again: (.+?)\s*$') { if ($start) { $start.told[$matches[1]] = $true; $start.off.Remove($matches[1]) }; continue }
    if ($says -like 'hang: *') {
      if ($says -match '^hang: (?:the game stands still|asked for)' -or -not $stand -or $stand.id -ne $id) {
        $stand = [pscustomobject]@{ at = $at; id = $id; version = "$($start.version)"; lines = New-Object Collections.ArrayList }
      }
      [void]$stand.lines.Add($says.Substring(6))
      continue
    }
    if ($says -match '^memory: (.+? private\b.+?)\s*$') { if ($start) { $start.memory = $matches[1] }; continue }
    if ($says -match '^host: (.+)$') { $exe = $matches[1].Trim() }
    elseif ($says -match '^in the game: (.+)$') { if ($start) { foreach ($one in $matches[1] -split ', ') { [void]$start.modules.Add($one) } } }
    elseif ($says -like 'unloading *') { if ($start) { $start.out = $true } }
    elseif ($says -like 'window: the game is asked*') { if ($start) { $start.closed = $true } }
    elseif ($says -match '^take started') {
      $take = [pscustomobject]@{ at = $at; seconds = ''; ticks = 0; driven = 0; vehicle = ''; around = -1; people = 0; vehicles = 0; came = ''; tracks = -1; why = ''; from = ''; own = ''; shots = 0; ended = ''; fate = '' }
      [void]$takes.Add($take)
    }
    elseif ($says -like 'pass: notice: *') { [void]$notices.Add([pscustomobject]@{ at = $at; says = $says.Substring(14) }) }
    elseif ($take -and $says -match '^take ended: ([\d.]+) s, (\d+) ticks, (\d+) of the character, (\d+) of a vehicle, (\d+) others around; (.*)$') {
      $take.seconds = $matches[1]; $take.ticks = [double]$matches[2]; $take.driven = [double]$matches[4]; $take.around = [long]$matches[5]; $take.ended = $matches[6]
    }
    elseif ($take -and $says -like 'take dropped*') { $take.fate = 'dropped, as Director was taken out of the game' }
    elseif ($take -and $says -match '^take: .+ (kept|discarded)') { $take.fate = $matches[1] }
    elseif ($take -and $says -like '  person 0x*') { $take.people++ }
    elseif ($take -and $says -like '  vehicle 0x*') { $take.vehicles++ }
    elseif ($take -and $says -like 'record: a shot *') { $take.shots++ }
    elseif ($take -and $says -match "^recording: (.+?) is the film's vehicle \d+, ") { $take.vehicle = $matches[1] }
    elseif ($take -and $says -match '^recording: (\d+) of the (\d+) people and vehicles') { $take.came = "$($matches[1]) of $($matches[2]) came into the film" }
    elseif ($take -and $says -match '^movement: (\d+) tracks, ') { $take.tracks = [long]$matches[1] }
    elseif ($take -and $says -match '^movement: not taken: (.+?)\s*$') { $take.why = $matches[1] }
    elseif ($take -and $says -match '^movement: (?:not taken from here on: |(?=it reached memory))(.+?)\s*$') { $take.from = $matches[1] }
    elseif ($take -and $says -match '^movement: \d+ MB are taken') { $take.from = 'there was no more room for it' }
    elseif ($take -and $says -match '^movement: the own character is not followed: (.+?)\s*$') { $take.own = $matches[1] }
    elseif ($start -and $says -match "^population: the city's people and traffic (?:are )?(held back|hidden while the camera is on|left to the game)( \((.+)\))?\s*$") {
      $start.city = $matches[1]
      $start.cityWhy = "$($matches[3])"
      if (-not $start.cityWhy -and $matches[1] -eq 'held back' -and $before -match 'came into the film') { $start.cityWhy = "a recording brought the street's people and traffic into the film" }
    }
    elseif ($start -and $says -like 'population: the film holds a recorded street*') { $start.cityWhy = 'the open film holds a recorded street' }
    elseif ($start -and $says -match '^population: held back, as the person') { $start.cityWhy = 'as the person last left World > Game people' }
    elseif ($start -and $says -match '^population: the parked cars around are (.+)$') { $start.parked = $matches[1] }
    if ($start -and $says -like 'fatal: *' -and -not $start.fatal) { $start.fatal = $says }
    if ($says -match '^fatal: |faulted' -and $says -notlike 'pass: *') {
      if (-not $faults.Contains($says)) { $faults[$says] = [pscustomobject]@{ says = $says; times = 0; at = $at } }
      $faults[$says].times++
      $faults[$says].at = $at
    } elseif ($start -and $says -like 'routines: *' -and $says -notmatch 'is not as 1\.0\.2\.1|stays out|could not be hooked|: no call of ') {
      if (-not $start.hooks.Contains($says)) { [void]$start.hooks.Add($says) }
    } elseif ($start -and $says -match "^(?:$script:Gta6Reasons)|^switched off|^not taken out|^routines: |could not be|cannot be|not where|not offered" -and $says -notmatch '^pass: |^switched off.*: nothing\s*$') {
      if (-not $start.problems.Contains($says)) { [void]$start.problems.Add($says) }
    }
    $before = $says
  }
  # What "off:" and "works again:" say of a part goes before its other lines, those from before it too.
  foreach ($start in $starts) { if ($start.told.Count) { $start.problems = @($start.problems | Where-Object { -not (Test-Gta6SaidOf $_ $start.told.Keys (-not $start.off.Count)) }) } }
  if ($waits.Count) { $starts = @(@($starts) + @($waits.Values) | Sort-Object index) }
  # When each was last heard of: the last line before the next start.
  for ($i = 0; $i -lt $starts.Count; $i++) {
    $to = if ($i + 1 -lt $starts.Count) { $starts[$i + 1].index } else { $text.Length }
    $from = [Math]::Max($starts[$i].index, $to - 8000)
    $seen = [regex]::Match($text.Substring($from, $to - $from), '(?m)^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)\.\d+ ', 'RightToLeft')
    $last = if ($seen.Success) { ConvertTo-Gta6Time $seen.Groups[1].Value }
    if ($last) { $starts[$i].last = $last }
  }
  [pscustomobject]@{ exe = $exe; starts = @($starts | Select-Object -Last 8); takes = @($takes | Select-Object -Last 10); notices = @($notices | Select-Object -Last 30)
    faults = @($faults.Values | Select-Object -Last 12); stand = $stand }
}

# The number of a process as an event has it: a number on this Windows, the digits in base 16 on older ones.
function ConvertTo-Gta6ProcessId($value) {
  if ($value -is [ValueType]) { return [long]$value }
  try { return [Convert]::ToInt64(("$value" -replace '^0x', ''), 16) } catch { return 0 }
}

# What Windows wrote down of a program that ran the game, in fields: the text itself is in the PC's language.
function Get-Gta6CrashFacts {
  foreach ($event in Get-Gta6Events 7) {
    $p = @($event.Properties | ForEach-Object { "$($_.Value)" })
    $hang = $event.ProviderName -eq 'Application Hang'
    if (-not $p.Count -or $p[0] -notin $script:Gta6Hosts) { continue }
    $id = ConvertTo-Gta6ProcessId $event.Properties[$(if ($hang) { 2 } else { 8 })].Value
    [pscustomobject]@{ at = $event.TimeCreated; hang = $hang; id = $id; module = $(if (-not $hang) { $p[3] }); code = $(if (-not $hang) { '0x' + ($p[6] -replace '^0x', '') })
      path = $(if ($hang) { $p[5] } else { $p[10] }) }
  }
}

# ---- The program that runs the game, and what is beside it ----

# The day a program was linked, from its header. Nothing for one that has no date there.
function Get-Gta6HeaderDate([string]$path) {
  $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
  try {
    $read = New-Object IO.BinaryReader $file
    $file.Position = 0x3C
    $file.Position = $read.ReadUInt32() + 8
    $date = (New-Object DateTime 1970, 1, 1).AddSeconds($read.ReadUInt32())
    if ($date.Year -ge 2015 -and $date -lt (Get-Date).AddDays(2)) { return $date }
  } catch { } finally { $file.Dispose() }
}

function Get-Gta6HostVersion([string]$exe, [string]$title) {
  $own = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
  $says = "$($own.ProductVersion)".Trim()
  if (-not $says) { $says = "$($own.FileVersion)".Trim() }
  if ($says -and $says -notmatch '^[0., ]+$') { return "$says (the file's own)" }
  $folder = Split-Path -Parent $exe
  $name = [IO.Path]::GetFileNameWithoutExtension($exe)
  foreach ($file in Get-ChildItem -LiteralPath $folder -File -Filter 'CHANGELOG*' -ErrorAction SilentlyContinue) {
    $newest = [regex]::Match((Read-Gta6Head $file.FullName 256KB), '(?m)^\s{0,3}(?:#{1,4}\s*)\W?(?:version\s*)?v?(\d+(?:\.\d+)+[\w.+-]*)', 'IgnoreCase')
    if ($newest.Success) { return "$($newest.Groups[1].Value) (the newest in its $($file.Name))" }
  }
  $named = [regex]::Match($title, "$([regex]::Escape($name))\D{0,12}?v?(\d+\.\d+[\w.-]*)(?!\S*\s*(?:fps|ms))", 'IgnoreCase')
  if ($named.Success) { return "$($named.Groups[1].Value) (its window's title)" }
  $places = @($folder) + @($env:APPDATA, $env:LOCALAPPDATA | Where-Object { $_ } | ForEach-Object { Get-ChildItem -LiteralPath $_ -Directory -Filter "*$name*" -ErrorAction SilentlyContinue } | ForEach-Object { $_.FullName; Join-Path $_.FullName 'logs' })
  $logs = @($places | Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { Get-ChildItem -LiteralPath $_ -File -Filter '*.log' -ErrorAction SilentlyContinue } | Sort-Object LastWriteTime -Descending | Select-Object -First 6)
  foreach ($file in $logs) {
    # Only on a line that names it: such a log has the versions of other programs too.
    try { $named = [regex]::Match((Read-Gta6Head $file.FullName 256KB), "\b$([regex]::Escape($name))\b[^\r\n]{0,40}?version\W{0,3}v?(\d+\.\d+[\w.-]*)", 'IgnoreCase') } catch { continue }
    if ($named.Success) { return "$($named.Groups[1].Value) (its log)" }
  }
  return 'not known'
}

function Read-Gta6Head([string]$path, [int]$most) {
  $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
  try {
    $bytes = New-Object byte[] ([Math]::Min($most, $file.Length))
    $have = $file.Read($bytes, 0, $bytes.Length)
    return [Text.Encoding]::UTF8.GetString($bytes, 0, $have)
  } finally { $file.Dispose() }
}

# The words of a command line, without the program itself.
function Split-Gta6Line([string]$line) {
  @([regex]::Matches($line, '(?:"[^"]*"|[^\s"])+') | ForEach-Object { $_.Value -replace '"', '' }) | Select-Object -Skip 1
}

# Its options as they can be shown: of a path the name of a program or a settings file alone, and of the rest only small
# numbers, sizes and words that say how something is set. Anything else may be a name, a key or an account.
function Get-Gta6Options([string]$line) {
  $private = '(?i)user|name|nick|player|token|key|pass|pwd|auth|account|mail|login|secret|ticket|session|invite|(^|[-_/])id$'
  $file = '^[\w .()+-]+\.(exe|dll|asi|toml|json|ini|cfg|ya?ml|bin|lua|js|log)$'
  $plain = '^(?i:-?\d{1,6}([.,]\d{1,4})?(%|x|k|m|g|kb|mb|gb|hz|ms|s)?|\d{2,5}x\d{2,5}|on|off|true|false|yes|no|auto|none|default|enabled?|disabled?|low|medium|high|ultra|debug|release|info|warn(ing)?|error|trace|' +
    'full-?screen|windowed|borderless|vulkan|d3d1[12]|dx1[12]|dlss|fsr\d?|xess|taa|quality|balanced|performance)$'
  $value = { param($text)
    if ($text -match '://|[?@]') { return '(left out)' }
    if ($text -match '[\\/]') { $last = ($text -split '[\\/]')[-1]; return "(a path)$(if ($last -match $file) { "\$last" })" }
    if ($text -match $plain -or $text -match $file) { return $text }
    return '(left out)'
  }
  $hide = $false
  foreach ($word in Split-Gta6Line $line) {
    if ($word -match '^(--?[A-Za-z][\w.-]*|/[A-Za-z][\w.-]*)([=:](.*))?$') {
      $option, $with, $is = $matches[1], $matches[2], $matches[3]
      $hide = $option -match $private
      if ($with) { "$option=$(if ($hide) { '(left out)' } else { & $value $is })"; $hide = $false } else { $option }
    } else {
      if ($hide) { '(left out)' } else { & $value $word }
      $hide = $false
    }
  }
}

function Get-Gta6HostFacts([string]$exe, [int]$id, [string]$name, [string]$title, $cmdLine = $null) {
  if (-not $exe) { 'Host            not known: no game is open, and the log does not name it'; return }
  $leaf = Split-Path -Leaf $exe
  "Host            $(if ($name) { "$name ($leaf)" } else { $leaf }), in $(Split-Path -Parent $exe)"
  if (-not (Test-Path -LiteralPath $exe)) { '                its file is not there any more'; return }
  "  Version       $(Get-Gta6HostVersion $exe $title)"
  $file = Get-Item -LiteralPath $exe
  $made = Get-Gta6HeaderDate $exe
  "  File          $($file.Length) bytes, $(if ($made) { "made $(Format-Gta6Date $made 'yyyy-MM-dd HH:mm') UTC by its header" } else { "no date in its header, changed $(Format-Gta6Date $file.LastWriteTime 'yyyy-MM-dd HH:mm')" })"
  if ($id) {
    $line = if ($null -ne $cmdLine) { "$cmdLine" } else { "$((Get-CimInstance Win32_Process -Filter "ProcessId=$id" -ErrorAction SilentlyContinue).CommandLine)" }
    "  Options       $(if ($line) { $options = @(Get-Gta6Options $line); if ($options) { $options -join ' ' } else { 'none' } } else { 'could not be read' })"
  }
  "  SHA-256       $(Get-Gta6Hash $exe)"
}

# A file's product and version, as it says of itself. Nothing for one that does not.
function Get-Gta6Says([string]$path) {
  try { $of = [Diagnostics.FileVersionInfo]::GetVersionInfo($path) } catch { return '' }
  $version = @("$($of.FileVersion)", "$($of.ProductVersion)" | ForEach-Object { $_.Trim() -replace ',\s*', '.' } | Where-Object { $_ -and $_ -notmatch '^[0.]+$' }) | Select-Object -First 1
  return (@("$($of.ProductName)".Trim(), $version) | Where-Object { $_ }) -join ' '
}

# One file by its name, size, date, product and version.
function Get-Gta6FileLine([IO.FileInfo]$file, [string]$shown) {
  $says = Get-Gta6Says $file.FullName
  $stands = $file.BaseName -in $script:Gta6Proxies -and $file.Extension -eq '.dll'
  "  $shown  $($file.Length) bytes  $(Format-Gta6Date $file.LastWriteTime 'yyyy-MM-dd')$(if ($says) { "  $says" })$(if ($stands) { "  (is loaded in place of Windows' own library of that name)" })"
}

# Libraries and plugins beside the host and beside the game, and in the folders plugins are kept in.
function Get-Gta6ModFiles([string]$exe, [int]$id, $cmdLine = $null) {
  if (-not $exe) { return }
  $folders = New-Object Collections.Generic.List[string]
  $folders.Add((Split-Path -Parent $exe))
  if ($id) {
    $line = if ($null -ne $cmdLine) { "$cmdLine" } else { "$((Get-CimInstance Win32_Process -Filter "ProcessId=$id" -ErrorAction SilentlyContinue).CommandLine)" }
    foreach ($word in Split-Gta6Line $line) {
      if ($word -match '([A-Za-z]:\\[^<>|*?"]+)$') {
        $path = $matches[1].TrimEnd('\')
        try { if (Test-Path -LiteralPath $path -PathType Container) { $folders.Add($path) } elseif (Test-Path -LiteralPath $path) { $folders.Add((Split-Path -Parent $path)) } } catch { }
      }
    }
  }
  'Beside the game: every library and plugin there. Which of them came with the host or the game cannot be told for sure.'
  $most = 80
  $count = 0
  foreach ($folder in $folders | Select-Object -Unique | Select-Object -First 4) {
    if (-not (Test-Path -LiteralPath $folder)) { continue }
    "In $folder"
    $files = New-Object Collections.Generic.List[IO.FileInfo]
    foreach ($f in Get-ChildItem -LiteralPath $folder -File -Force -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.dll', '.asi' }) { $files.Add($f) }
    foreach ($name in $script:Gta6PluginFolders) {
      $place = Join-Path $folder $name
      if (Test-Path -LiteralPath $place) {
        foreach ($f in Get-ChildItem -LiteralPath $place -File -Force -Recurse -Depth 2 -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.dll', '.asi', '.lua', '.js' }) { $files.Add($f) }
      }
    }
    if ($files.Count -eq 0) { '  none' }
    foreach ($file in $files) {
      if (++$count -le $most) { Get-Gta6FileLine $file $file.FullName.Substring($folder.TrimEnd('\').Length + 1) }
    }
  }
  if ($count -gt $most) { "  and $($count - $most) more" }
}

# Every library in the game that is not Windows' own.
function Get-Gta6GameModules([int]$id) {
  $game = Get-Process -Id $id
  $folder = Split-Path -Parent $game.MainModule.FileName
  $all = @($game.Modules | Where-Object { $_.FileName -and -not $_.FileName.StartsWith("$env:WINDIR\", 'OrdinalIgnoreCase') -and
    -not $_.FileName.StartsWith("$env:ProgramData\Microsoft\Windows Defender\", 'OrdinalIgnoreCase') })
  "In the game now: $($all.Count) libraries that are not Windows' own"
  foreach ($module in $all) {
    $says = Get-Gta6Says $module.FileName
    $place = Split-Path -Parent $module.FileName
    $where = if ($place -eq $folder) { '' } elseif ($place.StartsWith("$folder\", 'OrdinalIgnoreCase')) { "  in $($place.Substring($folder.Length + 1))" } else { "  from $place" }
    "  $(Split-Path -Leaf $module.FileName)$(if ($says) { "  $says" })$where"
  }
}

# ---- The settings ----

function Get-Gta6Leaves($value, [string]$path, $into) {
  foreach ($one in $value.PSObject.Properties) {
    $name = if ($path) { "$path.$($one.Name)" } else { $one.Name }
    if ($one.Value -is [Management.Automation.PSCustomObject]) { Get-Gta6Leaves $one.Value $name $into } else { $into[$name] = $one.Value }
  }
}
function Get-Gta6Shown($value) {
  if ($value -is [string]) { return $value }
  if ($value -is [Array]) { return ConvertTo-Json -Compress -InputObject ([object[]]$value) }
  return ConvertTo-Json -Compress -InputObject $value
}

# Those that are not as Director has them at first. What it keeps for itself (panels, favourites, the order of lists) is no setting.
function Get-Gta6ChangedSettings([string]$exe) {
  $file = Get-Gta6Homes | ForEach-Object { Join-Path $_ 'settings.json' } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
  if (-not $file) { return '  none: there is no settings file' }
  try { $own = [IO.File]::ReadAllText($file) | ConvertFrom-Json } catch { return '  the settings file cannot be read as one' }
  $first = $null
  try { $first = (Read-Gta6Answer $exe 'defaults' 4 | ConvertFrom-Json).settings } catch { }
  if (-not $first) { return '  not known: gta6d did not say what they are at first. The file is in settings' }
  $mine = [ordered]@{}
  $plain = [ordered]@{}
  Get-Gta6Leaves $own '' $mine
  Get-Gta6Leaves $first '' $plain
  $said = 0
  foreach ($name in $mine.Keys) {
    if ($name -match '^(format|version|panels|shelf|scenes|project|cast_stars|place_stars)($|\.)') { continue }
    $a = $mine[$name]
    $b = $plain[$name]
    if ($a -is [ValueType] -and $b -is [ValueType] -and $a -isnot [bool] -and $b -isnot [bool]) {
      if ([Math]::Abs([double]$a - [double]$b) -le 0.0001 * [Math]::Max(1, [Math]::Abs([double]$b))) { continue }
    } elseif ((Get-Gta6Shown $a) -ceq (Get-Gta6Shown $b)) { continue }
    $said++
    "  $name = $(Get-Gta6Shown $a)$(if ($plain.Contains($name)) { "   (at first $(Get-Gta6Shown $b))" })"
  }
  if (-not $said) { '  none' }
}

# ---- What the plugin answers ----

# Sends a list of commands over one `gta6d batch` process and one pipe connection. Returns $null when batch is not
# supported (e.g. older gta6d or test stand-in) or if the batch did not produce one reply per command in time.
function Read-Gta6Batch([string]$exe, [string[]]$asks, [int]$seconds) {
  if (-not $asks.Count -or $seconds -lt 1) { return $null }
  try {
    $utf8 = New-Object Text.UTF8Encoding $false
    $perCmd = [Math]::Min(6000, $seconds * 1000)
    $start = New-Object Diagnostics.ProcessStartInfo $exe, "batch --timeout $perCmd"
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.StandardOutputEncoding = $utf8
    $run = [Diagnostics.Process]::Start($start)
    try {
      $said = $run.StandardOutput.ReadToEndAsync()
      try {
        $writer = New-Object IO.StreamWriter $run.StandardInput.BaseStream, $utf8
        foreach ($ask in $asks) { $writer.WriteLine($ask) }
        $writer.Flush()
        $writer.Close()
      } catch { }
      if (-not $run.WaitForExit($seconds * 1000)) {
        try { $run.Kill() } catch { }
        return $null
      }
      $run.WaitForExit()
      $raw = $said.Result
      if ([string]::IsNullOrWhiteSpace($raw)) { return $null }
      $got = @($raw -split '\r?\n' | Where-Object { $_.Length -gt 0 })
      if ($got.Count -ne $asks.Count) { return $null }
      if ($got[0] -match '"error"\s*:\s*"unknown verb:\s*batch|"asked"\s*:\s*"batch\b') { return $null }
      return , $got
    } finally { $run.Dispose() }
  } catch { return $null }
}

# The questions a diagnostic asks, their answers for now.txt, and the plugin's `health` among them. All of them together have
# `limit` seconds: a game that stood still for one may answer the next.
function Read-Gta6Questions([string]$exe, [int]$limit = 30) {
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $lines = New-Object Collections.Generic.List[string]
  $health = $null
  $stop = ''
  $stands = $false
  $baseAsks = 'ping', 'health', 'ui state', 'freecam state', 'film state', 'record state', 'movement state', 'video state', 'overlay', 'hud state', 'mission state', 'tick state'
  $needScripts = 'scripts state', 'game state', 'game fade', 'insides state'
  $useBatch = $true

  $askOneByOne = { param([string[]]$group)
    foreach ($ask in $group) {
      $left = $limit - [int]$clock.Elapsed.TotalSeconds
      if (-not $stop -and $left -lt 1) { $stop = "(not asked: $limit seconds are over)" }
      if ($stop) { $lines.Add(''); $lines.Add("> $ask"); $lines.Add($stop); continue }
      $said = Read-Gta6Answer $exe "cmd $ask" ([Math]::Min(6, $left))
      $lines.Add(''); $lines.Add("> $ask"); $lines.Add($said)
      if ($ask -eq 'health') {
        try { $health = $said | ConvertFrom-Json } catch { }
        if (-not $health.parts) { $health = $null } elseif ($health.scripts_run -eq $false) { $stands = $true }
      }
    }
  }

  $left = $limit - [int]$clock.Elapsed.TotalSeconds
  $batched = if ($useBatch -and $left -ge 1) { Read-Gta6Batch $exe $baseAsks $left } else { $null }
  if ($null -ne $batched) {
    for ($i = 0; $i -lt $baseAsks.Count; $i++) {
      $ask = $baseAsks[$i]
      $said = $batched[$i]
      $lines.Add(''); $lines.Add("> $ask"); $lines.Add($said)
      if ($ask -eq 'health') {
        try { $health = $said | ConvertFrom-Json } catch { }
        if (-not $health.parts) { $health = $null } elseif ($health.scripts_run -eq $false) { $stands = $true }
      }
    }
  } else {
    $useBatch = $false
    . $askOneByOne $baseAsks
  }

  if ($stands) {
    foreach ($ask in $needScripts) {
      $lines.Add(''); $lines.Add("> $ask"); $lines.Add("(not asked: the game's scripts stand still)")
    }
  } else {
    $left = $limit - [int]$clock.Elapsed.TotalSeconds
    $batchedScripts = if ($useBatch -and -not $stop -and $left -ge 1) { Read-Gta6Batch $exe $needScripts $left } else { $null }
    if ($null -ne $batchedScripts) {
      for ($i = 0; $i -lt $needScripts.Count; $i++) {
        $lines.Add(''); $lines.Add("> $($needScripts[$i])"); $lines.Add($batchedScripts[$i])
      }
    } else {
      . $askOneByOne $needScripts
    }
  }
  [pscustomobject]@{ lines = $lines.ToArray(); health = $health }
}

# ---- The text ----

function Get-Gta6Length([TimeSpan]$time) {
  if ($time.TotalSeconds -lt 60) { return "$([Math]::Max(0, [int]$time.TotalSeconds)) s" }
  if ($time.TotalMinutes -lt 60) { return "$([int][Math]::Floor($time.TotalMinutes)) min" }
  return "$([int][Math]::Floor($time.TotalHours)) h $($time.Minutes) min"
}
function Get-Gta6Many([long]$count, [string]$one, [string]$many) { if ($count -eq 1) { "1 $one" } else { "$count $many" } }

function Get-Gta6HowItEnded($start, $crashes, $status) {
  if ($start.refused) { return "Director did not go in: $($start.refused)" }
  $crash = $crashes | Where-Object { $_.id -eq $start.id -and $_.at -ge $start.at.AddSeconds(-5) -and $_.at -lt $start.last.AddHours(12) } | Select-Object -First 1
  if ($start.waited) {
    if ($crash.hang) { return 'the mod loader started it, and before the game came it did not answer any more, and Windows closed it' }
    if ($crash) { return "the mod loader started it, and before the game came it crashed in $($crash.module), $($crash.code)" }
    return 'the mod loader started it, and no game came'
  }
  $time = Get-Gta6Length ($start.last - $start.at)
  if ($crash.hang) { return "$time`: it did not answer any more, and Windows closed it" }
  if ($crash) { return "$time`: crashed in $($crash.module), $($crash.code)" }
  if ($start.fatal) { return "$time`: ended by an error in Director ($($start.fatal))" }
  if ($start.out) { return "$time`: Director was taken out of the game" }
  if ($status -and $status.running -and [long]$status.pid -eq $start.id) { return "$(Get-Gta6Length ((Get-Date) - $start.at))`: open now" }
  if ($start.closed) { return "$time`: closed from Director" }
  return "$time`: the log just stops, so the game was closed in another way or ended by itself"
}

function Get-Gta6TakeLine($take) {
  $line = "  $(Format-Gta6Date $take.at)  "
  if (-not $take.seconds) { return $line + "has no end in the log$(if ($take.fate) { "; $($take.fate)" })" }
  $line += "$($take.seconds) s, "
  $how = if ($take.driven -gt 0) { "$(if ($take.driven -lt 0.9 * $take.ticks) { 'partly ' })in a vehicle$(if ($take.vehicle) { " ($($take.vehicle))" })" } else { 'on foot' }
  $around = if ($take.around -eq 0) { 'nobody around' } elseif ($take.people + $take.vehicles) {
    "$((@($(if ($take.people) { Get-Gta6Many $take.people 'person' 'people' }), $(if ($take.vehicles) { Get-Gta6Many $take.vehicles 'vehicle' 'vehicles' })) | Where-Object { $_ }) -join ' and ') around"
  } else { "$($take.around) people and vehicles around" }
  if ($take.around -gt 0 -and $take.came) { $around += ", $($take.came)" }
  $body = if ($take.tracks -gt 0) { "body movement of $($take.tracks)$(if ($take.own) { ", not of the person's character: $($take.own)" })$(if ($take.from) { ", and from a moment on of nobody: $($take.from)" })" } elseif ($take.why -or $take.from) { "no body movement: $(if ($take.why) { $take.why } else { $take.from })" } elseif ($take.tracks -eq 0) { 'no body movement, and the log has no reason' } else { 'nothing about body movement in the log' }
  $shots = if ($take.shots) { Get-Gta6Many $take.shots 'shot' 'shots' } else { 'no shots' }
  $long = 0.0
  [void][double]::TryParse($take.seconds, 'Float', [Globalization.CultureInfo]::InvariantCulture, [ref]$long)
  $rate = if ($long -gt 0) { "$([int]($take.ticks / $long)) frames a second" }
  $fate = if ($take.fate) { $take.fate } elseif ($take.ended -ne 'on the timeline') { $take.ended }
  return $line + ((@($how, $around, $body, $shots, $rate, $fate) | Where-Object { $_ }) -join '; ')
}

# The last start that had a game.
function Get-Gta6LastStart($story) { $story.starts | Where-Object { -not $_.waited } | Select-Object -Last 1 }

# A routine of the game that does not begin as it should.
function Get-Gta6RoutineLines($part) {
  foreach ($one in $part.routines) { if ($one) { "      $($one.name) at $($one.at) begins with $($one.bytes)$(if ($one.leads_to) { ", a jump into $($one.leads_to)" })$(if ($one.used) { ', and is used as it is' })" } }
}

function Get-Gta6Summary($story, $crashes, $status, $health, [string]$unread) {
  if ("$($status.title)" -match '(\d+(?:\.\d+)?)\s*fps') { "Now             $([int][double]$matches[1]) frames a second" }
  elseif ($health.ticks_per_second -gt 0) { "Now             $([int]$health.ticks_per_second) frames a second" }
  $last = Get-Gta6LastStart $story
  $from = if ($health) { '' } else { ' (from the log)' }
  # Of a game that is gone too: how much it held a minute at most before its end (src/plugin/memory_watch.h).
  $memory = if ($health) { $health.memory } else { $last.memory }
  if ($memory) { "Game's memory   $memory$from" }
  $city = if ($health) { $health.world.people_and_traffic } else { $last.city }
  $by = if ($health) { $health.world.by } else { $last.cityWhy }
  if ($city -and $city -ne 'left to the game') { "City            its people and traffic are $city$(if ($by) { ": $by" })$from" }
  if ($(if ($health) { $health.world.parked_cars } else { $last.parked }) -eq 'cleared away') { "City            the parked cars around are cleared away$from" }
  'Last game starts'
  if (-not $story.starts) { '  none in the log' }
  foreach ($start in $story.starts) { "  $(Format-Gta6Date $start.at)  $(if ($start.version) { "Director $($start.version), " } elseif ($start.cut) { 'began before this log, ' })$(Get-Gta6HowItEnded $start $crashes $status)" }
  if ($unread) { "  Windows' records of crashes were not read $unread`: a start that crashed is not told from one that was closed" }
  'Recordings'
  if (-not $story.takes) { '  none in the log' }
  foreach ($take in $story.takes) { Get-Gta6TakeLine $take }
  'Faults'
  if (-not $story.faults) { '  none in the log' }
  foreach ($fault in $story.faults) { "  $($fault.says)$(if ($fault.times -gt 1) { ", $($fault.times) times" }), last $(Format-Gta6Date $fault.at)" }
  ''
  'Not working'
  $said = 0
  foreach ($part in $health.parts) {
    if ($part.state -eq 'off') { $said++; "  $($part.part): $(if ($part.why) { $part.why } else { 'no reason was given' })"; Get-Gta6RoutineLines $part }
    elseif ($part.state -eq 'not tried yet' -and @($part.routines | Where-Object { $_ -and -not $_.used }).Count) { $said++; "  $($part.part): not tried yet, and the game's routines for it are not as they are known"; Get-Gta6RoutineLines $part }
  }
  if ($health.switched_off) { $said++; "  Switched off by the person: $($health.switched_off)" }
  # Of a part the plugin answered for just now, its log says nothing newer.
  $answered = @($health.parts | ForEach-Object { $_.part })
  $reasons = @(if ($last) { $last.off.Keys | Where-Object { $_ -notin $answered } | ForEach-Object { "$_`: $($last.off[$_])" }; $last.problems | Where-Object { $_ -and -not (Test-Gta6SaidOf $_ $answered ([bool]$answered)) } })
  if ($reasons) {
    $said++
    "  In the log of the last game start ($(Format-Gta6Date $last.at)):"
    foreach ($one in $reasons | Select-Object -First 25) { "    $one" }
    if ($reasons.Count -gt 25) { "    and $($reasons.Count - 25) more, see log" }
  }
  if (-not $health) { "  $(if ($status.running) { 'Director did not say' } else { 'The game is not open to say' }) what works now: $(if ($said) { 'this is from the log' } else { 'and the log names no reason' })." }
  elseif (-not $said) { '  nothing that Director knows of' }
}

function Get-Gta6WorldLines($health, $story) {
  $last = Get-Gta6LastStart $story
  $line = { param($name, $what) "  {0,-20}{1}" -f $name, $what }
  if ($health) {
    'World page and camera'
    $world = $health.world
    & $line 'People and traffic' "$($world.people_and_traffic)$(if ($world.by) { ": $($world.by)" })"
    & $line 'Parked cars' $world.parked_cars
    if ($null -ne $world.hour) {
      & $line 'Time of day' "$(Format-Gta6Date ([DateTime]::Today.AddHours([double]$world.hour)) 'HH:mm'), the clock $(if ($world.clock_runs) { 'runs' } else { 'stands' })"
      & $line 'Weather' "$($world.weather), wet $([int](100 * $world.wetness)) %"
    }
    & $line "Editor's camera" "$(if ($health.camera.on) { 'on' } else { 'off' })$(if ($health.camera.recording) { ', a recording runs' })"
  } elseif ($last) {
    'World page, from the log of the last game start'
    & $line 'People and traffic' $(if ($last.city) { "$($last.city)$(if ($last.cityWhy) { ": $($last.cityWhy)" })" } else { 'left to the game' })
    & $line 'Parked cars' $(if ($last.parked) { $last.parked } else { 'left there' })
  }
}

# Begins with all that needs no answer from the game. `status` is gta6d's, asked for beside it. What the PC is and what
# crashed says the most, and a busy PC is slow to tell: those have the longest.
function Start-Gta6Facts([string]$program) {
  @{
    program = $program
    pc = Start-Gta6Part 30 { Get-Gta6Pc }
    crashes = Start-Gta6Part 30 { Get-Gta6Crashes }
    crashed = Start-Gta6Part 7 { Get-Gta6CrashFacts }
    story = Start-Gta6Part 9 { param($live) Read-Gta6Story $live } @(Join-Path $program 'live')
    settings = Start-Gta6Part 7 { param($exe) Get-Gta6ChangedSettings $exe } @(Join-Path $program 'tool\gta6d.exe')
  }
}

# ... and with the rest, once it is known what runs the game, or ran it last.
function Add-Gta6HostFacts($facts, $status) {
  $running = $status -and $status.running
  $id = if ($running) { [int]$status.pid } else { 0 }
  $exe = if ($running) { "$($status.exe)" } else { '' }
  if (-not $exe) { $exe = "$((Receive-Gta6Part $facts.story | Select-Object -First 1).exe)" }
  if (-not $exe) { $exe = "$((Receive-Gta6Part $facts.crashed | Where-Object { $_.path } | Select-Object -First 1).path)" }
  # One Win32_Process CIM query shared by both host options and nearby mod folders.
  $facts.hostMods = Start-Gta6Part 10 {
    param($exe, $id, $name, $title)
    $cmdLine = if ($id) { "$((Get-CimInstance Win32_Process -Filter "ProcessId=$id" -ErrorAction SilentlyContinue).CommandLine)" } else { '' }
    [pscustomobject]@{
      host = @(Get-Gta6HostFacts $exe $id $name $title $cmdLine)
      mods = @(Get-Gta6ModFiles $exe $id $cmdLine)
    }
  } @($exe, $id, $(if ($running) { "$($status.host)" } else { '' }), "$($status.title)")
  if ($id) { $facts.modules = Start-Gta6Part 7 { param($id) Get-Gta6GameModules $id } @($id) }
}

# Where the threads of the game were when it last stood still, as the plugin wrote it down.
function Get-Gta6StandLines($story) {
  if (-not $story.stand) { return }
  'Stood still'
  "  $(Format-Gta6Date $story.stand.at 'MM-dd HH:mm:ss')$(if ($story.stand.version) { ", Director $($story.stand.version)" })"
  foreach ($line in $story.stand.lines) { "  $line" }
}

# The texts for report.txt: `top`, the summary, and `rest`.
function Get-Gta6FactLines($facts, $status, $health) {
  $all = { param($part) Receive-Gta6Part $part; if ($part.said) { "  $($part.said)" } }
  $story = Receive-Gta6Part $facts.story | Select-Object -First 1
  if (-not $story) { $story = [pscustomobject]@{ exe = ''; starts = @(); takes = @(); notices = @(); faults = @() } }
  $crashed = @(Receive-Gta6Part $facts.crashed)
  $guard = { param($what) try { & $what } catch { "  (could not be put together: $($_.Exception.GetBaseException().Message))" } }
  $topList = New-Object Collections.Generic.List[string]
  foreach ($l in @(& $guard { Get-Gta6Summary $story $crashed $status $health $facts.crashed.said })) { if ($null -ne $l) { $topList.Add([string]$l) } }
  if ($facts.story.said) { $topList.Add("  The log: $($facts.story.said)") }
  $modulesList = New-Object Collections.Generic.List[string]
  if ($facts.modules) {
    foreach ($l in @(& $all $facts.modules)) { if ($null -ne $l) { $modulesList.Add([string]$l) } }
  }
  # The game does not let everyone look into it: then the names the plugin wrote down as it came.
  if ($modulesList.Count -lt 2) {
    $last = $story.starts | Where-Object { $_.modules.Count } | Select-Object -Last 1
    if ($last) {
      $modulesList.Add("In the game at its start on $(Format-Gta6Date $last.at), from the log: libraries that are not Windows' own")
      $modulesList.Add("  $($last.modules -join ', ')")
    }
  }
  $hooks = @((Get-Gta6LastStart $story).hooks | Where-Object { $_ } | Select-Object -First 15 | ForEach-Object { "  $_" })
  if ($hooks) {
    $modulesList.Add('Hooks of others on the routines the plugin uses, from the log')
    foreach ($h in $hooks) { $modulesList.Add($h) }
  }
  $hostModsObj = Receive-Gta6Part $facts.hostMods | Select-Object -First 1
  $hostSection = New-Object Collections.Generic.List[string]
  $modsSection = New-Object Collections.Generic.List[string]
  if ($hostModsObj) {
    foreach ($l in $hostModsObj.host) { if ($null -ne $l) { $hostSection.Add([string]$l) } }
    foreach ($l in $hostModsObj.mods) { if ($null -ne $l) { $modsSection.Add([string]$l) } }
  }
  if ($facts.hostMods.said) { $hostSection.Add("  $($facts.hostMods.said)") }
  $parts = @(if ($health) { 'Parts of Director'; foreach ($part in $health.parts) { "  {0,-44}{1}{2}" -f $part.part, $part.state, $(if ($part.why) { ", $($part.why)" }); if ($part.state -eq 'works') { Get-Gta6RoutineLines $part } } })
  $notices = @('Last notices shown to the person') + @(if ($story.notices) { $story.notices | ForEach-Object { "  $(Format-Gta6Date $_.at 'MM-dd HH:mm:ss')  $($_.says)" } } else { '  none in the log' })
  $stood = @(& $guard { Get-Gta6StandLines $story })
  $rest = foreach ($section in @(@(& $all $facts.pc) + @(Get-Gta6Others)), $hostSection.ToArray(), $modsSection.ToArray(), $modulesList.ToArray(), @(& $guard { Get-Gta6WorldLines $health $story }),
    @(@('Settings that were changed') + @(& $all $facts.settings)), $parts, $notices, $stood) { if ($section.Count) { $section; '' } }
  [pscustomobject]@{ top = $topList.ToArray(); rest = $rest }
}

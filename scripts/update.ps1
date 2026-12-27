# Puts the newest version into the ready-made download, where it is. Dot-sourced by gta6.ps1.
#
# The menu asks GitHub which release is the newest, and waits two and a half seconds for it at most. Only when the
# person says so (U in the menu, or the update command) is its zip fetched, held against the SHA-256 beside it and
# unpacked into program\update. Nothing else in the folder is touched: not program\live, not what a person put there.
#
# Then the files are put in one by one. Before the first of them, the older ones are copied to program\update as well, and
# program\update\going.txt says which they are. Neither copy is used up on the way, so an update that fails or is cut off
# at any point, in putting back too, can be put back from the start again: the next start of Director does it.
# Clear-Gta6Update and Update-Gta6Download are called by the gta6.ps1 of the version before and after: keep their names.

$script:Gta6Releases = if ($env:GTA6D_RELEASES) { $env:GTA6D_RELEASES.TrimEnd('/') } else { 'https://github.com/Marayco/GTA6-Director/releases' }

# What an address answers, or nothing: no address, no net, or too late.
function Get-Gta6Web([string]$address, [int]$milliseconds, [switch]$HeadersOnly) {
  if ($milliseconds -le 0) { return $null }
  Add-Type -AssemblyName System.Net.Http
  [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
  $handler = New-Object Net.Http.HttpClientHandler
  $handler.AllowAutoRedirect = -not $HeadersOnly
  $client = New-Object Net.Http.HttpClient $handler
  $client.Timeout = [TimeSpan]::FromMilliseconds($milliseconds)
  $client.DefaultRequestHeaders.UserAgent.ParseAdd('GTA6-Director')
  # Waited for from outside as well: a name that is not found takes longer than the client's own limit.
  if ($HeadersOnly) {
    $asked = $client.GetAsync($address, [Net.Http.HttpCompletionOption]::ResponseHeadersRead)
    if (-not $asked.Wait($milliseconds)) { return $null }
    return $asked.Result
  }
  $asked = $client.GetByteArrayAsync($address)
  if (-not $asked.Wait($milliseconds)) { return $null }
  return , $asked.Result
}

# The version of the newest release, or nothing when it cannot be asked. GitHub answers "latest" with its address.
function Get-Gta6Newest([int]$most = 2500) {
  $script:Gta6Answered = $false
  $clock = [Diagnostics.Stopwatch]::StartNew()
  try {
    $address = "$script:Gta6Releases/latest"
    foreach ($step in 1..3) {   # a repository that was renamed answers with its new address first
      $answer = Get-Gta6Web $address ($most - $clock.ElapsedMilliseconds) -HeadersOnly
      if (-not $answer -or -not $answer.Headers.Location) { break }
      $address = "$($answer.Headers.Location)"
      if ($address -match '/tag/v(\d+\.\d+\.\d+)$') { $script:Gta6Answered = $true; return [version]$Matches[1] }
    }
  } catch { }
  return $null
}

function Read-Gta6VersionText { "$(Get-Content -LiteralPath (Join-Path $script:Gta6Root 'program\version.txt') -TotalCount 1 -ErrorAction SilentlyContinue)".Trim() }

# The version of this folder. A trial build ("0.2.0-wip1") counts as the version it is a trial of.
function Get-Gta6Version {
  if ((Read-Gta6VersionText) -match '^(\d+\.\d+\.\d+)') { return [version]$Matches[1] }
  return $null
}

# The newer version there is, or nothing. $script:Gta6Answered is false when GitHub said nothing within `most` milliseconds.
function Get-Gta6Update([int]$most = 2500) {
  $here = Get-Gta6Version
  $newest = Get-Gta6Newest $most
  if ($here -and $newest -and $newest -gt $here) { return $newest }
  return $null
}

# One window at a time changes this folder. Windows lets go of it when the window is closed, whatever it was doing.
function Lock-Gta6Folder {
  $name = Get-Gta6Hash ([Text.Encoding]::UTF8.GetBytes($script:Gta6Root.ToLowerInvariant()))
  $lock = New-Object Threading.Mutex $false, "GTA6-Director-$name"
  try { $mine = $lock.WaitOne(0) } catch { $mine = $true }   # the one that had it is gone: it is ours
  if (-not $mine) {
    $lock.Dispose()
    throw 'Director is being updated in another window. Wait until it is done.'
  }
  return $lock
}
function Unlock-Gta6Folder($lock) { $lock.ReleaseMutex(); $lock.Dispose() }

# Makes `to` a copy of `from`. There is a whole file under that name all the time, the one before or the new one, and a
# program that is running can be replaced as well: Windows puts it aside.
function Set-Gta6File([string]$from, [string]$to, [string]$work) {
  $there = [IO.File]::Exists($to)
  if ($there -and (Get-Gta6Hash $to) -eq (Get-Gta6Hash $from)) { return }
  $aside = Join-Path $work 'aside'
  foreach ($folder in $aside, (Split-Path -Parent $to)) { [IO.Directory]::CreateDirectory($folder) | Out-Null }
  $next = Join-Path $aside (New-Gta6Name)
  [IO.File]::Copy($from, $next)
  if (-not $there) { [IO.File]::Move($next, $to); return }
  [IO.File]::SetAttributes($to, 'Normal')   # one that is read only cannot be replaced
  try { [IO.File]::Replace($next, $to, "$next.before") }
  catch {
    # Not every disk can do it in one step. One that something holds open cannot be moved either, and stays.
    if (-not [IO.File]::Exists($next)) { throw }
    if ([IO.File]::Exists($to)) { [IO.File]::Move($to, "$next.moved") }
    [IO.File]::Move($next, $to)
  }
}

function New-Gta6Name { [Guid]::NewGuid().ToString('N').Substring(0, 8) }   # short: paths have a limit

# Puts the older files back. `files` are the lines of going.txt: "=name" for one that was there, "+name" for one that is
# new in the version that was going in.
function Undo-Gta6Update([string]$work, [string[]]$files) {
  $files = @($files)
  [Array]::Reverse($files)
  foreach ($line in $files) {
    $name = $line.Substring(1)
    $to = Join-Path $script:Gta6Root $name
    $old = Join-Path $work "old\$name"
    if ($line[0] -eq '+') { if ([IO.File]::Exists($to)) { [IO.File]::Delete($to) } }
    elseif ([IO.File]::Exists($old)) { Set-Gta6File $old $to $work }
  }
}

# At every start: puts an update back that was cut off, and clears what one left.
function Clear-Gta6Update {
  $folder = Join-Path $script:Gta6Root 'program\update'
  if (-not (Test-Path -LiteralPath $folder)) { return }
  $lock = Lock-Gta6Folder
  try {
    $going = Join-Path $folder 'going.txt'
    if ([IO.File]::Exists($going)) {
      $lines = [IO.File]::ReadAllLines($going)   # the folder with the files, the version that was here, and the files
      # version.txt goes in last. If it says another version, the update was through, or somebody unpacked a zip over it.
      $now = Read-Gta6VersionText
      if (-not $now -or $now -eq $lines[1]) {
        try { Undo-Gta6Update (Join-Path $folder $lines[0]) @($lines | Select-Object -Skip 2) }
        catch { throw "An update was cut off, and the older version could not be put back yet: $($_.Exception.GetBaseException().Message) Close Director's other windows and start it again." }
      }
      [IO.File]::Delete($going)
    }
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue   # one that still runs stays until the next time
  } finally { Unlock-Gta6Folder $lock }
}

function Update-Gta6Download([version]$version) {
  $name = "GTA6-Director-$version-win-x64"
  $byHand = "You can also get it yourself: $script:Gta6Releases/latest"
  $folder = Join-Path $script:Gta6Root 'program\update'
  $lock = Lock-Gta6Folder
  try {
    Clear-Gta6Update
    $work = Join-Path $folder (New-Gta6Name)
    try { [IO.Directory]::CreateDirectory($work) | Out-Null }
    catch { throw "Nothing can be written to $script:Gta6Root, so it cannot be updated. Unpack the new version into another folder: $script:Gta6Releases/latest" }

    Write-Host "Downloading $version..."
    $bytes = $null
    $said = $null
    try {
      $bytes = Get-Gta6Web "$script:Gta6Releases/download/v$version/$name.zip" 300000
      $said = Get-Gta6Web "$script:Gta6Releases/download/v$version/$name.zip.sha256" 30000
    } catch { }
    if (-not $bytes -or -not $said) { throw "$version could not be downloaded. Nothing was changed. $byHand" }
    if ((Get-Gta6Hash $bytes) -ne ([Text.Encoding]::ASCII.GetString($said).Trim() -split '\s+')[0]) {
      throw "The download of $version came out damaged. Nothing was changed. Try again. $byHand"
    }

    $new = Join-Path $work 'new'
    $files = @()
    $why = ''
    try {
      Add-Type -AssemblyName System.IO.Compression.FileSystem
      $zip = Join-Path $work 'new.zip'
      [IO.File]::WriteAllBytes($zip, $bytes)
      [IO.Compression.ZipFile]::ExtractToDirectory($zip, (Join-Path $work 'zip'))
      [IO.Directory]::Move((Join-Path $work "zip\$name"), $new)
      $files = @(Get-ChildItem -LiteralPath $new -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($new.Length + 1) })
    } catch { $why = " ($($_.Exception.GetBaseException().Message))" }
    $needed = 'GTA6 Director.cmd', 'scripts\gta6.ps1', 'scripts\common.ps1', 'program\version.txt', 'program\tool\gta6d.exe', 'program\plugin\gta6director.dll'
    if (@($needed | Where-Object { $_ -notin $files }).Count) {
      throw "Something is missing in the download of $version$why. An antivirus may have taken it, or the disk is full. Nothing was changed. $byHand"
    }

    # The scripts are used by whatever starts next, also in the middle of this: those that gta6.ps1 needs go in before it,
    # and version.txt last. Until that is there this is the older version.
    $last = 'scripts\gta6.ps1', 'GTA6 Director.cmd', 'program\version.txt'
    $files = @($files | Where-Object { $_ -notin $last } | Sort-Object { $_ -like 'scripts\*' }, { $_ }) + $last
    $lines = @()
    try {
      foreach ($file in $files) {
        $to = Join-Path $script:Gta6Root $file
        if (-not [IO.File]::Exists($to)) { $lines += "+$file"; continue }
        $old = Join-Path $work "old\$file"
        [IO.Directory]::CreateDirectory((Split-Path -Parent $old)) | Out-Null
        [IO.File]::Copy($to, $old)
        $lines += "=$file"
      }
      [IO.File]::WriteAllLines((Join-Path $work 'going.txt'), [string[]](@((Split-Path -Leaf $work), (Read-Gta6VersionText)) + $lines))
    } catch { throw "$version could not be prepared: $($_.Exception.GetBaseException().Message) Nothing was changed. $byHand" }

    $going = Join-Path $folder 'going.txt'
    [IO.File]::Move((Join-Path $work 'going.txt'), $going)
    try { foreach ($file in $files) { Set-Gta6File (Join-Path $new $file) (Join-Path $script:Gta6Root $file) $work } }
    catch {
      $why = $_.Exception.GetBaseException().Message
      try { Undo-Gta6Update $work $lines } catch {
        throw "$version could not be put in place: $why The older version could not all be put back yet either: $($_.Exception.GetBaseException().Message) Close Director's other windows and start it again."
      }
      [IO.File]::Delete($going)
      throw "$version could not be put in place: $why The older version is back. Close Director's other windows and try again. $byHand"
    }
    [IO.File]::Delete($going)
    Write-Host "GTA6 Director is now $version." -ForegroundColor Green
  } finally {
    if (-not [IO.File]::Exists((Join-Path $folder 'going.txt'))) { Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue }
    Unlock-Gta6Folder $lock
  }
}

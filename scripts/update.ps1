# Puts the newest version into the ready-made download, where it is. Dot-sourced by gta6.ps1.
#
# The menu asks GitHub which release is the newest, and waits two and a half seconds for it at most. Only when the
# person says so (U in the menu, or the update command) is its zip fetched, held against the SHA-256 beside it, unpacked
# into program\update and moved over the files of this folder. What was there is kept until all of it is in place, and
# goes back when something fails. Nothing else in the folder is touched: not program\live, not what a person put there.

$script:Gta6Releases = if ($env:GTA6D_RELEASES) { $env:GTA6D_RELEASES.TrimEnd('/') } else { 'https://github.com/Marayco/GTA6-Director/releases' }

# What an address answers, or nothing: no address, no net, or too late.
function Get-Gta6Web([string]$address, [int]$milliseconds, [switch]$HeadersOnly) {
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
function Get-Gta6Newest {
  try {
    $address = "$script:Gta6Releases/latest"
    foreach ($step in 1..3) {   # a repository that was renamed answers with its new address first
      $answer = Get-Gta6Web $address 2500 -HeadersOnly
      if (-not $answer -or -not $answer.Headers.Location) { break }
      $address = "$($answer.Headers.Location)"
      if ($address -match '/tag/v(\d+\.\d+\.\d+)$') { return [version]$Matches[1] }
    }
  } catch { }
  return $null
}

# The version of this folder. A trial build ("0.2.0-wip1") counts as the version it is a trial of.
function Get-Gta6Version {
  $text = Get-Content -LiteralPath (Join-Path $script:Gta6Root 'program\version.txt') -TotalCount 1 -ErrorAction SilentlyContinue
  if ("$text" -match '^(\d+\.\d+\.\d+)') { return [version]$Matches[1] }
  return $null
}

# The newer version there is, or nothing.
function Get-Gta6Update {
  $here = Get-Gta6Version
  $newest = Get-Gta6Newest
  if ($here -and $newest -and $newest -gt $here) { return $newest }
  return $null
}

# What an update left: files that were still in use when it was done, or one that was cut off.
function Clear-Gta6Update {
  $work = Join-Path $script:Gta6Root 'program\update'
  $list = Join-Path $work 'moving.txt'
  if (Test-Path -LiteralPath $list) {
    try { [IO.File]::Open($list, 'Open', 'Read', 'None').Dispose() } catch { throw 'Director is being updated in another window. Wait until it is done.' }
    Undo-Gta6Move $work   # cut off in the middle: what was there goes back first
  }
  if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}

# Puts back what Update-Gta6Download moved. moving.txt has a line for each file, written before it is moved.
function Undo-Gta6Move([string]$work) {
  $list = Join-Path $work 'moving.txt'
  $lines = @([IO.File]::ReadAllLines($list) | Where-Object { $_ })
  [Array]::Reverse($lines)
  foreach ($name in $lines) {
    $to = Join-Path $script:Gta6Root $name
    $old = Join-Path $work "old\$name"
    $new = Join-Path $work "new\$name"
    if (Test-Path -LiteralPath $old) {
      if (Test-Path -LiteralPath $to) { [IO.File]::Move($to, "$old.undone") }
      [IO.File]::Move($old, $to)
    } elseif (-not (Test-Path -LiteralPath $new) -and (Test-Path -LiteralPath $to)) {
      [IO.File]::Delete($to)   # it is new in this version, and had no older one
    }
  }
  [IO.File]::Delete($list)
}

function Update-Gta6Download([version]$version) {
  $name = "GTA6-Director-$version-win-x64"
  $byHand = "You can also get it yourself: $script:Gta6Releases/latest"
  $work = Join-Path $script:Gta6Root 'program\update'
  try {
    Clear-Gta6Update
    [IO.Directory]::CreateDirectory($work) | Out-Null
    [IO.File]::WriteAllText((Join-Path $work 'write.tmp'), '')
  } catch { throw "Nothing can be written to $script:Gta6Root, so it cannot be updated. Unpack the new version into another folder: $script:Gta6Releases/latest" }

  Write-Host "Downloading $version..."
  $zip = Join-Path $work "$name.zip"
  $sum = $null
  try {
    $bytes = Get-Gta6Web "$script:Gta6Releases/download/v$version/$name.zip" 300000
    $said = Get-Gta6Web "$script:Gta6Releases/download/v$version/$name.zip.sha256" 30000
    if ($bytes -and $said) { [IO.File]::WriteAllBytes($zip, $bytes); $sum = ([Text.Encoding]::ASCII.GetString($said) -split '\s+')[0] }
  } catch { }
  if (-not $sum) { Clear-Gta6Update; throw "$version could not be downloaded. Nothing was changed. $byHand" }
  if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $sum) {
    Clear-Gta6Update
    throw "The download of $version came out damaged. Nothing was changed. Try again. $byHand"
  }

  $new = Join-Path $work 'new'
  $files = @()
  try {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $open = Join-Path $work 'zip'
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $open)
    [IO.Directory]::Move((Join-Path $open $name), $new)
    $files = @(Get-ChildItem -LiteralPath $new -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($new.Length + 1) })
  } catch { }
  $needed = 'GTA6 Director.cmd', 'scripts\gta6.ps1', 'scripts\common.ps1', 'program\version.txt', 'program\tool\gta6d.exe', 'program\plugin\gta6director.dll'
  if (@($needed | Where-Object { $_ -notin $files }).Count) {
    Clear-Gta6Update
    throw "Something is missing in the download of $version. An antivirus may have taken it. Nothing was changed. $byHand"
  }

  # Moved, not copied: a file that is in use can be moved aside, and nothing is ever half written. version.txt is the
  # last: until it is there this is the older version.
  $files = @($files | Where-Object { $_ -ne 'program\version.txt' }) + 'program\version.txt'
  $list = Join-Path $work 'moving.txt'
  $moving = $null
  try {
    $moving = New-Object IO.StreamWriter ([IO.File]::Open($list, 'Create', 'Write', 'Read'))   # held: see Clear-Gta6Update
    foreach ($file in $files) {
      $to = Join-Path $script:Gta6Root $file
      $old = Join-Path $work "old\$file"
      [IO.Directory]::CreateDirectory((Split-Path -Parent $to)) | Out-Null
      [IO.Directory]::CreateDirectory((Split-Path -Parent $old)) | Out-Null
      $moving.WriteLine($file)
      $moving.Flush()
      $moving.BaseStream.Flush($true)   # on the disk before the file moves
      if (Test-Path -LiteralPath $to) { [IO.File]::Move($to, $old) }
      [IO.File]::Move((Join-Path $new $file), $to)
    }
    $moving.Dispose()
    [IO.File]::Delete($list)
  } catch {
    $why = $_.Exception.GetBaseException().Message
    if ($moving) { $moving.Dispose() }
    try { Undo-Gta6Move $work } catch {
      throw "The update stopped halfway, and the older files could not all be put back: $($_.Exception.GetBaseException().Message) Your films are safe. Unpack the new version into another folder: $script:Gta6Releases/latest"
    }
    Clear-Gta6Update
    throw "$version could not be put in place: $why The older version is back. Close Director's other windows and try again. $byHand"
  }
  Clear-Gta6Update
  Write-Host "GTA6 Director is now $version." -ForegroundColor Green
}

# Puts the newest version into the ready-made download, where it is. Dot-sourced by gta6.ps1.
#
# The menu asks GitHub for its list of releases, which has their notes too, and waits two and a half seconds for it at
# most. Only when the person says so (U in the menu, or the update command) is the newest one's zip fetched, held against
# the SHA-256 beside it and unpacked into program\update. Nothing else in the folder is touched: not program\live, not what a person put there.
#
# Then the files are put in one by one. Before the first of them, the older ones are copied to program\update as well, and
# program\update\going.txt says which they are. Neither copy is used up on the way, so an update that fails or is cut off
# at any point, in putting back too, can be put back from the start again: the next start of Director does it.
# Clear-Gta6Update and Update-Gta6Download are called by the gta6.ps1 of the version before and after: keep their names.

$script:Gta6Releases = if ($env:GTA6D_RELEASES) { $env:GTA6D_RELEASES.TrimEnd('/') } else { 'https://github.com/Marayco/GTA6-Director/releases' }

$script:Gta6ReleaseList = if ($env:GTA6D_RELEASES) { "$script:Gta6Releases/list.json" } else { 'https://api.github.com/repos/Marayco/GTA6-Director/releases?per_page=10' }
$script:Gta6News = @()   # the last releases once GitHub gave them, the newest first (ConvertTo-Gta6News)

# Asks an address without waiting for the answer.
function Start-Gta6Web([string]$address, [int]$milliseconds, [switch]$HeadersOnly) {
  Add-Type -AssemblyName System.Net.Http
  [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
  $handler = New-Object Net.Http.HttpClientHandler
  $handler.AllowAutoRedirect = -not $HeadersOnly
  $client = New-Object Net.Http.HttpClient $handler
  $client.Timeout = [TimeSpan]::FromMilliseconds($milliseconds)
  $client.DefaultRequestHeaders.UserAgent.ParseAdd('GTA6-Director')
  if ($HeadersOnly) { return $client.GetAsync($address, [Net.Http.HttpCompletionOption]::ResponseHeadersRead) }
  return $client.GetByteArrayAsync($address)
}

# What an address answers, or nothing: no address, no net, or too late.
function Get-Gta6Web([string]$address, [int]$milliseconds, [switch]$HeadersOnly) {
  if ($milliseconds -le 0) { return $null }
  $asked = Start-Gta6Web $address $milliseconds -HeadersOnly:$HeadersOnly
  # Waited for from outside as well: a name that is not found takes longer than the client's own limit.
  if (-not $asked.Wait($milliseconds)) { return $null }
  return , $asked.Result
}

# Text from the web for the console: in one line, without escape codes, control characters and signs that cannot be seen.
function Limit-Gta6Text([string]$text) {
  $text = $text -replace '\x1b\][^\x07\x1b]*(\x07|\x1b\\)?', '' -replace '(\x1b\[|\x9b)[0-?]*[ -/]*[@-~]', ''
  return ($text -replace '[\s\p{Z}]+', ' ' -replace '\p{C}', '').Trim()
}

# The "- " lines of a release's text, without the marks of Markdown and HTML. The rest of the text is left out.
function Get-Gta6Notes([string]$body) {
  $block = $false
  foreach ($line in $body -split '\r?\n') {
    if ($line -match '^\s*```') { $block = -not $block; continue }
    if ($block -or -not ($line -match '^- +(.+)$')) { continue }
    $text = Limit-Gta6Text $Matches[1]
    # Code and escaped signs stay as they are: they are put aside, each behind its number between two signs of no meaning.
    $kept = New-Object Collections.Generic.List[string]
    $text = [regex]::Replace($text, '(`+)(.+?)\1|\\([!-/:-@\[-`{-~])', { param($m)
        $kept.Add($(if ($m.Groups[3].Success) { $m.Groups[3].Value } else { $m.Groups[2].Value.Trim() }))
        "$([char]0xE000)$($kept.Count - 1)$([char]0xE001)" })
    $text = $text -replace '!?\[([^\]]*)\]\((?:[^()]|\([^()]*\))*\)', '$1' -replace '<(https?://[^>\s]+)>', '$1' -replace '</?[A-Za-z][^>]*>|<!--.*?-->', ''
    $text = $text -replace '\*\*|~~', '' -replace '\*(?=\S)(.+?)(?<=\S)\*', '$1' -replace '(?<!\w)(__?)(?=\S)(.+?)(?<=\S)\1(?!\w)', '$2'
    $text = [regex]::Replace([Net.WebUtility]::HtmlDecode($text), '\uE000(\d{1,4})\uE001', { param($m) if ([int]$m.Groups[1].Value -lt $kept.Count) { $kept[[int]$m.Groups[1].Value] } })
    $text = Limit-Gta6Text $text
    if ($text) { $text }
  }
}

# Active update channel: explicit GTA6D_CHANNEL env var wins; otherwise a -beta build
# (program\version.txt) always tracks 'beta' so an older stable settings.json never hides beta updates;
# stable builds follow settings.json update_channel (default 'stable').
function Get-Gta6UpdateChannel {
  if ($env:GTA6D_CHANNEL) { return $(if ($env:GTA6D_CHANNEL.Trim().ToLowerInvariant() -eq 'beta') { 'beta' } else { 'stable' }) }
  try {
    if ($script:Gta6Root) {
      $verFile = Join-Path $script:Gta6Root 'program\version.txt'
      if ([IO.File]::Exists($verFile)) {
        $verText = ([IO.File]::ReadAllText($verFile)).Trim()
        if ($verText -match '-beta') { return 'beta' }
      }
    }
  } catch { }
  try {
    $homeDir = if ($env:GTA6D_HOME) { $env:GTA6D_HOME } else { Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'GTA6 Director' }
    $path = Join-Path $homeDir 'settings.json'
    if ([IO.File]::Exists($path)) {
      $obj = Get-Content -Raw -LiteralPath $path -ErrorAction SilentlyContinue | ConvertFrom-Json
      if ($obj -and $obj.PSObject.Properties['update_channel'] -and "$($obj.update_channel)".Trim()) {
        return $(if ("$($obj.update_channel)".Trim().ToLowerInvariant() -eq 'beta') { 'beta' } else { 'stable' })
      }
    }
  } catch { }
  return 'stable'
}

function ConvertTo-Gta6VersionKey([string]$text) {
  $clean = "$text".Trim().TrimStart('v', 'V')
  if ($clean -match '^(\d+\.\d+\.\d+)(?:-(beta)(\d*))?') {
    $base = [version]$Matches[1]
    $isStable = $Matches[2] -ne 'beta'
    $pre = if ($Matches[3]) { [int]$Matches[3] } else { 0 }
    return [pscustomobject]@{ valid = $true; base = $base; stable = $isStable; pre = $pre; text = $clean }
  }
  return [pscustomobject]@{ valid = $false; base = [version]'0.0.0'; stable = $false; pre = 0; text = $clean }
}

function Compare-Gta6VersionKeys($a, $b) {
  if ($a.base -ne $b.base) { return $(if ($a.base -gt $b.base) { 1 } else { -1 }) }
  if ($a.stable -ne $b.stable) { return $(if ($a.stable) { 1 } else { -1 }) }
  if ($a.pre -ne $b.pre) { return $(if ($a.pre -gt $b.pre) { 1 } else { -1 }) }
  return 0
}

# GitHub's list of releases as the last three versions, the newest first, with the day and the notes of each.
function ConvertTo-Gta6News([string]$json, [switch]$IncludeBeta) {
  $beta = $IncludeBeta -or ((Get-Gta6UpdateChannel) -eq 'beta')
  $all = $json | ConvertFrom-Json
  $all | Where-Object {
    -not $_.draft -and (
      ($_.tag_name -match '^v?\d+\.\d+\.\d+$' -and -not $_.prerelease) -or
      ($beta -and $_.tag_name -match '^v?\d+\.\d+\.\d+-beta\d*$')
    )
  } | ForEach-Object {
    $raw = $_.tag_name.TrimStart('v', 'V')
    $key = ConvertTo-Gta6VersionKey $raw
    $ver = if ($key.stable) { [version]$raw } else { $raw }
    $day = try { [DateTimeOffset]::Parse($_.published_at, [Globalization.CultureInfo]::InvariantCulture).LocalDateTime.ToString('MMM d') } catch { '' }
    [pscustomobject]@{
      version = $ver
      date = $day
      prerelease = [bool]($_.prerelease -or -not $key.stable)
      notes = @(Get-Gta6Notes $_.body)
      _sort = $key.base.Major * 1000000000L + $key.base.Minor * 1000000L + $key.base.Build * 1000L + $(if ($key.stable) { 999 } else { [Math]::Min(998, $key.pre) })
    }
  } | Sort-Object -Property _sort -Descending | Select-Object -First 3 | ForEach-Object {
    [pscustomobject]@{ version = $_.version; date = $_.date; prerelease = $_.prerelease; notes = $_.notes }
  }
}

# Waits this long for the list that was asked for. True when it came and there is a release in it.
function Wait-Gta6News($asked, [int]$milliseconds) {
  try {
    if (-not $asked -or -not $asked.Wait([Math]::Max(0, $milliseconds))) { return $false }
    $script:Gta6News = @(ConvertTo-Gta6News ([Text.Encoding]::UTF8.GetString($asked.Result)))
  } catch { return $false }   # no net, or GitHub refuses: it answers so many questions an hour
  if ($script:Gta6News) { $script:Gta6Answered = $true }
  return [bool]$script:Gta6News
}

# The last releases with their notes, asked for if they are not here yet.
function Get-Gta6News([int]$most) {
  if (-not $script:Gta6News) {
    $asked = try { Start-Gta6Web $script:Gta6ReleaseList $most } catch { $null }
    [void](Wait-Gta6News $asked $most)
  }
  return $script:Gta6News
}

# A line that fits into this many characters, cut at a word.
function Limit-Gta6Line([string]$line, [int]$most) {
  if ($line.Length -le $most) { return $line }
  $short = $line.Substring(0, $most - 2)   # one more than there is room for, in case a word ends there
  $space = $short.LastIndexOf(' ')
  if ($space -le 0) { $space = $most - 3 }
  return $short.Substring(0, $space).TrimEnd(' ', ',', ';', ':', '-', '(') + '...'
}

# The notes of a release under its version: five at most, each in one line of the window.
function Show-Gta6Notes([string[]]$notes) {
  $wide = try { [Console]::WindowWidth } catch { 0 }   # none when the output goes to a file
  $wide = if ($wide -gt 0) { [Math]::Max(20, [Math]::Min(100, $wide - 1)) } else { 100 }
  $notes = @($notes | Where-Object { $_ })
  $notes | Select-Object -First 5 | ForEach-Object { Write-Host "  - $(Limit-Gta6Line $_ ($wide - 4))" }
  if ($notes.Count -gt 5) { Write-Host "  - and $($notes.Count - 5) more" }
}

# The version of the newest release, or nothing when it cannot be asked. GitHub answers "latest" with its address.
function Get-Gta6Newest([int]$most = 2500) {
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

# Whether a version of GitHub's is newer than this folder's. A beta ("0.3.0-beta1") comes before its version, and beta2 > beta1.
function Test-Gta6Newer($version) {
  if (-not $version) { return $false }
  $remote = ConvertTo-Gta6VersionKey "$version"
  $local = ConvertTo-Gta6VersionKey (Read-Gta6VersionText)
  if (-not $remote.valid -or -not $local.valid) { return $false }
  return (Compare-Gta6VersionKeys $remote $local) -gt 0
}

# The newer version there is, or nothing. $script:Gta6Answered is false when GitHub said nothing within `most` milliseconds.
function Get-Gta6Update([int]$most = 2500) {
  $script:Gta6Answered = $false
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $isBeta = (Get-Gta6UpdateChannel) -eq 'beta'
  $asked = try { Start-Gta6Web $script:Gta6ReleaseList $most } catch { $null }
  $newsWait = if ($isBeta) { $most } else { [Math]::Min(1000, $most) }
  if (Wait-Gta6News $asked $newsWait) { $newest = $script:Gta6News[0].version }
  else {
    # Refused, or slow: ask /releases/latest for stable releases (and for beta builds, only if the API list already failed).
    $newest = Get-Gta6Newest ($most - $clock.ElapsedMilliseconds)
    if (-not $newest -or (Test-Gta6Newer $newest)) {
      if ((Wait-Gta6News $asked ($most - $clock.ElapsedMilliseconds)) -and -not $newest) { $newest = $script:Gta6News[0].version }
    }
  }
  if (Test-Gta6Newer $newest) { return $newest }
  return $null
}

# One window at a time changes a folder: this one, or the copy of it (Get-Gta6Program), which is waited for. Windows lets
# go of it when the window is closed, whatever it was doing.
function Lock-Gta6Folder([string]$folder = $script:Gta6Root, [int]$milliseconds = 0) {
  $name = Get-Gta6Hash ([Text.Encoding]::UTF8.GetBytes($folder.ToLowerInvariant()))
  $lock = New-Object Threading.Mutex $false, "GTA6-Director-$name"
  try { $mine = $lock.WaitOne($milliseconds) } catch { $mine = $true }   # the one that had it is gone: it is ours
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

function Update-Gta6Download($version) {
  $version = "$version".Trim().TrimStart('v', 'V')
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

# The ready-made download brings itself up to date (scripts\update.ps1): made-up downloads, and a small web server on
# this machine in GitHub's place. gta6d is a stand-in that says no game runs. Nothing leaves the machine.
#
# Needs no build. Exits non-zero on any failure.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$script:checks = 0
$script:failures = 0
function Check([string]$name, $condition) {
  $script:checks++
  if (-not $condition) { $script:failures++; Write-Host "FAIL $name" }
}
Add-Type -AssemblyName System.IO.Compression.FileSystem

$scratch = Join-Path ([IO.Path]::GetTempPath()) "gta6-update-$PID"
$site = Join-Path $scratch 'site'
$server = $null
$before = $env:GTA6D_RELEASES
try {
  [IO.Directory]::CreateDirectory($site) | Out-Null
  $exe = Join-Path $scratch 'stand-in.exe'
  Add-Type -OutputType ConsoleApplication -OutputAssembly $exe -TypeDefinition @'
public static class StandIn {
  public static int Main(string[] args) {
    System.Console.WriteLine("{\"ok\":true,\"running\":false,\"several\":true,\"loading\":false,\"why\":\"No game here.\"}");
    return 0;
  }
}
'@
  # A download of a version, unpacked into $to. Its plugin says which version it is of.
  function New-Download([string]$version, [string]$to) {
    foreach ($d in 'scripts', 'program\tool', 'program\plugin', 'licences') { [IO.Directory]::CreateDirectory((Join-Path $to $d)) | Out-Null }
    foreach ($f in 'GTA6 Director.cmd', 'Save diagnostic.cmd', 'scripts\gta6.ps1', 'scripts\common.ps1', 'scripts\update.ps1', 'scripts\report.ps1', 'scripts\report-facts.ps1') { [IO.File]::Copy((Join-Path $root $f), (Join-Path $to $f)) }
    [IO.File]::Copy($exe, (Join-Path $to 'program\tool\gta6d.exe'))
    [IO.File]::WriteAllText((Join-Path $to 'program\version.txt'), "$version`r`n")
    [IO.File]::WriteAllText((Join-Path $to 'program\plugin\gta6director.dll'), "plugin $version")
    [IO.File]::WriteAllText((Join-Path $to 'READ ME FIRST.txt'), "read me $version")
    [IO.File]::WriteAllText((Join-Path $to "licences\$version.txt"), 'a file only this version has')
  }
  # Its zip and SHA-256, where GitHub would have them.
  function New-Release([string]$version, [switch]$Damaged, [string]$Without) {
    $name = "GTA6-Director-$version-win-x64"
    $made = Join-Path $scratch "made-$version\$name"
    New-Download $version $made
    if ($Without) { [IO.File]::Delete((Join-Path $made $Without)) }
    $folder = Join-Path $site "download\v$version"
    [IO.Directory]::CreateDirectory($folder) | Out-Null
    $zip = Join-Path $folder "$name.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory((Split-Path -Parent $made), $zip)
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($Damaged) { $hash = '0' * 64 }
    [IO.File]::WriteAllText("$zip.sha256", "$hash  $name.zip`n")
  }
  function Set-Newest([string]$version) { [IO.File]::WriteAllText((Join-Path $site 'newest.txt'), $version) }

  # The server: /latest sends on to the newest version's page, the rest are the files of $site.
  $port = 20000 + ($PID % 20000)
  $server = Start-Job -ArgumentList $site, $port -ScriptBlock {
    param($site, $port)
    $listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Loopback), $port
    $listener.Start()
    'ready'
    while ($true) {
      while (-not $listener.Pending()) { Start-Sleep -Milliseconds 10 }   # one that waits inside Accept cannot be stopped
      $client = $listener.AcceptTcpClient()
      try {
        $stream = $client.GetStream()
        $reader = New-Object IO.StreamReader $stream
        $path = ($reader.ReadLine() -split ' ')[1]
        while ($reader.ReadLine()) { }
        $body = [byte[]]@()
        $file = Join-Path $site ($path.TrimStart('/') -replace '/', '\')
        if ($path -eq '/old/latest') { $head = "HTTP/1.1 301 Moved`r`nLocation: http://127.0.0.1:$port/latest" }
        elseif ($path -eq '/latest') { $head = "HTTP/1.1 302 Found`r`nLocation: http://127.0.0.1:$port/tag/v$([IO.File]::ReadAllText((Join-Path $site 'newest.txt')))" }
        elseif ([IO.File]::Exists($file)) { $head = 'HTTP/1.1 200 OK'; $body = [IO.File]::ReadAllBytes($file) }
        else { $head = 'HTTP/1.1 404 Not Found' }
        $bytes = [Text.Encoding]::ASCII.GetBytes("$head`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n")
        $stream.Write($bytes, 0, $bytes.Length)
        if ($body.Length) { $stream.Write($body, 0, $body.Length) }
        $stream.Flush()
      } catch { } finally { $client.Close() }
    }
  }
  $until = [DateTime]::UtcNow.AddSeconds(30)
  while (-not (Receive-Job $server -Keep) -and $server.State -eq 'Running' -and [DateTime]::UtcNow -lt $until) { Start-Sleep -Milliseconds 100 }
  $env:GTA6D_RELEASES = "http://127.0.0.1:$port"

  $script:places = 0
  # A folder with a space, brackets and a letter past ASCII in its name, as people have them.
  function New-Place([string]$version) {
    $script:places++
    $place = Join-Path $scratch ("my [ga" + [char]0x00EF + "mes] $script:places")
    New-Download $version $place
    [IO.Directory]::CreateDirectory((Join-Path $place 'program\live')) | Out-Null
    [IO.File]::WriteAllText((Join-Path $place 'program\live\gta6director.log'), 'a log')
    [IO.File]::WriteAllText((Join-Path $place 'my notes.txt'), 'mine')
    return $place
  }
  function Get-All([string]$place) { (Get-ChildItem -LiteralPath $place -Recurse -File | Sort-Object FullName | ForEach-Object { "$($_.FullName.Substring($place.Length)) $((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join "`n" }
  function Read-Version([string]$place) { [IO.File]::ReadAllText((Join-Path $place 'program\version.txt')).Trim() }
  # The start file with a command, or its menu with these keys.
  function Start-It([string]$place, [string[]]$words, [string[]]$keys = @('')) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $said = ($keys | & (Join-Path $place 'GTA6 Director.cmd') @words 2>&1 | ForEach-Object { "$_" }) -join ' ' }
    finally { $ErrorActionPreference = $old }
    [pscustomobject]@{ code = $LASTEXITCODE; said = ($said -replace '\s+', ' ') }
  }
  # The list of releases as GitHub's API gives it: its body, and what else is not the usual.
  function New-Entry([string]$version, [string]$body, [hashtable]$other = @{}) {
    $entry = @{ tag_name = "v$version"; name = $version; draft = $false; prerelease = $false; published_at = '2026-12-26T12:00:00Z'; body = $body }
    foreach ($key in $other.Keys) { $entry[$key] = $other[$key] }
    return $entry
  }
  function Set-List($entries) { [IO.File]::WriteAllText((Join-Path $site 'list.json'), (ConvertTo-Json @($entries) -Depth 4), (New-Object Text.UTF8Encoding $false)) }

  # The notes by themselves: what is read out of a release, and how a line is cut.
  & {
    . (Join-Path $root 'scripts\common.ps1')
    . (Join-Path $root 'scripts\update.ps1')
    function Same([string]$name, $is, $wanted) { Check "${name}: $(@($is) -join ' | ')" ((@($is) -join "`n") -ceq (@($wanted) -join "`n")) }
    $esc = [char]27
    Same 'only the lines of the list' (Get-Gta6Notes "What is new:`r`n`r`n- First`r`n  - a part of it`r`n- Second`r`n`r`nTo update, press U.`r`n1. Not this`r`n---`r`n-nor this`r`n") @('First', 'Second')
    Same 'none' (Get-Gta6Notes "Only text`n") @()
    Same 'no text at all' (Get-Gta6Notes $null) @()
    Same 'what stands in a block of code' (Get-Gta6Notes "- a`n``````text`n- not a note`n```````n- b") @('a', 'b')
    Same 'bold, italic, code and links' (Get-Gta6Notes ('- **U** installs *it*, __see__ _here_ and ~~not~~ `a_b*c*`, [the page](https://example.com/a_(b)) ![a picture](x.png) <https://example.com>')) @('U installs it, see here and not a_b*c*, the page a picture https://example.com')
    Same 'names and sums stay' (Get-Gta6Notes '- my_long_name, 2 * 3 * 4, [U] and `C:\GTA6` or C:\\GTA6 \*here\*') @('my_long_name, 2 * 3 * 4, [U] and C:\GTA6 or C:\GTA6 *here*')
    Same 'control characters and escape codes' (Get-Gta6Notes "- a$esc[31mred$esc[0m b$esc]0;title$([char]7)c$([char]8)`td &#27;[2Je &amp; f$([char]0x202E)g$([char]0x9B)5mh") @('ared bc d e & fgh')
    Same 'marks alone are no note' (Get-Gta6Notes "- ****`n- $esc[0m`n- x") @('x')
    Same 'a line that fits' (Limit-Gta6Line 'one two three' 13) @('one two three')
    Same 'one that does not, cut at a word' (Limit-Gta6Line 'one two, three' 13) @('one two...')
    Same 'a word that is too long' (Limit-Gta6Line ('x' * 50) 13) @(('x' * 10) + '...')
    Check 'a note of one long word is cut, not left out' ("$(Show-Gta6Notes ('x' * 300) 6>&1)" -match '^  - x{10,}\.\.\.$')
    $news = @(ConvertTo-Gta6News (ConvertTo-Json @((New-Entry '1.0.9' '- nine'), (New-Entry '1.0.11' '- trial' @{ prerelease = $true }), (New-Entry '1.0.12' '- draft' @{ draft = $true }), (New-Entry '1.0.10' '- ten'), (New-Entry 'x' '- no version' @{ tag_name = 'together' }))))
    Same 'the newest first, without drafts and trials' @($news | ForEach-Object { "$($_.version) $($_.notes)" }) @('1.0.10 ten', '1.0.9 nine')
    Check 'a text that is no list' (-not @(ConvertTo-Gta6News '{"message": "API rate limit exceeded"}').Count -and -not @(ConvertTo-Gta6News '[]').Count)
    # Somebody who takes the connection and never answers: the limit counts for all of it.
    $mute = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Loopback), 0
    $mute.Start()
    try {
      $script:Gta6Releases = "http://127.0.0.1:$($mute.LocalEndpoint.Port)"
      $script:Gta6ReleaseList = "$script:Gta6Releases/list.json"
      [void](Get-Gta6Update 200)   # the first one loads what it needs
      $clock = [Diagnostics.Stopwatch]::StartNew()
      $none = Get-Gta6Update 2500
      Check "no answer in time: after $($clock.ElapsedMilliseconds) ms" ($null -eq $none -and -not $script:Gta6Answered -and $clock.ElapsedMilliseconds -lt 2900)
    } finally { $mute.Stop() }
  }

  New-Release '1.0.1'
  New-Release '1.0.2' -Damaged
  New-Release '1.0.3' -Without 'program\tool\gta6d.exe'
  New-Release '1.0.10'

  # Nothing newer: nothing is said of it, and U is no choice.
  $place = New-Place '1.0.1'
  $all = Get-All $place
  Set-Newest '1.0.1'
  $r = Start-It $place @('update')
  Check "the newest already: $($r.said)" ($r.code -eq 0 -and $r.said -match 'No newer version was found')
  Set-Newest '1.0.0'
  $r = Start-It $place @('update')
  Check "never an older one: $($r.said)" ($r.code -eq 0 -and $r.said -match 'No newer version was found')
  $r = Start-It $place @() @('q')
  Check "the menu does not offer a newer version when already up to date: $($r.said)" ($r.said -match 'GTA6 Director 1\.0\.1' -and $r.said -notmatch 'is out|Update to' -and $r.said -match '\[U\] Check updates')
  $r = Start-It $place @() @('u', 'q')
  Check "pressing U when up to date checks and stays in menu: $($r.said)" ($r.code -eq 0 -and $r.said -match 'Checking for updates\.\.\. No newer version was found\.')
  Check 'nothing was changed' ((Get-All $place) -eq $all)

  # The menu says so, and U puts it in: the files of this version are the new ones, a person's own stay.
  $place = New-Place '1.0.0'
  Set-Newest '1.0.1'
  $r = Start-It $place @('check-update')
  Check "a newer one is said: $($r.said)" ($r.code -eq 0 -and $r.said -match 'Version 1\.0\.1 is out')
  Check 'and only said' ((Read-Version $place) -eq '1.0.0')
  $r = Start-It $place @() @('u', 'q')
  Check "U updates, and the new menu comes up: $($r.said)" ($r.said -match 'is now 1\.0\.1' -and $r.said -match 'is now 1\.0\.1\..*GTA6 Director 1\.0\.1' -and (Read-Version $place) -eq '1.0.1')
  Check 'the plugin is the new one' ([IO.File]::ReadAllText((Join-Path $place 'program\plugin\gta6director.dll')) -eq 'plugin 1.0.1')
  Check 'a file that is new in it is there' (Test-Path -LiteralPath (Join-Path $place 'licences\1.0.1.txt'))
  Check 'the log and the notes stay' ((Test-Path -LiteralPath (Join-Path $place 'program\live\gta6director.log')) -and (Test-Path -LiteralPath (Join-Path $place 'my notes.txt')))
  Check 'nothing is left of the update' (-not (Test-Path -LiteralPath (Join-Path $place 'program\update')))

  Check 'and the file that saves a diagnostic' (Test-Path -LiteralPath (Join-Path $place 'Save diagnostic.cmd'))

  # The list of releases: the newest one's notes are on the first screen, and N shows the last three.
  $place = New-Place '1.0.0'
  Set-Newest '1.0.0'   # not asked for when the list is there
  Set-List @((New-Entry '1.0.3' '- Fixed **this**'), (New-Entry '1.0.2' (@('New:', '') + (1..8 | ForEach-Object { "- note $_" }) -join "`n") @{ published_at = '2026-11-05T12:00:00Z' }),
    (New-Entry '1.0.1' '- the third'), (New-Entry '1.0.0' '- the fourth'))
  $r = Start-It $place @() @('q')
  Check "several versions behind: the notes of the newest: $($r.said)" ($r.said -match 'GTA6 Director 1\.0\.0 1\.0\.3 is out - Fixed this (?!- )' -and $r.said -match '\[U\] Update to 1\.0\.3' -and $r.said -notmatch 'note|third|did not answer')
  $r = Start-It $place @() @('n', '', 'q')
  $dates = [DateTime]::new(2026, 12, 26).ToString('MMM d'), [DateTime]::new(2026, 11, 5).ToString('MMM d') | ForEach-Object { [regex]::Escape($_) }
  Check "N has the last three: $($r.said)" ($r.said -match "What's new 1\.0\.3 $($dates[0]) - Fixed this 1\.0\.2 $($dates[1]) - note 1 - note 2 - note 3 - note 4 - note 5 - and 3 more 1\.0\.1 $($dates[0]) - the third Press Enter to go back")
  Check 'and goes back to the first screen' ($r.code -eq 0 -and $r.said -notmatch 'fourth' -and $r.said -match 'go back.*GTA6 Director 1\.0\.0 1\.0\.3 is out.*Quit')

  $place = New-Place '1.0.3'
  $r = Start-It $place @() @('q')
  Check "the newest already: nothing extra: $($r.said)" ($r.said -match "GTA6 Director 1\.0\.3 (?!.*is out)" -and $r.said -notmatch 'Fixed|Update to' -and $r.said -match '\[U\] Check updates' -and $r.said -match "\[N\] What's new")

  # GitHub refuses the list (too many questions from one address): the version is found all the same, without notes.
  [IO.File]::Delete((Join-Path $site 'list.json'))
  $place = New-Place '1.0.0'
  Set-Newest '1.0.1'
  $r = Start-It $place @() @('n', '', 'q')
  Check "no list: $($r.said)" ($r.code -eq 0 -and $r.said -match 'GTA6 Director 1\.0\.0 1\.0\.1 is out (?!- )' -and $r.said -match "What's new GitHub did not answer\. The releases are at $([regex]::Escape($env:GTA6D_RELEASES)) Press Enter to go back")

  # 10 comes after 9, and a trial build counts as its version.
  $place = New-Place '1.0.9-wip1'
  Set-Newest '1.0.10'
  $r = Start-It $place @('update')
  Check "1.0.10 is newer than 1.0.9: $($r.said)" ($r.code -eq 0 -and (Read-Version $place) -eq '1.0.10')

  # A beta is older than the version it comes before, and newer than the one before that.
  New-Release '1.1.0'
  $place = New-Place '1.1.0-beta1'
  $all = Get-All $place
  Set-Newest '1.0.10'
  $r = Start-It $place @('update')
  Check "a beta is newer than the version before: $($r.said)" ($r.code -eq 0 -and $r.said -match 'No newer version was found' -and (Get-All $place) -eq $all)
  Set-List @((New-Entry '1.0.10' '- ten'), (New-Entry '1.0.9' '- nine'))
  $r = Start-It $place @() @('q')
  Check "the menu of a beta offers no older one: $($r.said)" ($r.said -match 'GTA6 Director 1\.1\.0-beta1' -and $r.said -notmatch 'is out|Update to')
  # A -beta download still sees newer -beta updates even if an older settings.json saved update_channel = stable.
  $betaHome = Join-Path $scratch 'beta-home'
  [IO.Directory]::CreateDirectory($betaHome) | Out-Null
  [IO.File]::WriteAllText((Join-Path $betaHome 'settings.json'), '{"update_channel":"stable"}')
  $prevHome = $env:GTA6D_HOME
  $env:GTA6D_HOME = $betaHome
  try {
    Set-List @((New-Entry '1.1.0-beta2' '- beta two' @{ prerelease = $true }), (New-Entry '1.0.10' '- ten'))
    $r = Start-It $place @() @('q')
    Check "a beta build sees newer beta updates despite stale stable settings.json: $($r.said)" ($r.said -match '1\.1\.0-beta2 is out' -and $r.said -match '\[U\] Update to 1\.1\.0-beta2')
  } finally { $env:GTA6D_HOME = $prevHome }
  Set-List @((New-Entry '1.1.0' '- it is done'), (New-Entry '1.0.10' '- ten'))
  $r = Start-It $place @() @('q')
  Check "the menu of a beta offers its version: $($r.said)" ($r.said -match '1\.1\.0 is out - it is done' -and $r.said -match '\[U\] Update to 1\.1\.0')
  [IO.File]::Delete((Join-Path $site 'list.json'))
  Set-Newest '1.1.0'
  $r = Start-It $place @() @('u', 'q')
  Check "and U puts it in over the beta: $($r.said)" ($r.said -match 'is now 1\.1\.0\..*GTA6 Director 1\.1\.0 ' -and (Read-Version $place) -eq '1.1.0')
  Check 'the plugin is the new one, and nothing is left of the update' ([IO.File]::ReadAllText((Join-Path $place 'program\plugin\gta6director.dll')) -eq 'plugin 1.1.0' -and
    (Test-Path -LiteralPath (Join-Path $place 'my notes.txt')) -and -not (Test-Path -LiteralPath (Join-Path $place 'program\update')))
  $r = Start-It $place @('update')
  Check "then there is nothing newer: $($r.said)" ($r.code -eq 0 -and $r.said -match 'No newer version was found')
  $place = New-Place '1.1.0-wip1'
  $r = Start-It $place @('update')
  Check "another trial build still counts as its version: $($r.said)" ($r.code -eq 0 -and $r.said -match 'No newer version was found')
  $place = New-Place '1.1.0-beta1'
  Set-Newest '1.1.0'
  $held = [IO.File]::Open((Join-Path $place 'program\version.txt'), 'Open', 'Read', 'Read')
  try { $r = Start-It $place @('update') } finally { $held.Dispose() }
  Check "a held file: the beta is back: $($r.said)" ($r.code -ne 0 -and $r.said -match 'The older version is back' -and (Read-Version $place) -eq '1.1.0-beta1')

  # What does not work leaves everything as it was, and says so.
  $place = New-Place '1.0.0'
  $all = Get-All $place
  foreach ($bad in @('1.0.2', 'came out damaged'), @('1.0.3', 'Something is missing'), @('1.0.4', 'could not be downloaded')) {
    Set-Newest $bad[0]
    $r = Start-It $place @('update')
    Check "$($bad[0]): $($r.said)" ($r.code -ne 0 -and $r.said -match $bad[1] -and $r.said -match 'Nothing was changed' -and $r.said -notmatch 'CategoryInfo')
    Check "$($bad[0]): all is as it was" ((Get-All $place) -eq $all)
  }

  # A file that something holds: what was moved already goes back.
  Set-Newest '1.0.1'
  $held = [IO.File]::Open((Join-Path $place 'program\version.txt'), 'Open', 'Read', 'Read')
  try { $r = Start-It $place @('update') } finally { $held.Dispose() }
  Check "a held file: $($r.said)" ($r.code -ne 0 -and $r.said -match 'The older version is back')
  Check 'a held file: all is as it was' ((Get-All $place) -eq $all)

  # A program that runs meanwhile does not stand in the way.
  $sleeper = Join-Path $scratch 'sleeper.exe'
  Add-Type -OutputType ConsoleApplication -OutputAssembly $sleeper -TypeDefinition 'public static class Sleeper { public static void Main() { System.Threading.Thread.Sleep(60000); } }'
  [IO.File]::Copy($sleeper, (Join-Path $place 'program\tool\gta6d.exe'), $true)
  $running = Start-Process -FilePath (Join-Path $place 'program\tool\gta6d.exe') -WindowStyle Hidden -PassThru
  try {
    $r = Start-It $place @('update')
    Check "a running gta6d: $($r.said)" ($r.code -eq 0 -and (Read-Version $place) -eq '1.0.1')
  } finally { Stop-Process -Id $running.Id -Force; $running.WaitForExit() }
  $r = Start-It $place @() @('q')
  Check 'what was in use then is cleared away the next time' (-not (Test-Path -LiteralPath (Join-Path $place 'program\update')))

  # Folders nothing can be written to (a file stands where the live folder would be made) run from one copy in the local
  # app data. A program of that copy that runs is replaced by another version's all the same.
  $ownData = $env:LOCALAPPDATA
  $env:LOCALAPPDATA = Join-Path $scratch 'app data'
  $copied = Join-Path $env:LOCALAPPDATA 'GTA6 Director'
  try {
    function New-Closed([string]$version) {
      $closed = New-Place $version
      Remove-Item -LiteralPath (Join-Path $closed 'program\live') -Recurse -Force
      [IO.File]::WriteAllText((Join-Path $closed 'program\live'), '')
      return $closed
    }
    function Copy-It([string]$closed) { & { . (Join-Path $closed 'scripts\common.ps1'); . (Join-Path $closed 'scripts\update.ps1'); Get-Gta6Program } }
    $older = New-Closed '1.0.0'
    $newer = New-Closed '1.0.1'
    [IO.File]::Copy($sleeper, (Join-Path $older 'program\tool\gta6d.exe'), $true)
    Check 'a closed folder runs from its copy' ((Copy-It $older) -eq (Join-Path $copied 'program') -and (Read-Version $copied) -eq '1.0.0')
    [IO.Directory]::CreateDirectory((Join-Path $copied 'program\live')) | Out-Null
    [IO.File]::WriteAllText((Join-Path $copied 'program\live\gta6director.log'), 'a log')
    $running = Start-Process -FilePath (Join-Path $copied 'program\tool\gta6d.exe') -WindowStyle Hidden -PassThru
    try {
      $why = ''
      try { [void](Copy-It $newer) } catch { $why = $_.Exception.GetBaseException().Message }
      Check "a running gta6d of the copy: $why" (-not $why -and (Read-Version $copied) -eq '1.0.1' -and
        (Get-FileHash -LiteralPath (Join-Path $copied 'program\tool\gta6d.exe')).Hash -eq (Get-FileHash -LiteralPath (Join-Path $newer 'program\tool\gta6d.exe')).Hash)
    } finally { Stop-Process -Id $running.Id -Force; $running.WaitForExit() }
    $r = Start-It $newer @('status')
    Check "what was in use in the copy is cleared away the next time, and its log stays: $($r.said)" ($r.code -eq 0 -and $r.said -match '"ok":true' -and
      -not (Test-Path -LiteralPath (Join-Path $copied 'program\update')) -and (Test-Path -LiteralPath (Join-Path $copied 'program\live\gta6director.log')))

    # Several windows at once, with no copy there yet: each waits for the one before it.
    Remove-Item -LiteralPath $copied -Recurse -Force
    [IO.File]::WriteAllBytes((Join-Path $newer 'program\plugin\gta6director.dll'), (New-Object byte[] 40000000))
    $windows = 1..4 | ForEach-Object { Start-Process powershell -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$newer\scripts\gta6.ps1`" status" -WindowStyle Hidden -PassThru }
    $windows | ForEach-Object { [void]$_.Handle }   # kept, or there is no exit code
    $windows | ForEach-Object { $_.WaitForExit() }
    Check "four windows at once: $(($windows | ForEach-Object { $_.ExitCode }) -join ' ')" (@($windows | Where-Object { $_.ExitCode -ne 0 }).Count -eq 0 -and
      (Get-FileHash -LiteralPath (Join-Path $copied 'program\plugin\gta6director.dll')).Hash -eq (Get-FileHash -LiteralPath (Join-Path $newer 'program\plugin\gta6director.dll')).Hash)
  } finally { $env:LOCALAPPDATA = $ownData }

  # A second window while one is at it: it says so, and touches nothing.
  $place = New-Place '1.0.0'
  [IO.Directory]::CreateDirectory((Join-Path $place 'program\update\new')) | Out-Null
  $all = Get-All $place
  $lock = & { . (Join-Path $place 'scripts\common.ps1'); . (Join-Path $place 'scripts\update.ps1'); Lock-Gta6Folder }
  try { $r = Start-It $place @('check-update') } finally { $lock.ReleaseMutex(); $lock.Dispose() }
  Check "a second window: $($r.said)" ($r.code -eq 1 -and $r.said -match 'being updated in another window' -and (Test-Path -LiteralPath (Join-Path $place 'program\update\new')) -and (Get-All $place) -eq $all)

  # A start file of another length: cmd goes on with nothing of the new one.
  New-Release '1.0.5'
  $made = Join-Path $scratch 'made-1.0.5\GTA6-Director-1.0.5-win-x64'
  [IO.File]::WriteAllText((Join-Path $made 'GTA6 Director.cmd'), "rem another line`r`nrem and one more`r`n" + [IO.File]::ReadAllText((Join-Path $made 'GTA6 Director.cmd')))
  $folder = Join-Path $site 'download\v1.0.5'
  Remove-Item -LiteralPath $folder -Recurse -Force
  [IO.Directory]::CreateDirectory($folder) | Out-Null
  $zip = Join-Path $folder 'GTA6-Director-1.0.5-win-x64.zip'
  [IO.Compression.ZipFile]::CreateFromDirectory((Split-Path -Parent $made), $zip)
  [IO.File]::WriteAllText("$zip.sha256", (Get-FileHash -LiteralPath $zip).Hash)   # and capital letters are the same hash
  Set-Newest '1.0.5'
  $r = Start-It $place @('update')
  Check "a start file of another length: $($r.said)" ($r.code -eq 0 -and (Read-Version $place) -eq '1.0.5' -and $r.said -match 'is now 1\.0\.5\.$')

  # Started from PowerShell 7: its module folders come along, and its Utility module does not work here.
  $place = New-Place '1.0.0'
  $foreign = Join-Path $scratch 'modules\Microsoft.PowerShell.Utility'
  [IO.Directory]::CreateDirectory($foreign) | Out-Null
  [IO.File]::WriteAllText((Join-Path $foreign 'Microsoft.PowerShell.Utility.psd1'), "@{ ModuleVersion = '7.0.0.0'; GUID = '1da87e53-152b-403e-98dc-74d7b4d63d59'; CompatiblePSEditions = @('Core'); PowerShellVersion = '7.0'; CmdletsToExport = @('Read-Host', 'Write-Host') }")
  $modules = $env:PSModulePath
  $env:PSModulePath = "$(Split-Path -Parent $foreign);$modules"
  try { $r = Start-It $place @('update') } finally { $env:PSModulePath = $modules }
  Check "from PowerShell 7: $($r.said)" ($r.code -eq 0 -and (Read-Version $place) -eq '1.0.5')

  # A menu that ends with an error says so to whoever started it.
  $place = New-Place '1.0.0'
  [IO.File]::WriteAllText((Join-Path $place 'scripts\common.ps1'), 'exit 1')
  $r = Start-It $place @() @('')
  Check "the menu's error code: $($r.code)" ($r.code -eq 1)

  # The releases have moved to another address: it is followed.
  $place = New-Place '1.0.0'
  $env:GTA6D_RELEASES = "http://127.0.0.1:$port/old"
  Set-Newest '1.0.1'
  $r = Start-It $place @('check-update')
  Check "a moved address: $($r.said)" ($r.said -match 'Version 1\.0\.1 is out')

  # No net: the menu comes up all the same, and soon.
  $env:GTA6D_RELEASES = 'http://127.0.0.1:9'
  $r = Start-It $place @('check-update')
  Check "no answer is not taken for no news: $($r.said)" ($r.said -match 'GitHub did not answer' -and $r.said -notmatch 'No newer version')
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $r = Start-It $place @() @('q')
  Check "no net: $($r.said)" ($r.code -eq 0 -and $r.said -match 'GTA6 Director 1\.0\.0' -and $r.said -notmatch 'is out|did not answer|rror')
  Check "no net: the menu is there after $($clock.Elapsed.TotalSeconds) s" ($clock.Elapsed.TotalSeconds -lt 15)
} finally {
  $env:GTA6D_RELEASES = $before
  if ($server) { Stop-Job $server; Remove-Job $server -Force }
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL update_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS update_tests ($script:checks checks)"
exit 0

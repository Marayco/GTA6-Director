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
    foreach ($f in 'GTA6 Director.cmd', 'scripts\gta6.ps1', 'scripts\common.ps1', 'scripts\update.ps1', 'scripts\report.ps1') { [IO.File]::Copy((Join-Path $root $f), (Join-Path $to $f)) }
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
  Check "the menu does not offer what is not there: $($r.said)" ($r.said -match 'Version 1\.0\.1' -and $r.said -notmatch 'is out|Update')
  Check 'nothing was changed' ((Get-All $place) -eq $all)

  # The menu says so, and U puts it in: the files of this version are the new ones, a person's own stay.
  $place = New-Place '1.0.0'
  Set-Newest '1.0.1'
  $r = Start-It $place @('check-update')
  Check "a newer one is said: $($r.said)" ($r.code -eq 0 -and $r.said -match 'Version 1\.0\.1 is out')
  Check 'and only said' ((Read-Version $place) -eq '1.0.0')
  $r = Start-It $place @() @('u', 'q')
  Check "U updates, and the new menu comes up: $($r.said)" ($r.said -match 'is now 1\.0\.1' -and $r.said -match 'is now 1\.0\.1.*Version 1\.0\.1' -and (Read-Version $place) -eq '1.0.1')
  Check 'the plugin is the new one' ([IO.File]::ReadAllText((Join-Path $place 'program\plugin\gta6director.dll')) -eq 'plugin 1.0.1')
  Check 'a file that is new in it is there' (Test-Path -LiteralPath (Join-Path $place 'licences\1.0.1.txt'))
  Check 'the log and the notes stay' ((Test-Path -LiteralPath (Join-Path $place 'program\live\gta6director.log')) -and (Test-Path -LiteralPath (Join-Path $place 'my notes.txt')))
  Check 'nothing is left of the update' (-not (Test-Path -LiteralPath (Join-Path $place 'program\update')))

  # 10 comes after 9, and a trial build counts as its version.
  $place = New-Place '1.0.9-wip1'
  Set-Newest '1.0.10'
  $r = Start-It $place @('update')
  Check "1.0.10 is newer than 1.0.9: $($r.said)" ($r.code -eq 0 -and (Read-Version $place) -eq '1.0.10')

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
  Check "no net: $($r.said)" ($r.code -eq 0 -and $r.said -match 'Version 1\.0\.0' -and $r.said -notmatch 'is out')
  Check "no net: the menu is there after $($clock.Elapsed.TotalSeconds) s" ($clock.Elapsed.TotalSeconds -lt 15)
} finally {
  $env:GTA6D_RELEASES = $before
  if ($server) { Stop-Job $server; Remove-Job $server -Force }
  Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failures) { Write-Host "FAIL update_tests ($script:failures of $script:checks checks failed)"; exit 1 }
Write-Host "PASS update_tests ($script:checks checks)"
exit 0

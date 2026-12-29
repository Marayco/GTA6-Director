# The whole live loop, without the game: start a stand-in process, inject the plugin, talk to
# it over the pipe, read and write the stand-in's memory, eject, inject again.
#
# It proves the tooling (gta6d, the plugin's probe layer, the pipe protocol, clean unload). It
# proves nothing about the game itself: what the plugin does there is tried in the running game.
#
# Needs a full build (scripts/build.ps1). Exits non-zero on any failure.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$gta6d = Join-Path $root 'build\tool\gta6d.exe'
$stub = Join-Path $root 'build\tests\host_stub.exe'
$dll = Join-Path $root 'build\plugin\gta6director.dll'
$log = Join-Path $root 'build\live\gta6director.log'
$scratch = Join-Path $root 'build\tests\live-loop'

$script:checks = 0
$script:failures = 0
function Check([string]$name, $condition) {
  $script:checks++
  if (-not $condition) {
    $script:failures++
    Write-Host "FAIL $name"
    # What the last call of gta6d said, so a run that fails from some point on shows why (the gate of
    # 2026-12-09 failed 96 checks in a row and said nothing more).
    if ($script:lastTool) { Write-Host "  last gta6d: $script:lastTool" }
  }
}

# Who the plugin's pipe lets in. `me` is true when the account running this test may read
# and write; `others` names every other account with access, apart from the system and the
# administrators group.
function Get-PipeAccess([int]$id) {
  $rights = [IO.Pipes.PipeAccessRights]::ReadData -bor [IO.Pipes.PipeAccessRights]::WriteData -bor
            [IO.Pipes.PipeAccessRights]::ReadPermissions
  $client = New-Object IO.Pipes.NamedPipeClientStream('.', "gta6director-$id", $rights, [IO.Pipes.PipeOptions]::None,
    [Security.Principal.TokenImpersonationLevel]::None, [IO.HandleInheritability]::None)
  try {
    $client.Connect(3000)
    $rules = $client.GetAccessControl().GetAccessRules($true, $false, [Security.Principal.SecurityIdentifier])
    $mine = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    $readWrite = [IO.Pipes.PipeAccessRights]::ReadData -bor [IO.Pipes.PipeAccessRights]::WriteData
    $me = $false
    $others = @()
    foreach ($rule in $rules) {
      if ($rule.AccessControlType -ne 'Allow') { continue }
      $sid = $rule.IdentityReference.Value
      if ($sid -eq $mine) {
        if (($rule.PipeAccessRights -band $readWrite) -eq $readWrite) { $me = $true }
      } elseif ($sid -ne 'S-1-5-18' -and $sid -ne 'S-1-5-32-544') {
        $others += $sid
      }
    }
    [pscustomobject]@{ me = $me; others = ($others -join ' ') }
  } catch {
    [pscustomobject]@{ me = $false; others = "error: $_" }
  } finally {
    $client.Dispose()
  }
}

# Runs gta6d and parses the one JSON object it prints. Write the argument separator as '--':
# a bare -- is PowerShell's own end-of-parameters marker and never reaches gta6d.
function Tool {
  # What gta6d says on its error output while it waits is text here, not an end of the script.
  $ErrorActionPreference = 'Continue'
  # It answers in UTF-8, and this checkout may be in a folder with any letter in its name.
  $page = [Console]::OutputEncoding
  [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false
  try { $out = & $gta6d @args 2>&1; $code = $LASTEXITCODE }
  finally { [Console]::OutputEncoding = $page }
  $json = $null
  $last = ($out | Select-Object -Last 1)
  if ($last) { try { $json = "$last" | ConvertFrom-Json } catch { $json = $null } }
  $raw = ($out -join "`n")
  $said = if ($raw.Length -gt 300) { $raw.Substring(0, 300) + '...' } else { $raw }
  $script:lastTool = "$($args -join ' ') -> $code`: $said"
  [pscustomobject]@{ code = $code; json = $json; raw = $raw }
}

function Start-Stub([bool]$allowForeign, [string]$mod = '') {
  $status = Join-Path $scratch ("stub-{0}.txt" -f ([guid]::NewGuid().ToString('N')))
  $old = $env:GTA6D_ALLOW_FOREIGN
  $env:GTA6D_HOME = Join-Path $scratch 'home'  # its films and its kept film, not the ones in Documents
  if ($allowForeign) { $env:GTA6D_ALLOW_FOREIGN = '1' } else { Remove-Item Env:GTA6D_ALLOW_FOREIGN -ErrorAction SilentlyContinue }
  try {
    $arguments = "`"$status`""
    if ($mod) { $arguments += " --mod `"$mod`"" }
    $proc = Start-Process -FilePath $stub -ArgumentList $arguments -PassThru -WindowStyle Hidden
  } finally {
    Remove-Item Env:GTA6D_HOME
    if ($null -ne $old) { $env:GTA6D_ALLOW_FOREIGN = $old } else { Remove-Item Env:GTA6D_ALLOW_FOREIGN -ErrorAction SilentlyContinue }
  }
  $null = $proc.Handle  # keep the handle so ExitCode stays readable
  $info = Read-StubStatus $status
  if (-not $info.marker) { throw "stub did not publish its status file" }
  [pscustomobject]@{ proc = $proc; id = $proc.Id; marker = $info.marker; value = $info.value; vise = "$status.vise" }
}

# What the plugin reads at an address, as upper-case hex.
function Bytes([int]$id, [string]$address, [int]$count) { "$((Tool cmd --pid $id r $address $count).json.hex)".ToUpper() }

# The stand-in renames its status file into place once it is complete. Returns an empty
# table when the file never appears, so the caller's checks fail instead of the script.
function Read-StubStatus([string]$status) {
  $info = @{}
  $deadline = (Get-Date).AddSeconds(6)
  while (-not (Test-Path -LiteralPath $status)) {
    if ((Get-Date) -gt $deadline) { return $info }
    Start-Sleep -Milliseconds 50
  }
  foreach ($line in Get-Content -LiteralPath $status) { $k, $v = $line -split '=', 2; $info[$k] = $v }
  $info
}

function Stop-Stub($s) {
  if ($s -and -not $s.proc.HasExited) { try { $s.proc.Kill() } catch {} }
}

foreach ($f in $gta6d, $stub, $dll) {
  if (-not (Test-Path $f)) { Write-Host "FAIL live_loop_tests: missing $f (run scripts/build.ps1)"; exit 1 }
}
New-Item -ItemType Directory -Force -Path $scratch | Out-Null
Get-ChildItem $scratch -Filter 'stub-*.txt*' -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue

$markerHex = -join ([Text.Encoding]::ASCII.GetBytes('GTA6D-STUB-MARKER') | ForEach-Object { $_.ToString('x2') })
$a = $null
$b = $null
try {
  # 1. A process that is not the supported build is refused: the plugin unloads itself.
  $a = Start-Stub $false
  $r = Tool inject --pid $a.id --dll $dll
  Check 'refused: inject reports failure' ($r.code -ne 0 -and $r.json -and $r.json.ok -eq $false)
  Check 'refused: error names the unsupported build' ($r.json -and "$($r.json.error)" -match 'unsupported')
  $s = Tool status --pid $a.id
  Check 'refused: plugin is not left loaded' ($s.json -and $s.json.running -eq $true -and $s.json.loaded -eq $false)
  Check 'refused: status says that no game is loaded there, not that its build is unknown' (
    $s.json.access -eq $true -and $s.json.game -eq $false -and "$($s.json.why)" -match 'not loaded yet')
  Check 'refused: stand-in keeps running' (-not $a.proc.HasExited)
  Check 'refused: log records the refusal' (
    (Test-Path $log) -and @(Get-Content $log -Tail 40 | Where-Object { $_ -match "\[pid $($a.id)\] refusing: " }).Count -eq 1)
  Stop-Stub $a

  # A plugin handed in from the live folder itself: clearing out the earlier copies there must
  # not take it away before it is copied.
  $a = Start-Stub $false
  $liveSource = Join-Path $root 'build\live\gta6director-handed-in.dll'
  Copy-Item $dll $liveSource -Force
  $r = Tool inject --pid $a.id --dll $liveSource
  Check 'a plugin handed in from the live folder is copied, not deleted' (
    (Test-Path $liveSource) -and "$($r.json.error)" -match 'unsupported')
  Stop-Stub $a
  Remove-Item $liveSource -ErrorAction SilentlyContinue

  # 2. With the explicit opt-in the probe layer runs in a foreign process.
  $b = Start-Stub $true
  $r = Tool inject --pid $b.id --dll $dll
  Check 'inject succeeds' ($r.code -eq 0 -and $r.json.ok -eq $true)
  Check 'inject says that the plugin is on no script thread there' ($r.json.hooked -eq $false)
  Check 'inject loads a copy, not the build output' ($r.json.module -and ($r.json.module -ne $dll) -and (Test-Path $r.json.module))
  $r = Tool inject --pid $b.id --dll $dll
  Check 'second inject is rejected while loaded' ($r.code -ne 0 -and "$($r.json.error)" -match 'already')
  $r = Tool cmd --pid $b.id ping
  Check 'ping answers' ($r.code -eq 0 -and $r.json.ok -eq $true -and $r.json.pid -eq $b.id -and $r.json.protocol -eq 1)

  # The pipe belongs to the account the host runs as, and is no one else's.
  $access = Get-PipeAccess $b.id
  Check 'pipe: the account running the host may read and write' ($access.me)
  Check 'pipe: no other account is let in' ($access.others -eq '')
  $r = Tool cmd --pid $b.id ping
  Check 'pipe: answers again after the access check' ($r.code -eq 0 -and $r.json.ok -eq $true)

  $r = Tool cmd --pid $b.id info
  Check 'info names the host executable' ($r.json.ok -eq $true -and $r.json.exe -eq 'host_stub.exe')
  Check 'info reports an unsupported build' ($r.json.supported -eq $false)
  $exeBase = [Convert]::ToUInt64(("$($r.json.base)" -replace '^0x', ''), 16)

  # Memory: read, by address and by the executable's own offset, and what a page is.
  $r = Tool cmd --pid $b.id r $b.marker 17
  Check 'read returns the marker bytes' ($r.json.ok -eq $true -and $r.json.hex -eq $markerHex)
  $rva = [Convert]::ToUInt64(($b.marker -replace '^0x', ''), 16) - $exeBase
  $r = Tool cmd --pid $b.id r ("exe+0x{0:X}" -f $rva) 17
  Check 'module-relative address reads the same bytes' ($r.json.ok -eq $true -and $r.json.hex -eq $markerHex)
  $r = Tool cmd --pid $b.id q $b.marker
  Check 'query describes the page' ($r.json.ok -eq $true -and $r.json.state -eq 'commit' -and $r.json.type -eq 'image')
  $r = Tool cmd --pid $b.id r 0x10 8
  Check 'an unreadable address is an error, not a crash' ($r.code -ne 0 -and $r.json.ok -eq $false -and -not $b.proc.HasExited)

  # The reads above copied the marker through the plugin's own buffers. A search must still
  # report only the real one, or every search after a read would list the plugin's leftovers.
  $r = Tool cmd --pid $b.id find $markerHex
  Check 'find reports the marker once, not the plugin''s own copies of it' ($r.json.ok -eq $true -and $r.json.count -eq 1 -and $r.json.hits[0] -eq $b.marker)

  $r = Tool cmd --pid $b.id str $b.marker
  Check 'str reads the marker as text' ($r.json.ok -eq $true -and $r.json.text -eq 'GTA6D-STUB-MARKER')

  # Writes: the stand-in's own float, read back through the plugin. (At 0.5 the stand-in takes
  # its leave: that is its own sign for a test that wants it gone.)
  $before = Bytes $b.id $b.value 4
  Check 'the stand-in''s float starts at 1.0' ($before -eq '0000803F')
  $r = Tool cmd --pid $b.id wf $b.value 0.25
  Check 'wf: a float is written' ($r.code -eq 0 -and $r.json.ok -eq $true -and (Bytes $b.id $b.value 4) -eq '0000803E')
  $r = Tool cmd --pid $b.id wf $b.value nan
  Check 'wf: refuses what is not a finite number' ($r.code -ne 0 -and $r.json.ok -eq $false -and (Bytes $b.id $b.value 4) -eq '0000803E')
  $r = Tool cmd --pid $b.id w $b.value 0000803f
  Check 'w: raw bytes are written' ($r.code -eq 0 -and $r.json.ok -eq $true -and (Bytes $b.id $b.value 4) -eq '0000803F')
  $r = Tool cmd --pid $b.id wq 0x10 1
  Check 'wq: an unwritable address is an error, not a crash' ($r.code -ne 0 -and $r.json.ok -eq $false -and -not $b.proc.HasExited)

  # What belongs to the game is refused outside it, by name, and nothing of the host is touched.
  foreach ($line in @('freecam on', 'film key', 'actor make player_story000_00', 'cam on')) {
    $words = $line -split ' '
    $r = Tool cmd --pid $b.id @words
    Check "outside the game: '$line' is refused" ($r.code -ne 0 -and $r.json -and $r.json.ok -eq $false)
  }
  $r = Tool cmd --pid $b.id tick
  Check 'outside the game: no script thread is hooked' ($r.json -and $r.json.hooked -ne $true)
  $r = Tool cmd --pid $b.id ui state
  Check 'outside the game: the editor is not drawn' ($r.code -eq 0 -and $r.json.visible -eq $false -and $r.json.hooked -eq $false)
  $r = Tool cmd --pid $b.id nonsense
  Check 'an unknown command is an error' ($r.code -ne 0 -and "$($r.json.error)" -match 'unknown command')
  Check 'stand-in survived the commands' (-not $b.proc.HasExited)

  # 3. Out again, and in again.
  $r = Tool eject --pid $b.id
  Check 'eject succeeds' ($r.code -eq 0 -and $r.json.ok -eq $true)
  $s = Tool status --pid $b.id
  Check 'after eject: process alive, plugin gone' ($s.json.running -eq $true -and $s.json.loaded -eq $false -and -not $b.proc.HasExited)
  $r = Tool cmd --pid $b.id ping --timeout 500
  Check 'after eject: pipe is closed' ($r.code -ne 0)
  $r = Tool inject --pid $b.id --dll $dll
  Check 'inject again after an eject' ($r.code -eq 0 -and $r.json.ok -eq $true)
  $r = Tool cmd --pid $b.id ping
  Check 'and it answers' ($r.code -eq 0 -and $r.json.ok -eq $true)
  # A copy that says it stays (its file is beside it) is neither waited for nor in the next one's way.
  $stays = "$((Tool status --pid $b.id).json.module).stays"
  [IO.File]::WriteAllText($stays, "the game's window")
  $s = Tool status --pid $b.id
  Check 'a copy that stays: status names what it could not take out' ($s.json.loaded -eq $false -and $s.json.stayed -eq "the game's window")
  $r = Tool eject --pid $b.id
  Check 'a copy that stays: eject says so' ($r.code -ne 0 -and "$($r.json.error)" -match 'stays there, idle')
  Remove-Item -LiteralPath $stays
  $r = Tool eject --pid $b.id
  Check 'and leaves again' ($r.code -eq 0 -and -not $b.proc.HasExited)
  Stop-Stub $b

  # A slow start is waited out: with little memory free the plugin took 22 s before it answered.
  $env:GTA6D_START_DELAY_MS = '12000'
  try { $b = Start-Stub $true } finally { Remove-Item Env:GTA6D_START_DELAY_MS }
  $r = Tool inject --pid $b.id --dll $dll
  Check 'a plugin that takes 12 s to start is waited for' ($r.code -eq 0 -and $r.json.ok -eq $true)
  $r = Tool eject --pid $b.id
  Check 'and leaves as any other' ($r.code -eq 0)
  Stop-Stub $b

  # 4. As the plugin of a mod loader: the same file named .asi, loaded with the process and held by its loader.
  $plugins = Join-Path $scratch 'mod loader\plugins'
  New-Item -ItemType Directory -Force -Path (Join-Path $plugins 'gta6director') | Out-Null
  $asi = Join-Path $plugins 'gta6director.asi'
  $asiLog = Join-Path $plugins 'gta6director\gta6director.log'
  Copy-Item -LiteralPath $dll -Destination $asi -Force
  Remove-Item -LiteralPath $asiLog -ErrorAction SilentlyContinue
  $a = Start-Stub $false $asi
  Start-Sleep -Milliseconds 1500
  $s = Tool status --pid $a.id
  Check 'mod: before the game is there it stays loaded and says nothing' ($s.json.loaded -eq $true -and $s.json.pipe -eq $false -and -not $a.proc.HasExited)
  $vise = Read-StubStatus $a.vise
  Check 'mod: VISE has its name and version' ($vise.name -eq 'GTA6 Director' -and $vise.version -match '^\d+\.\d+\.\d+(-beta\d+)?$')
  Check 'mod: and its row in the pause menu, asked for only once there is one' ($vise.row -eq 'GTA6 Director' -and $vise.chosen -eq '1' -and $vise.top -eq '1' -and $vise.early -eq '0')
  Check 'mod: its log, in its folder there, says that it waits' ((Test-Path -LiteralPath $asiLog) -and @(Get-Content -LiteralPath $asiLog | Where-Object { $_ -match 'waiting for the game' }).Count -eq 1)
  $r = Tool inject --pid $a.id --dll $dll
  Check 'mod: the launcher loads no second copy next to it' ($r.code -ne 0 -and "$($r.json.error)" -match 'already')
  Stop-Stub $a

  [IO.File]::WriteAllText("$asi.stays", 'left by the last game')
  $b = Start-Stub $true $asi
  $ping = $null
  for ($i = 0; $i -lt 60 -and -not ($ping -and $ping.code -eq 0); $i++) { Start-Sleep -Milliseconds 100; $ping = Tool cmd --pid $b.id ping --timeout 500 }
  Check 'mod: it answers without the launcher' ($ping.code -eq 0 -and $ping.json.ok -eq $true)
  Check 'mod: what the last game left beside it is gone' (-not (Test-Path -LiteralPath "$asi.stays"))
  $r = Tool eject --pid $b.id
  Check 'mod: eject says that it stays, idle, with its loader' ($r.code -ne 0 -and "$($r.json.error)" -match 'mod loader' -and -not $b.proc.HasExited)
  Check 'mod: its row in the pause menu is gone' ((Read-StubStatus "$($b.vise).out") -and (Test-Path -LiteralPath "$($b.vise).out"))
  Check 'mod: the file in the plugins folder is not deleted' (Test-Path -LiteralPath $asi)
  $s = Tool status --pid $b.id
  Check 'mod: the loader still holds it' ($s.json.loaded -eq $false -and "$($s.json.stayed)" -match 'mod loader')
  $r = Tool inject --pid $b.id --dll $dll
  Check 'mod: the launcher can load a copy after that' ($r.code -eq 0 -and $r.json.ok -eq $true)
  $r = Tool eject --pid $b.id
  Check 'mod: and take it out' ($r.code -eq 0 -and -not $b.proc.HasExited)
  Stop-Stub $b
  Remove-Item -LiteralPath (Join-Path $scratch 'mod loader') -Recurse -Force -ErrorAction SilentlyContinue
} finally {
  Stop-Stub $a
  Stop-Stub $b
}

if ($script:failures -eq 0) {
  Write-Host "PASS live_loop_tests ($($script:checks) checks)"
  exit 0
}
Write-Host "FAIL live_loop_tests ($($script:failures) of $($script:checks) checks failed)"
exit 1

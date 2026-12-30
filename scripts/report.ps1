# The diagnostic, one zip for a bug report: what Director wrote down about its last sessions, what it says now if the game is open, this
# PC and the mods in a few lines (report-facts.ps1), and one film if the person picks it. Dot-sourced by gta6.ps1. It works without the game too, after a
# crash above all. Nothing is sent anywhere: the zip is put into Documents\GTA6 Director\Diagnostics, or the folder chosen
# in the editor (Help > Change diagnostic folder). The editor's own Help > Save diagnostic runs this too
# (src/plugin/diagnostic.cpp), with the film as it is there.
#
# The Windows user name, the name of the PC and mail addresses are taken out of every text. No game files, no saves, no
# crash dumps, no pictures.

# Discord takes files up to 10 MB without a subscription, and GitHub up to 25.
$script:Gta6ReportLimit = 9MB

# The programs that run the game (src/core/game_hosts.h), for what Windows wrote down when one of them ended.
$script:Gta6Hosts = 'vodka.exe', 'vodka-continued.exe', 'tequila.exe', 'larp.exe', 'larp-znver5.exe', 'clancy.exe', 'victory-suspect.exe', 'revive-runtime.exe', 'darner.exe'

function Hide-Gta6Names([string]$text) {
  $text = $text -replace '(?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+', '(mail address)'
  $text = $text -replace '(?i)([\\/]+Users[\\/]+)[^\\/"<>|:*?\r\n]+', '$1USER'
  $text = $text -replace '(?i)OneDrive - [^\\/"\r\n]+', 'OneDrive'
  $names = @(@{ is = $env:USERNAME; says = 'USER' }, @{ is = "$(Split-Path $env:USERPROFILE -Leaf)"; says = 'USER' }, @{ is = $env:COMPUTERNAME; says = 'PC' })
  foreach ($name in $names) {
    # A very short name is part of many words: it goes only where it stands alone.
    if ($name.is) { $text = $text -replace $(if ($name.is.Length -ge 4) { "(?i)$([regex]::Escape($name.is))" } else { "(?i)(?<![\w])$([regex]::Escape($name.is))(?![\w])" }), $name.says }
  }
  return $text
}

# A date as the log has it, whatever calendar the PC has.
function Format-Gta6Date([DateTime]$date, [string]$as = 'MM-dd HH:mm') { $date.ToString($as, [Globalization.CultureInfo]::InvariantCulture) }

# The end of a file that may be large, and may be open in the game.
function Read-Gta6Tail([string]$path, [long]$most) {
  $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
  try {
    if ($file.Length -gt $most) { $file.Position = $file.Length - $most }
    $cut = $file.Position -gt 0
    $text = (New-Object IO.StreamReader $file, (New-Object Text.UTF8Encoding $false)).ReadToEnd()
  } finally { $file.Dispose() }
  if ($cut) { $text = "(only the end)`r`n" + $text.Substring($text.IndexOf("`n") + 1) }
  return $text
}

# What gta6d answers, within these seconds: a game that stands still must not hold the report up.
function Read-Gta6Answer([string]$exe, [string]$words, [int]$seconds = 6) {
  try {
    $start = New-Object Diagnostics.ProcessStartInfo $exe, $words
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.StandardOutputEncoding = New-Object Text.UTF8Encoding $false
    $run = [Diagnostics.Process]::Start($start)
    try {
      $said = $run.StandardOutput.ReadToEndAsync()
      if (-not $run.WaitForExit($seconds * 1000)) { $run.Kill(); return "(no answer in $seconds seconds)" }
      $run.WaitForExit()
      return $said.Result.Trim()
    } finally { $run.Dispose() }
  } catch { return "(could not be asked: $($_.Exception.GetBaseException().Message))" }
}

# Where films, settings and reports are: as src/ui/files.cpp finds it.
function Get-Gta6Homes {
  if ($env:GTA6D_HOME) { return @($env:GTA6D_HOME) }
  @([Environment]::GetFolderPath('MyDocuments'), $env:LOCALAPPDATA) | Where-Object { $_ } | ForEach-Object { Join-Path $_ 'GTA6 Director' } | Where-Object { Test-Path -LiteralPath $_ }
}

# The films a report can take along: the one that was open last, as Director keeps it with its unsaved changes, and the
# newest saved ones.
function Get-Gta6ReportFilms {
  $homes = @(Get-Gta6Homes)
  # kept-film-unread-<day>.json is one that could not be opened (src/core/film_carry.h).
  $kept = $homes | ForEach-Object { Get-ChildItem -LiteralPath $_ -File -Filter 'kept-film*.json' -ErrorAction SilentlyContinue } |
    Where-Object { $_.Name -notlike 'kept-film-unread*' -and $_.LastWriteTime -gt (Get-Date).AddDays(-7) } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if ($kept) { [pscustomobject]@{ file = $kept; name = 'The film that was open last, with what is not saved yet' } }
  $homes | ForEach-Object { Join-Path $_ 'Films' } | Where-Object { Test-Path -LiteralPath $_ } |
    ForEach-Object { Get-ChildItem -LiteralPath $_ -Recurse -Depth 1 -File -Filter '*.gta6film' -ErrorAction SilentlyContinue } |
    Sort-Object LastWriteTime -Descending | Select-Object -First 8 |
    ForEach-Object { [pscustomobject]@{ file = $_; name = $_.BaseName } }
}

# The movement files a film uses: in "<film> movement" beside it, or in the folder Movement.
function Get-Gta6Movement([IO.FileInfo]$film, [string]$text) {
  $places = @(Join-Path $film.DirectoryName "$($film.BaseName) movement") + @(Get-Gta6Homes | ForEach-Object { Join-Path $_ 'Movement' })
  [regex]::Matches($text, '"file"\s*:\s*"([0-9a-f]{16})"') | ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique | ForEach-Object {
    $id = $_
    $places | ForEach-Object { Join-Path $_ "$id.g6move" } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
  } | ForEach-Object { Get-Item -LiteralPath $_ }
}

# This PC in a few lines. Each is asked for by itself: what cannot be read is left out, and the rest is still there.
function Get-Gta6Pc {
  $say = { param($name, $what) try { $value = & $what; if ($value) { "{0,-16}{1}" -f $name, ($value -join '; ') } } catch { "{0,-16}(could not be read)" -f $name } }
  $gb = { param($bytes) '{0:0.0} GB' -f ($bytes / 1GB) }
  $system = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue
  & $say 'Windows' { "$($system.Caption) $($system.Version)" }
  & $say 'Processor' { (Get-CimInstance Win32_Processor).Name.Trim() }
  & $say 'Memory' { "$(& $gb ($system.TotalVisibleMemorySize * 1KB)), $(& $gb ($system.FreePhysicalMemory * 1KB)) free, with the page file $(& $gb ($system.FreeVirtualMemory * 1KB)) free" }
  & $say 'Graphics card' { Get-CimInstance Win32_VideoController | ForEach-Object { "$($_.Name), driver $($_.DriverVersion)$(if ($_.CurrentHorizontalResolution) { ", $($_.CurrentHorizontalResolution)x$($_.CurrentVerticalResolution) at $($_.CurrentRefreshRate) Hz" })" } }
  & $say 'Screens' { Add-Type -AssemblyName System.Windows.Forms; [Windows.Forms.Screen]::AllScreens | ForEach-Object { "$($_.Bounds.Width)x$($_.Bounds.Height)$(if ($_.Primary) { ' (main)' })" } }
  & $say 'Scaling' { "$([int]((Get-ItemProperty 'HKCU:\Control Panel\Desktop\WindowMetrics' -ErrorAction Stop).AppliedDPI / 96 * 100)) %" }
  & $say 'Keyboard' { [Windows.Forms.InputLanguage]::CurrentInputLanguage.LayoutName }
  & $say 'Antivirus' { (Get-CimInstance -Namespace root/SecurityCenter2 -ClassName AntiVirusProduct -ErrorAction Stop).displayName | Select-Object -Unique }
  & $say 'Free disk space' { @(@($script:Gta6Root) + @(Get-Gta6Homes) | ForEach-Object { [IO.Path]::GetPathRoot($_) } | Select-Object -Unique) | ForEach-Object { "$_ $(& $gb (New-Object IO.DriveInfo $_).AvailableFreeSpace)" } }
}

# Windows' records of programs that crashed or were closed for not answering in the last days. It fails when they cannot be read.
function Get-Gta6Events([int]$days) {
  try { Get-WinEvent -FilterHashtable @{ LogName = 'Application'; ProviderName = 'Application Error', 'Application Hang'; StartTime = (Get-Date).AddDays(-$days) } -ErrorAction Stop }
  catch { if ($_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound*') { throw } }
}

# What Windows wrote down when a program that runs the game, or Director's own, crashed or was closed for not answering.
function Get-Gta6Crashes {
  $known = @($script:Gta6Hosts) + 'gta6d.exe', 'gta6director'
  Get-Gta6Events 3 | Where-Object { $text = $_.Message; @($known | Where-Object { $text -like "*$_*" }).Count } | Select-Object -First 8 |
    ForEach-Object { "$(Format-Gta6Date $_.TimeCreated 'yyyy-MM-dd HH:mm:ss') $($_.ProviderName)`r`n$($_.Message.Trim())`r`n" }
}

# When a program crashed, or was closed for not answering, since then: its name and number, and when it was started. As
# Windows wrote it down, and without the words, which take long to put together.
function Get-Gta6Endings([DateTime]$since) {
  $when = $since.ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ss.fffZ', [Globalization.CultureInfo]::InvariantCulture)
  $query = New-Object Diagnostics.Eventing.Reader.EventLogQuery 'Application', ([Diagnostics.Eventing.Reader.PathType]::LogName),
    "*[System[Provider[@Name='Application Error' or @Name='Application Hang'] and (EventID=1000 or EventID=1002) and TimeCreated[@SystemTime>='$when']]]"
  $number = { param($value) if ($value -is [string]) { [Convert]::ToInt64(($value -replace '^0x'), 16) } else { [long]$value } }   # older Windows has them as text
  $reader = New-Object Diagnostics.Eventing.Reader.EventLogReader $query
  try {
    while ($entry = $reader.ReadEvent()) {
      try {
        $hang = $entry.Id -eq 1002
        $at = if ($hang) { 2 } else { 8 }
        [pscustomobject]@{ name = "$($entry.Properties[0].Value)"; pid = & $number $entry.Properties[$at].Value
          started = [DateTime]::FromFileTime((& $number $entry.Properties[$at + 1].Value)); time = $entry.TimeCreated; hang = $hang }
      } catch { } finally { $entry.Dispose() }
    }
  } finally { $reader.Dispose() }
}

# Whether the last session of the game with Director in it ended by a crash or a freeze, in the last three days, and no
# diagnostic was saved since. The plugin's log says which program that was and until when; a normal close leaves nothing
# with Windows. False when it is not certain.
function Test-Gta6EndedBadly([string]$program) {
  try {
    $log = Join-Path $program 'live\gta6director.log'
    if (-not [IO.File]::Exists($log)) { return $false }
    $last = [regex]::Match((Read-Gta6Tail $log 64KB), '(?m)^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}) \[pid (\d+)\] (.*)$', 'RightToLeft')
    if (-not $last.Success) { return $false }
    # It was out of the game before that ended (src/plugin/plugin_main.cpp).
    if ($last.Groups[3].Value -match '^(unloading|refusing|not taken out cleanly|another copy)') { return $false }
    $until = [DateTime]::ParseExact($last.Groups[1].Value, 'yyyy-MM-ddTHH:mm:ss.fff', [Globalization.CultureInfo]::InvariantCulture)
    if ($until -lt (Get-Date).AddDays(-3)) { return $false }
    $end = @(Get-Gta6Endings $until.AddSeconds(-5)) | Where-Object { $_.name -in $script:Gta6Hosts -and $_.pid -eq [long]$last.Groups[2].Value -and $_.started -le $until } | Select-Object -Last 1
    if (-not $end) { return $false }
    # One made while the game stood still has all there is.
    $since = if ($end.hang) { $until } else { $end.time }
    $folders = @(Get-Gta6Homes | ForEach-Object { (Join-Path $_ 'Diagnostics'), (Join-Path $_ 'Reports'), (Get-Gta6ChosenFolder $_) }) + (Join-Path $program 'Diagnostics')   # Reports: until 0.2.1
    foreach ($folder in $folders) {
      if ($folder -and @(Get-ChildItem -LiteralPath $folder -File -Filter 'GTA6 Director *.zip' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $since }).Count) { return $false }
    }
    return $true
  } catch { return $false }
}

# Programs beside the game that draw into it or hook it.
function Get-Gta6Others {
  $overlays = 'RTSS', 'MSIAfterburner', 'Discord', 'obs64', 'GameBar', 'NVIDIA Overlay', 'nvcontainer', 'Medal', 'steam', 'Overwolf', 'SpecialK', 'Lossless Scaling'
  $running = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -in $overlays } | ForEach-Object ProcessName | Select-Object -Unique)
  if ($running) { "Running beside it: $($running -join ', ')" }
}

# The folder for diagnostics that was chosen in the editor, or nothing.
function Get-Gta6ChosenFolder([string]$place) {
  try { "$(([IO.File]::ReadAllText((Join-Path $place 'settings.json')) | ConvertFrom-Json).diagnostics_folder)" } catch { }
}

# The folder the person chose for them in the editor, or Diagnostics beside the films.
function Get-Gta6DiagnosticFolder([string]$program) {
  $homes = @(Get-Gta6Homes)
  foreach ($place in $homes) {
    $chosen = Get-Gta6ChosenFolder $place
    # A drive that is not there now, or takes no files, must not keep a report from being made.
    if ($chosen -and (Test-Gta6Writable $chosen)) { return $chosen }
  }
  return Join-Path $(if ($homes) { $homes[0] } else { $program }) 'Diagnostics'
}

# Where the editor writes its film for this: a folder of its own among the temporary files (src/core/diagnostic_files.h).
function Test-Gta6GivenFilm([IO.FileInfo]$file) {
  $file.Directory.Name -like 'gta6-report-film-*' -and $file.Directory.Parent.FullName.TrimEnd('\') -eq (New-Object IO.DirectoryInfo ([IO.Path]::GetTempPath())).FullName.TrimEnd('\')
}

# Makes the zip, `zip` when the editor named it, and gives its path. `film` is one of Get-Gta6ReportFilms, or nothing.
function New-Gta6Report([string]$program, [string]$version, [string]$words, $film, [string]$zip) {
  $homes = @(Get-Gta6Homes)
  if (-not $zip) { $zip = Join-Path (Get-Gta6DiagnosticFolder $program) "GTA6 Director diagnostic $(Format-Gta6Date (Get-Date) 'yyyy-MM-dd HHmmss').zip" }
  $to = Split-Path -Parent $zip
  $work = Join-Path ([IO.Path]::GetTempPath()) "gta6-report-$PID-$([DateTime]::UtcNow.Ticks)"
  $utf8 = New-Object Text.UTF8Encoding $false
  $left = New-Object Collections.Generic.List[string]
  $file = $null
  $whole = $false
  $put = { param($name, $text)
    $path = Join-Path $work $name
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    [IO.File]::WriteAllText($path, (Hide-Gta6Names $text), $utf8)
  }
  try {
    [IO.Directory]::CreateDirectory($work) | Out-Null
    [IO.Directory]::CreateDirectory($to) | Out-Null

    # The files Director runs from: a virus scanner takes one out now and then.
    $files = foreach ($name in 'tool\gta6d.exe', 'plugin\gta6director.dll') {
      $path = Join-Path $program $name
      if (Test-Path -LiteralPath $path) { "$name  $((Get-Item -LiteralPath $path).Length) bytes  $(Get-Gta6Hash $path)" } else { "$name  MISSING" }
    }

    $exe = Join-Path $program 'tool\gta6d.exe'
    $facts = Start-Gta6Facts $program
    $health = $null
    $status = $null
    if (Test-Path -LiteralPath $exe) {
      $said = Read-Gta6Answer $exe 'status'
      try { $status = $said | ConvertFrom-Json } catch { }
      Add-Gta6HostFacts $facts $status
      $answers = New-Object Collections.Generic.List[string]
      $answers.Add('> status')
      $answers.Add([string]$said)
      if ($status -and $status.pipe) {
        # Only questions (report-facts.ps1).
        $asked = Read-Gta6Questions $exe
        foreach ($line in $asked.lines) { $answers.Add([string]$line) }
        $health = $asked.health
      }
      & $put 'now.txt' ($answers -join "`r`n")
    } else { Add-Gta6HostFacts $facts $status }

    $live = Join-Path $program 'live'
    foreach ($log in @{ name = 'gta6director.log'; most = 6MB }, @{ name = 'gta6director.log.old'; most = 2MB }, @{ name = 'pass.log'; most = 2MB }) {
      $path = Join-Path $live $log.name
      if (Test-Path -LiteralPath $path) { try { & $put "log\$($log.name)" (Read-Gta6Tail $path $log.most) } catch { $left.Add("$($log.name): $($_.Exception.GetBaseException().Message)") } }
    }
    foreach ($place in $homes) {
      Get-ChildItem -LiteralPath $place -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -eq 'settings.json' -or ($_.Name -like 'left-behind-*.txt' -and $_.LastWriteTime -gt (Get-Date).AddDays(-7)) } |
        ForEach-Object { try { & $put "settings\$($_.Name)" (Read-Gta6Tail $_.FullName 1MB) } catch { $left.Add("$($_.Name): $($_.Exception.GetBaseException().Message)") } }
    }
    $crashes = @(Receive-Gta6Part $facts.crashes)
    if ($crashes) { & $put 'crashes.txt' ($crashes -join "`r`n") }

    $movement = @()
    if ($film) {
      $text = Read-Gta6Tail $film.file.FullName 64MB
      & $put "film\$($film.file.Name)" $text
      $movement = @(Get-Gta6Movement $film.file $text | Sort-Object Length, Name)
    }

    $setup = Get-Gta6FactLines $facts $status $health

    # The zip is written once: the texts, then the movement, which hardly gets any smaller in it, the smallest file first and
    # for as long as the next one surely fits. The report goes in last and says what was left out.
    Add-Type -AssemblyName System.IO.Compression
    $file = [IO.File]::Open($zip, 'Create', 'ReadWrite')
    try {
      $open = New-Object IO.Compression.ZipArchive $file, ([IO.Compression.ZipArchiveMode]::Create)
      try {
        $pack = { param($path, $name)
          $from = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
          try {
            $to = $open.CreateEntry($name).Open()
            try { $from.CopyTo($to) } finally { $to.Dispose() }
          } finally { $from.Dispose() }
        }
        foreach ($text in Get-ChildItem -LiteralPath $work -Recurse -File) { & $pack $text.FullName $text.FullName.Substring($work.Length + 1).Replace('\', '/') }
        $most = $script:Gta6ReportLimit - 256KB   # the report, and the zip's own list
        $added = 0
        foreach ($one in $movement) {
          if ($file.Position + $one.Length -gt $most) { $left.Add("film/movement/$($one.Name): no room left for it ($([Math]::Round($one.Length / 1MB, 1)) MB)"); continue }
          try { & $pack $one.FullName "film/movement/$($one.Name)"; $added++ } catch { $left.Add("film/movement/$($one.Name): $($_.Exception.GetBaseException().Message)") }
        }
        $summary = New-Object Collections.Generic.List[string]
        foreach ($line in 'GTA6 Director diagnostic', "Made            $(Format-Gta6Date (Get-Date) 'yyyy-MM-dd HH:mm:ss zzz')", "Director        $version",
          "What went wrong $(if ($words) { $words } else { '(nothing was written)' })",
          "Film            $(if ($film) { "$($film.file.Name)$(if (Test-Gta6GivenFilm $film.file) { ', as it is in the editor' }), written $(Format-Gta6Date $film.file.LastWriteTime 'yyyy-MM-dd HH:mm:ss'), $added recorded movement file(s)" } else { 'none was added' })", '',
          "Game            $(if (-not $status) { 'could not be asked' } elseif ($status.running) { "$($status.host) $($status.build), Director $(if ($status.pipe) { 'answers' } elseif ($status.loaded) { 'is in it but does not answer' } else { 'is not in it' })" } else { "not open. $($status.why)" })",
          "Crashes         $(if ($facts.crashes.said) { "not known $($facts.crashes.said)" } else { "$($crashes.Count) in the last three days" })", '') { $summary.Add([string]$line) }
        foreach ($line in $setup.top) { $summary.Add([string]$line) }
        $summary.Add('')
        foreach ($line in $setup.rest) { $summary.Add([string]$line) }
        foreach ($line in $files) { $summary.Add([string]$line) }
        if ($left.Count) {
          $summary.Add('')
          $summary.Add('Left out')
          foreach ($line in $left) { $summary.Add($line) }
        }
        & $put 'report.txt' ($summary -join "`r`n")
        & $pack (Join-Path $work 'report.txt') 'report.txt'
      } finally { $open.Dispose() }
    } finally { $file.Dispose() }
    $whole = $true
    return $zip
  } finally {
    # Half a zip is of no use to anybody.
    if (-not $whole -and $file) { try { [IO.File]::Delete($zip) } catch { } }
    if (Get-Command Close-Gta6Pool -ErrorAction SilentlyContinue) { Close-Gta6Pool }
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
  }
}

# The menu's part: two questions, then the zip.
function Start-Gta6Report([string]$program, [string]$version, [string]$zip, [string]$open, [switch]$Ask) {
  $words = ''
  $film = $null
  if ($Ask) {
    $words = Read-Host 'What went wrong? One line is enough'
    $films = @(Get-Gta6ReportFilms)
    if ($films) {
      Write-Host 'Films' -ForegroundColor Cyan
      for ($i = 0; $i -lt $films.Count; $i++) { Write-Host "  $($i + 1)  $($films[$i].name)  $($films[$i].file.LastWriteTime.ToString('MMM d, HH:mm'))" }
      do { $pick = Read-Host 'Which film does it happen in? Type its number to add it, or press Enter for none' } until ($pick -eq '' -or ($pick -match '^\d{1,2}$' -and [int]$pick -ge 1 -and [int]$pick -le $films.Count))
      if ($pick) { $film = $films[[int]$pick - 1] }
    }
  }
  # From the editor: the film as it is there, or the one it kept last when that could not be written.
  if ($open -and [IO.File]::Exists($open)) { $film = [pscustomobject]@{ file = Get-Item -LiteralPath $open; name = $open } }
  elseif ($zip) { $film = Get-Gta6ReportFilms | Select-Object -First 1 | Where-Object { $_.file.Name -like 'kept-film*' } }
  Write-Host 'Saving the diagnostic...'
  try { $zip = New-Gta6Report $program $version $words $film $zip }
  finally { if ($film -and (Test-Gta6GivenFilm $film.file)) { Remove-Item -LiteralPath $film.file.DirectoryName -Recurse -Force -ErrorAction SilentlyContinue } }
  Write-Host "The diagnostic is saved ($([Math]::Max(1, [int]((Get-Item -LiteralPath $zip).Length / 1KB))) KB):" -ForegroundColor Green
  Write-Host "  $zip"
  Write-Host 'It has the logs, your settings, facts about your PC, and the names and versions of your mods and of the program that runs the game in it. Your Windows user name is taken out, but film names and folder names are not, so look through it before you post it in public.'
  Write-Host 'Send it to whoever helps you, or add it to a bug report: https://github.com/Marayco/GTA6-Director/issues/new/choose'
  if ($Ask -and -not $env:GTA6D_HOME) { Start-Process explorer.exe "/select,`"$zip`"" }
}

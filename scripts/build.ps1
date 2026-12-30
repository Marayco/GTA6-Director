# Builds GTA6 Director with MSVC `cl` directly (no CMake), then runs the offline gate.
#
#   scripts/build.ps1                       build what is out of date, run all offline tests
#   scripts/build.ps1 -Target tests         unit tests only
#   scripts/build.ps1 -Target plugin        plugin DLL only (what `gta6 reload` builds)
#   scripts/build.ps1 -Target ui            the editor interface and its stand-alone lab
#   scripts/build.ps1 -NoTests              build without running tests
#   scripts/build.ps1 -Clean                compile and link everything again
#   scripts/build.ps1 -DryRun               say what is out of date and why, and build nothing
#   scripts/build.ps1 -TestJobs 1           run the tests one at a time (3 at a time by default)
#
# Only what is out of date is compiled and linked: scripts/build-steps.ps1 says when that is. The
# tests run side by side, each with its output kept and printed whole, in the usual order. At the
# end the build says how long each step took (also in build\obj\<config>\times.txt).
#
# KinHook is found through -KinHookRoot, the KINHOOK_ROOT environment variable, or "kinhookRoot" in
# local.json at the repository root (see local.example.json).

param(
  [ValidateSet('all', 'tests', 'plugin', 'tool', 'ui')]
  [string]$Target = 'all',
  [ValidateSet('Release', 'Debug', 'Fast')]
  [string]$Config = 'Release',
  [string]$KinHookRoot,
  [switch]$NoTests,
  [switch]$Clean,
  [switch]$DryRun,
  [switch]$Ltcg,
  [ValidateRange(1, 16)]
  [int]$TestJobs = 3
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'build-steps.ps1')

$wholeBuild = [Diagnostics.Stopwatch]::StartNew()
$buildStarted = [DateTime]::UtcNow.Ticks
$times = New-Object Collections.Generic.List[object]
function Add-Time([string]$what, [double]$seconds) { $times.Add([pscustomobject]@{ what = $what; seconds = $seconds }) }

$wantTests = $Target -in 'all', 'tests'
$wantPlugin = $Target -in 'all', 'plugin'
$wantTool = $Target -in 'all', 'tool', 'plugin'
$wantUi = $Target -in 'all', 'ui'

$kinhookLib = $null
if ($wantPlugin -or $wantTests) {
  if (-not $KinHookRoot) { $KinHookRoot = Get-Gta6Setting 'kinhookRoot' 'KINHOOK_ROOT' }
}
if ($wantPlugin) {
  if (-not $KinHookRoot -or -not (Test-Path -LiteralPath (Join-Path $KinHookRoot 'include\kinhook\kinhook.hpp'))) {
    throw "KinHook not found. Pass -KinHookRoot, set KINHOOK_ROOT, or set kinhookRoot in local.json."
  }
  $kinhookConfig = if ($Config -eq 'Fast') { 'Release' } else { $Config }
  $kinhookLib = Join-Path $KinHookRoot "build\x64-$kinhookConfig\kinhook.lib"
  # Built when it is missing, and again when its sources are newer than the library. Its own tests
  # are its own matter: they do not hold up a build of the director.
  $libInfo = Get-Item -LiteralPath $kinhookLib -ErrorAction SilentlyContinue
  $newer = if ($libInfo) {
    Get-ChildItem -LiteralPath (Join-Path $KinHookRoot 'include'), (Join-Path $KinHookRoot 'src') -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object { $_.LastWriteTimeUtc -gt $libInfo.LastWriteTimeUtc } | Select-Object -First 1
  }
  if ($DryRun -and -not $libInfo) { throw "KinHook is not built yet ($kinhookLib); a build would build it first." }
  if (-not $DryRun -and (-not $libInfo -or $newer)) {
    Write-Host "Building KinHook (x64, $kinhookConfig) first..." -ForegroundColor Cyan
    $kinhookBuild = (Join-Path $KinHookRoot 'scripts\build.ps1').Replace("'", "''")
    & powershell -NoProfile -ExecutionPolicy Bypass -Command "& '$kinhookBuild' -Arch x64 -Config $kinhookConfig -RunTests:`$false; exit `$LASTEXITCODE"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $kinhookLib)) { throw "KinHook build failed." }
  }
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install the Visual Studio C++ build tools." }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "Visual Studio C++ x64 tools not found." }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsall.bat'

# What the compiler and the linker are, as far as their output goes: an object made by another
# compiler, against another Windows SDK, or with other CL / _CL_ options is compiled again. (/MP in
# _CL_ only says how many files cl compiles at once.)
$vcVersion = "$(Get-Content -ErrorAction SilentlyContinue (Join-Path $vsPath 'VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt'))".Trim()
$sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include'
$sdkVersion = ''
if (Test-Path $sdkRoot) {
  $sdkVersion = "$(Get-ChildItem -Path $sdkRoot -Directory | Where-Object { $_.Name -match '^\d+(\.\d+)+$' } |
    Sort-Object { [version]$_.Name } | Select-Object -Last 1 -ExpandProperty Name)"
}
$toolchain = "msvc $vcVersion; sdk $sdkVersion; CL=$env:CL; _CL_=$(("$env:_CL_" -replace '(?i)[/-]MP\d*', '').Trim())"
# The linker takes options from LINK and _LINK_ as well: a program made with others is made again.
$linkchain = "$toolchain; LINK=$env:LINK; _LINK_=$env:_LINK_"

$build = Join-Path $root 'build'
$objRoot = Join-Path $build "obj\$Config"
$dirs = @{
  core   = Join-Path $objRoot 'core'
  plugin = Join-Path $objRoot 'plugin'
  tool   = Join-Path $objRoot 'tool'
  tests  = Join-Path $objRoot 'tests'
  imgui  = Join-Path $objRoot 'imgui'
  ui     = Join-Path $objRoot 'ui'
  lab    = Join-Path $objRoot 'ui-lab'
  outUi  = Join-Path $build 'ui'
  outPlugin = Join-Path $build 'plugin'
  outTool   = Join-Path $build 'tool'
  outTests  = Join-Path $build 'tests'
}
foreach ($d in $dirs.Values) { New-Item -ItemType Directory -Force -Path $d | Out-Null }

$opt = if ($Config -eq 'Release') { "/O2 /Ob3 /Gy /Gw /Zc:inline /GR- /arch:AVX2 /DNDEBUG /MT$(if ($Ltcg) { ' /GL' })" } elseif ($Config -eq 'Fast') { '/Od /DNDEBUG /MT' } else { '/Od /Zi /MTd' }
$linkOpt = if ($Config -eq 'Release') { "/MAP /OPT:REF /OPT:ICF$(if ($Ltcg) { ' /LTCG' })" } elseif ($Config -eq 'Fast') { '/INCREMENTAL' } else { '/MAP' }
$exeLinkOpt = if ($Config -eq 'Release') { " /OPT:REF /OPT:ICF$(if ($Ltcg) { ' /LTCG' })" } else { '' }
# /EHa: a fault that is caught (core/guarded_call.h) lets go of the locks it leaves; under /EHsc they stay taken and the
# game stands. Of all of our own code: the parts are linked together, and tests\guarded_call_tests.cpp tries it.
# /bigobj: src\plugin\director.cpp has more sections than a plain object file holds, with some versions of the compiler.
$common = "/nologo /c /MP /std:c++17 /EHa /bigobj /W4 /WX /wd4100 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE $opt"
$inc = "/I`"$root\src`""

function Sources([string]$dir) {
  Get-ChildItem -Path (Join-Path $root $dir) -Filter *.cpp | Sort-Object Name | ForEach-Object { $_.FullName }
}
function Objects([string]$objDir, $sources) {
  $sources | ForEach-Object { Get-ObjectPath $objDir $_ }
}
# cmd.exe takes no line longer than 8,191 characters and does not say so: the linker is handed
# what is left of the line and answers "cannot open file '||.obj'". A list of the tree's files
# grows with the tree and with the length of the path it sits under, so every such list goes to
# the compiler or the linker in a response file, and a line keeps a handful of paths
# (tests\build_plan_tests.py).
function FileList([string]$name, $files) {
  $path = [IO.Path]::Combine($objRoot, "$name.rsp")
  if (-not $DryRun) { Write-FileList $path $files }
  '@"' + $path + '"'
}

# The steps of this build: the ones that run now, and the plan of a build of this target that made
# everything again (plan-<target>.cmd, which nothing runs: tests\build_plan_tests.py measures its lines).
$steps = New-Object Collections.Generic.List[object]
$plan = New-Object Collections.Generic.List[string]
# Every file a step that runs now writes: what is made from one of them is made again too.
$written = @{}

# Builds a precompiled header (.pch + .obj) once per folder so STL / Windows / ImGui headers are not re-parsed 300+ times.
function Add-Pch([string]$name, [string]$headerRel, [string]$srcPath, [string]$objDir, [string]$flags, [string[]]$headers) {
  $pchFile = Join-Path $objDir "$name.pch"
  $pchObj = Join-Path $objDir "$name.pch.obj"
  $cmd = "cl $flags /Yc`"$headerRel`" /Fp`"$pchFile`" /Fo`"$pchObj`" `"$srcPath`""
  $inputs = @($srcPath) + $headers
  Add-Made "pch $name" $pchFile $cmd $inputs -Chain $toolchain
  return @{ file = $pchFile; obj = $pchObj; header = $headerRel }
}

# One folder of sources, one cl command: only the sources whose objects are out of date.
function Add-Compile([string]$name, [string[]]$sources, [string]$objDir, [string]$flags, $Pch = $null) {
  $depsDir = Join-Path $objDir 'deps'
  New-Item -ItemType Directory -Force -Path $depsDir | Out-Null
  $useFlags = $flags
  $forceAll = [bool]$Clean
  if ($Pch) {
    $useFlags = "$flags /FI`"$($Pch.header)`" /Yu`"$($Pch.header)`" /Fp`"$($Pch.file)`""
    if ($written.ContainsKey($Pch.file.ToLowerInvariant())) { $forceAll = $true }
  }
  $key = "cl $useFlags | $toolchain"
  $tail = "/Fo`"$objDir\\`" /sourceDependencies `"$depsDir`""
  $plan.Add("cl $useFlags $(FileList "$name-src.plan-$Target" $sources) $tail")
  $stale = Get-StaleSources $sources $objDir $key -All:$forceAll
  if ($stale.Count -eq 0) { return }
  $todo = @($stale | ForEach-Object { $_[0] })
  foreach ($s in $todo) { $written[(Get-ObjectPath $objDir $s).ToLowerInvariant()] = $true }
  $steps.Add([pscustomobject]@{
    what = "cl $name ($($todo.Count) of $($sources.Count))"
    why = "$([IO.Path]::GetFileName($stale[0][0])): $($stale[0][1])"
    command = "cl $useFlags $(FileList "$name-src" $todo) $tail"
    compile = $true
    # What its record needs once it has run (Write-UnitRecord, called where the build runs).
    sources = $todo
    objDir = $objDir
    key = $key
  })
}

# A file made from others (a program, a library's resources) by one command. Steps of one -Group
# take one line of the times between them.
function Add-Made([string]$what, [string]$out, [string]$command, [string[]]$inputs, [string[]]$watch = @(), [string]$Group = '', [string]$Chain = $linkchain) {
  $plan.Add($command)
  $key = Get-StepKey "$command | $Chain" $inputs
  $why = Get-MadeProblem $out $key $inputs $watch -All:$Clean
  if ($null -eq $why) {
    $upstream = @($inputs | Where-Object { $written.ContainsKey($_.ToLowerInvariant()) } | Select-Object -First 1)
    if ($upstream.Count) { $why = "$([IO.Path]::GetFileName($upstream[0])) is made again" }
  }
  if ($null -eq $why) { return }
  $written[$out.ToLowerInvariant()] = $true
  $steps.Add([pscustomobject]@{
    what = $what
    why = $why
    command = $command
    compile = $false
    group = $Group
    # What its record needs once it has run (Write-MadeRecord).
    out = $out
    key = $key
    inputs = $inputs
  })
}

$pchCoreH = Join-Path $root 'src\pch\pch_core.h'
$pchCore = Add-Pch 'core' 'pch/pch_core.h' (Join-Path $root 'src\pch\pch_core.cpp') $dirs.core "$common $inc" @($pchCoreH)
$coreSrc = Sources 'src\core'
$coreObj = @($pchCore.obj) + @(Objects $dirs.core $coreSrc)
$coreObjList = FileList 'core-obj' $coreObj
Add-Compile 'core' $coreSrc $dirs.core "$common $inc" -Pch $pchCore
$coreLib = Join-Path $objRoot 'core.lib'
Add-Made 'lib core.lib' $coreLib "lib /nologo $coreObjList /OUT:`"$coreLib`"" $coreObj -Chain $toolchain

# The catalog's pictures (assets\portraits, one PNG a kind of soldier) are packed into one file
# and go into the plugin and the lab as a resource (src\core\portrait_pack.h). The pack is made
# again only when a picture or the packer changed, and kept as it was when its bytes come out the
# same, so that nothing is linked again for it.
$assetsRes = $null
if ($wantPlugin -or $wantUi) {
  $gen = Join-Path $build 'gen'
  New-Item -ItemType Directory -Force -Path $gen | Out-Null
  $portraits = Join-Path $root 'assets\portraits'
  $pack = Join-Path $gen 'portraits.bin'
  $packer = Join-Path $PSScriptRoot 'pack-portraits.ps1'
  $pictures = @()
  if (Test-Path $portraits) { $pictures = @(Get-ChildItem -LiteralPath $portraits -Filter *.png -File | Sort-Object Name | ForEach-Object { $_.FullName }) }
  $packInputs = @($packer) + $pictures
  $packKey = Get-StepKey "pack-portraits $portraits" $packInputs
  $packWhy = Get-MadeProblem $pack $packKey $packInputs -All:$Clean
  if ($null -ne $packWhy -and -not $DryRun) {
    $packWatch = [Diagnostics.Stopwatch]::StartNew()
    $packStarted = [DateTime]::UtcNow.Ticks
    $fresh = Join-Path $gen 'portraits.new.bin'
    & $packer -Source $portraits -Out $fresh
    $same = (Test-Path $pack) -and ((Get-FileHash $pack).Hash -eq (Get-FileHash $fresh).Hash)
    if ($same) { Remove-Item -LiteralPath $fresh } else { Move-Item -LiteralPath $fresh -Destination $pack -Force }
    Write-MadeRecord $pack $packKey $packInputs $packStarted
    Add-Time 'pack the portraits' $packWatch.Elapsed.TotalSeconds
  } elseif ($null -ne $packWhy) {
    # A dry run makes no pack, so it counts the pack as made again: what is made from it is listed.
    Write-Host "  would pack the portraits: $packWhy"
    $written[$pack.ToLowerInvariant()] = $true
  }
  $vehiclePreviews = Join-Path $root 'assets\vehicle_previews'
  $vehiclePack = Join-Path $gen 'vehicle_previews.bin'
  $vehiclePictures = @()
  if (Test-Path $vehiclePreviews) { $vehiclePictures = @(Get-ChildItem -LiteralPath $vehiclePreviews -Filter *.png -File | Sort-Object Name | ForEach-Object { $_.FullName }) }
  $vPackInputs = @($packer) + $vehiclePictures
  $vPackKey = Get-StepKey "pack-portraits $vehiclePreviews 240x135" $vPackInputs
  $vPackWhy = Get-MadeProblem $vehiclePack $vPackKey $vPackInputs -All:$Clean
  if ($null -ne $vPackWhy -and -not $DryRun) {
    $vPackWatch = [Diagnostics.Stopwatch]::StartNew()
    $vPackStarted = [DateTime]::UtcNow.Ticks
    $vFresh = Join-Path $gen 'vehicle_previews.new.bin'
    & $packer -Source $vehiclePreviews -Out $vFresh -Width 240 -Height 135
    $vSame = (Test-Path $vehiclePack) -and ((Get-FileHash $vehiclePack).Hash -eq (Get-FileHash $vFresh).Hash)
    if ($vSame) { Remove-Item -LiteralPath $vFresh } else { Move-Item -LiteralPath $vFresh -Destination $vehiclePack -Force }
    Write-MadeRecord $vehiclePack $vPackKey $vPackInputs $vPackStarted
    Add-Time 'pack the vehicle previews' $vPackWatch.Elapsed.TotalSeconds
  } elseif ($null -ne $vPackWhy) {
    Write-Host "  would pack the vehicle previews: $vPackWhy"
    $written[$vehiclePack.ToLowerInvariant()] = $true
  }
  Reset-Stamps
  $assetsRes = Join-Path $gen 'assets.res'
  $rc = Join-Path $root 'src\ui\assets.rc'
  # Pack plain-text catalogs (data\*.txt) with XPRESS_HUFF into build\gen\data\*.txt (src\core\packed_resource.h).
  $data = Join-Path $root 'data'
  $packedData = Join-Path $gen 'data'
  $dataPacker = Join-Path $PSScriptRoot 'pack-data.ps1'
  $peds = Join-Path $data 'peds.txt'
  $scenes = Join-Path $data 'scenarios.txt'
  $duos = Join-Path $data 'duos.txt'
  $vehicleList = Join-Path $data 'vehicles.txt'
  $propList = Join-Path $data 'props.txt'
  $weaponList = Join-Path $data 'weapons.txt'
  $placeList = Join-Path $data 'places.txt'
  $partList = Join-Path $data 'vehicle_parts.txt'
  $wardrobeList = Join-Path $data 'wardrobe.txt'
  $performanceList = Join-Path $data 'performances.txt'
  $performanceWays = Join-Path $data 'performance_ways.txt'
  $faceList = Join-Path $data 'faces.txt'
  $missionList = Join-Path $data 'missions.txt'
  $dataFiles = @($peds, $scenes, $duos, $vehicleList, $propList, $weaponList, $placeList, $partList, $wardrobeList, $performanceList, $performanceWays, $faceList, $missionList)
  $dataPackInputs = @($dataPacker) + $dataFiles
  $dataStamp = Join-Path $packedData 'missions.txt'
  $dataPackKey = Get-StepKey "pack-data $data" $dataPackInputs
  $dataPackWhy = Get-MadeProblem $dataStamp $dataPackKey $dataPackInputs -All:$Clean
  if ($null -ne $dataPackWhy -and -not $DryRun) {
    $dpWatch = [Diagnostics.Stopwatch]::StartNew()
    $dpStarted = [DateTime]::UtcNow.Ticks
    & $dataPacker -SourceDir $data -OutDir $packedData
    Write-MadeRecord $dataStamp $dataPackKey $dataPackInputs $dpStarted
    Add-Time 'pack the data catalogs' $dpWatch.Elapsed.TotalSeconds
  } elseif ($null -ne $dataPackWhy) {
    Write-Host "  would pack the data catalogs: $dataPackWhy"
    $written[$dataStamp.ToLowerInvariant()] = $true
  }
  $rcInputs = @($rc, $pack, $vehiclePack, $dataStamp) + $dataFiles
  Add-Made 'rc assets' $assetsRes "rc /nologo /i `"$gen`" /i `"$packedData`" /i `"$data`" /fo `"$assetsRes`" `"$rc`"" $rcInputs
}

# Dear ImGui is third-party code, built with its own warning level. The plugin draws with the
# Direct3D 12 backend (the game's), the stand-alone lab with Direct3D 11 and the Win32 one.
$imguiRoot = Join-Path $root 'third_party\imgui'
$iinc = "/I`"$imguiRoot`""
$imguiCoreSrc = @(Get-ChildItem -Path $imguiRoot -Filter *.cpp | Sort-Object Name | ForEach-Object { $_.FullName })
$imguiPluginSrc = $imguiCoreSrc + @(Join-Path $imguiRoot 'backends\imgui_impl_dx12.cpp')
$imguiLabSrc = $imguiCoreSrc + @((Join-Path $imguiRoot 'backends\imgui_impl_dx11.cpp'), (Join-Path $imguiRoot 'backends\imgui_impl_win32.cpp'))
if ($wantPlugin -or $wantUi) {
  $imguiSrc = @()
  if ($wantPlugin) { $imguiSrc += $imguiPluginSrc }
  if ($wantUi) { $imguiSrc += $imguiLabSrc }
  $imguiSrc = @($imguiSrc | Select-Object -Unique)
  $thirdParty = "/nologo /c /MP /std:c++17 /EHsc /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE $opt"
  Add-Compile 'imgui' $imguiSrc $dirs.imgui "$thirdParty $iinc"
}

# The editor (src\ui) is drawn by both: in the game by the plugin, on its own by the lab.
$uiSrc = Sources 'src\ui'
$uiObj = Objects $dirs.ui $uiSrc
if ($wantPlugin -or $wantUi) {
  $pchUiH = Join-Path $root 'src\pch\pch_ui.h'
  $pchUi = Add-Pch 'ui' 'pch/pch_ui.h' (Join-Path $root 'src\pch\pch_ui.cpp') $dirs.ui "$common $inc $iinc" @($pchCoreH, $pchUiH, (Join-Path $imguiRoot 'imgui.h'), (Join-Path $imguiRoot 'imgui_internal.h'))
  $uiObj = @($pchUi.obj) + @($uiObj)
  Add-Compile 'ui' $uiSrc $dirs.ui "$common $inc $iinc" -Pch $pchUi
}

# The shaders (src\shaders, one file a program: <name>.vs.hlsl or <name>.ps.hlsl) are compiled here, by the
# Windows SDK's fxc, into headers the plugin includes ("shaders/blur_fill_ps.h": kBlurFillPs). Compiled in the
# game, the grade's took four to six seconds of the thread that presents its frames, and a mistake in one was
# seen only there. Made before the sources that include them are looked at (the plugin's, the lab's, and
# tests\depth_blur_tests.cpp and overlay_pass_tests.cpp): what includes a new one is compiled again.
$shadersDue = 0   # in a dry run
if ($wantPlugin -or $wantTests -or $wantUi) {
  $gen = Join-Path $build 'gen'
  $shaders = Join-Path $root 'src\shaders'
  $shaderGen = Join-Path $gen 'shaders'
  New-Item -ItemType Directory -Force -Path $shaderGen | Out-Null
  $fxc = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin\$sdkVersion\x64\fxc.exe"
  if (-not (Test-Path $fxc)) { throw "fxc.exe not found ($fxc); install the Windows SDK." }
  $shared = @(Get-ChildItem -LiteralPath $shaders -Filter *.hlsli -File | Sort-Object Name | ForEach-Object { $_.FullName })
  $shaderWatch = [Diagnostics.Stopwatch]::StartNew()
  $shadersMade = 0
  $shaderHeaders = @{}
  foreach ($file in Get-ChildItem -LiteralPath $shaders -Filter *.hlsl -File | Where-Object { $_.Extension -eq '.hlsl' } | Sort-Object Name) {
    $parts = [IO.Path]::GetFileNameWithoutExtension($file.Name).Split('.')   # name, stage
    $name = "k$((($parts[0].Split('_') + $parts[1]) | ForEach-Object { $_.Substring(0, 1).ToUpperInvariant() + $_.Substring(1) }) -join '')"
    $header = Join-Path $shaderGen "$($parts[0])_$($parts[1]).h"
    $shaderHeaders[(Split-Path -Leaf $header).ToLowerInvariant()] = $true
    $arguments = @('/nologo', '/WX', '/O3', '/T', "$($parts[1])_5_0", '/E', 'main', '/Vn', $name, '/Fh', $header, $file.FullName)
    $shaderInputs = @($file.FullName) + $shared
    $shaderKey = Get-StepKey "fxc $arguments | $toolchain" $shaderInputs
    $shaderWhy = Get-MadeProblem $header $shaderKey $shaderInputs -All:$Clean
    if ($null -eq $shaderWhy) { continue }
    if ($DryRun) {
      Write-Host "  would compile the shader $($file.Name), and what includes it: $shaderWhy"
      $shadersDue++
      continue
    }
    $shaderStarted = [DateTime]::UtcNow.Ticks
    $said = & $fxc $arguments
    if ($LASTEXITCODE -ne 0) {
      $said | ForEach-Object { Write-Host $_ }
      throw "The shader $($file.Name) does not compile."
    }
    Write-MadeRecord $header $shaderKey $shaderInputs $shaderStarted
    $shadersMade++
  }
  # The header of a shader that is gone would keep what still includes it building.
  foreach ($old in Get-ChildItem -LiteralPath $shaderGen -Filter *.h -File | Where-Object { $_.Extension -eq '.h' -and -not $shaderHeaders.ContainsKey($_.Name.ToLowerInvariant()) }) {
    if ($DryRun) { Write-Host "  would remove $($old.Name): its shader is gone"; $shadersDue++; continue }
    Remove-Item -LiteralPath $old.FullName, "$($old.FullName).built" -ErrorAction SilentlyContinue
    $shadersMade++
  }
  if ($shadersMade) {
    Add-Time "fxc ($shadersMade shaders)" $shaderWatch.Elapsed.TotalSeconds
    Reset-Stamps
  }
}

if ($wantPlugin) {
  $src = Sources 'src\plugin'
  $xinc = "/I`"$KinHookRoot\include`" /I`"$KinHookRoot\third_party\zydis\amalgamated-dist`" /DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD /I`"$gen`""
  $pchPluginH = Join-Path $root 'src\pch\pch_plugin.h'
  $pchPlugin = Add-Pch 'plugin' 'pch/pch_plugin.h' (Join-Path $root 'src\pch\pch_plugin.cpp') $dirs.plugin "$common $inc $iinc $xinc" @($pchCoreH, $pchPluginH, (Join-Path $imguiRoot 'imgui.h'), (Join-Path $root 'src\plugin\log.h'))
  $obj = @($pchPlugin.obj) + @(Objects $dirs.plugin $src)
  $imguiObj = Objects $dirs.imgui $imguiPluginSrc
  Add-Compile 'plugin' $src $dirs.plugin "$common $inc $iinc $xinc" -Pch $pchPlugin
  $inputs = @($obj) + @($uiObj) + @($imguiObj)
  $objList = FileList 'plugin-obj' $inputs
  $dll = Join-Path $dirs.outPlugin 'gta6director.dll'
  # The two libraries of Media Foundation are loaded when a video is first written or read (src\core\video_writer.cpp
  # asks whether they are there): Windows N and KN come without them, and the plugin would not load there at all. The
  # tool and the lab use nothing of them, and the linker leaves them out (tests\imports_tests.py looks at all three).
  $lateMedia = '/DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll delayimp.lib'
  # /MAP: a crash dump's plugin offsets can be named from gta6director.map.
  Add-Made 'link gta6director.dll' $dll "link /nologo /DLL $linkOpt $objList `"$coreLib`" `"$assetsRes`" `"$kinhookLib`" kernel32.lib user32.lib psapi.lib advapi32.lib d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib imm32.lib shell32.lib ole32.lib uuid.lib $lateMedia /OUT:`"$dll`" /IMPLIB:`"$($dirs.plugin)\gta6director.lib`"" ($inputs + @($coreLib, $assetsRes, $kinhookLib))
}

if ($wantTool) {
  $src = Sources 'src\tool'
  $obj = Objects $dirs.tool $src
  Add-Compile 'tool' $src $dirs.tool "$common $inc" -Pch $pchCore
  $inputs = @($obj)
  $objList = FileList 'tool-obj' $inputs
  $exe = Join-Path $dirs.outTool 'gta6d.exe'
  Add-Made 'link gta6d.exe' $exe "link /nologo$exeLinkOpt $objList `"$coreLib`" kernel32.lib user32.lib gdi32.lib ole32.lib windowscodecs.lib psapi.lib /OUT:`"$exe`"" ($inputs + @($coreLib))
}

if ($wantUi) {
  $imguiObj = Objects $dirs.imgui $imguiLabSrc
  $labSrc = Sources 'tools\ui-lab'
  $labObj = Objects $dirs.lab $labSrc
  Add-Compile 'lab' $labSrc $dirs.lab "$common $inc $iinc /I`"$gen`"" -Pch $pchCore
  $inputs = @($labObj) + @($uiObj) + @($imguiObj)
  $objList = FileList 'lab-obj' $inputs
  $exe = Join-Path $dirs.outUi 'gta6-ui-lab.exe'
  # tests\editor_pointer_tests.py skips a lab older than any file of src\ui, src\core or
  # tools\ui-lab, so the lab is linked again whenever one of them is newer than it.
  Add-Made 'link gta6-ui-lab.exe' $exe "link /nologo$exeLinkOpt $objList `"$coreLib`" `"$assetsRes`" kernel32.lib user32.lib gdi32.lib advapi32.lib ole32.lib windowscodecs.lib d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib imm32.lib shell32.lib uuid.lib /OUT:`"$exe`"" ($inputs + @($coreLib, $assetsRes)) `
    @((Join-Path $root 'src\ui'), (Join-Path $root 'src\core'), (Join-Path $root 'tools\ui-lab'))
}

# The tests: every source of tests\ in one cl command (so /MP compiles them side by side), then
# one program each. Each takes from a library of core only the parts it uses, which halves its link
# (the fifty programs give the same output linked either way).
$testExes = @()
if ($wantTests) {
  $testSrc = Sources 'tests'
  $testFlags = "$common $inc /I`"$root\tests`" /I`"$gen`""
  if ($KinHookRoot -and (Test-Path -LiteralPath (Join-Path $KinHookRoot 'include'))) {
    $testFlags += " /I`"$KinHookRoot\include`""
  }
  Add-Compile 'tests' $testSrc $dirs.tests $testFlags -Pch $pchCore
  foreach ($s in $testSrc) {
    $name = [IO.Path]::GetFileNameWithoutExtension($s)
    $o = Get-ObjectPath $dirs.tests $s
    $exe = Join-Path $dirs.outTests "$name.exe"
    Add-Made "link $name.exe" $exe "link /nologo `"$o`" `"$coreLib`" kernel32.lib user32.lib advapi32.lib /OUT:`"$exe`"" @($o, $coreLib) -Group 'link the tests'
    if ($name -like '*_tests') { $testExes += $exe }
  }
}

$setup = @(
  '@echo off',
  # vcvarsall looks for vswhere on PATH.
  "set `"PATH=%PATH%;$(Split-Path -Parent $vswhere)`"",
  "call `"$vcvars`" amd64 >nul || exit /b 1"
)

if ($DryRun) {
  if ($steps.Count -eq 0 -and $shadersDue -eq 0) { Write-Host "Up to date: nothing to compile or link ($Target, $Config)." }
  foreach ($s in $steps) { Write-Host "  $($s.what): $($s.why)" }
  return
}

$planFile = Join-Path $objRoot "plan-$Target.cmd"
Write-CommandFile $planFile (@($setup) + @($plan | ForEach-Object { "$_ || exit /b 1" }))

Write-Host "=== Building GTA6 Director ($Target, $Config) ===" -ForegroundColor Cyan
if ($steps.Count -eq 0) {
  Write-Host 'Nothing to compile or link: everything is up to date.'
} else {
  # The command file marks each step as it starts (@@step n), so that the build knows how long
  # each took and which finished: only a step that finished leaves its record behind.
  $cmds = New-Object Collections.Generic.List[string]
  $cmds.AddRange([string[]]$setup)
  for ($i = 0; $i -lt $steps.Count; $i++) {
    $cmds.Add("echo @@step $i")
    $cmds.Add("$($steps[$i].command) || exit /b 1")
  }
  $cmds.Add("echo @@step $($steps.Count)")
  $bat = Join-Path $objRoot 'build.cmd'
  Write-CommandFile $bat $cmds
  $marks = @{}
  # A command file with letters past ASCII changes the console's code page (Write-CommandFile): it is put back.
  $page = "$(& cmd.exe /d /c 'chcp 2>nul')" -replace '\D', ''
  $started = [DateTime]::UtcNow.Ticks
  & cmd.exe /c "`"$bat`"" | ForEach-Object {
    if ("$_" -match '^@@step (\d+)\s*$') { $marks[[int]$Matches[1]] = [DateTime]::UtcNow.Ticks } else { $_ }
  }
  $code = $LASTEXITCODE
  if ($page) { & cmd.exe /d /c "chcp $page >nul 2>nul" }
  if ($marks.ContainsKey(0)) { Add-Time 'vcvarsall' (($marks[0] - $started) / 1e7) }
  $groups = [ordered]@{}
  for ($i = 0; $i -lt $steps.Count; $i++) {
    if (-not ($marks.ContainsKey($i) -and $marks.ContainsKey($i + 1))) { break }
    # A compile is judged against the time the build started: a file written while it ran is
    # read again next time. A link against the time its own step started.
    $step = $steps[$i]
    if ($step.compile) { Write-UnitRecord $step.sources $step.objDir $step.key $started }
    else { Write-MadeRecord $step.out $step.key $step.inputs $marks[$i] }
    $seconds = ($marks[$i + 1] - $marks[$i]) / 1e7
    if ($steps[$i].group) {
      if (-not $groups.Contains($steps[$i].group)) { $groups[$steps[$i].group] = @(0, 0.0) }
      $groups[$steps[$i].group] = @(($groups[$steps[$i].group][0] + 1), ($groups[$steps[$i].group][1] + $seconds))
    } else {
      Add-Time $steps[$i].what $seconds
    }
  }
  foreach ($g in $groups.Keys) { Add-Time "$g ($($groups[$g][0]))" $groups[$g][1] }
  if ($code -ne 0) { throw "Build failed ($code)." }
}
# What was built, and when the build started: tests\build_plan_tests.py checks that a dry run of
# the same target then finds nothing to do, unless a source was written after that.
# Keep the actual include and library root for both dry runs, even when -KinHookRoot
# overrides local.json. A separate line preserves spaces in a checkout path.
Set-Content -Path (Join-Path $objRoot 'last-build.txt') -Value @("$Target $Config $buildStarted", "$KinHookRoot") -Encoding UTF8

function Write-Times {
  Add-Time 'in all' $wholeBuild.Elapsed.TotalSeconds
  $lines = @($times | ForEach-Object { "{0,7:N1} s  {1}" -f $_.seconds, $_.what })
  Write-Host '=== Times ===' -ForegroundColor Cyan
  $lines | ForEach-Object { Write-Host $_ }
  Set-Content -Path (Join-Path $objRoot 'times.txt') -Value @($times | ForEach-Object { "{0:F2}`t{1}" -f $_.seconds, $_.what }) -Encoding ASCII
}

if ($NoTests) { Write-Times; Write-Host 'Build finished (tests not run).' -ForegroundColor Green; return }

# The offline gate. The tests do not share files, so they run side by side ($TestJobs at a time,
# the longest of the last run first); each one's output is kept and printed whole, in the usual
# order (the C++ tests, the Python tests, the loop test), as soon as it and those before it are done.
$jobs = New-Object Collections.Generic.List[object]
$notRun = @()
# A test that takes longer than this hangs: it is stopped and named, so that the build ends.
# On a computer with few cores the longest ones take more than a quarter of an hour side by side.
$testLimitMinutes = 30
if ($wantTests) {
  $exeCopy = Get-ChildItem -Path (Join-Path $root 're') -Filter 'game_scarlett_*.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
  foreach ($exe in $testExes) {
    $line = "`"$exe`""
    if ((Split-Path -Leaf $exe) -eq 'game_build_tests.exe' -and $exeCopy) { $line += " `"$($exeCopy.FullName)`"" }
    $jobs.Add([pscustomobject]@{ name = (Split-Path -Leaf $exe); line = $line })
  }
  # Written for Python 3.12; any later 3 does as well.
  $python = $null
  if (Get-Command py -ErrorAction SilentlyContinue) {
    foreach ($v in '-3.12', '-3') {
      $said = & cmd.exe /d /c "py $v -c `"import sys; print(sys.version_info >= (3, 9))`" 2>nul"
      if ("$said".Trim() -eq 'True') { $python = "py $v"; break }
    }
  }
  if ($python) {
    foreach ($t in Get-ChildItem -Path (Join-Path $root 'tests') -Filter '*_tests.py' | Sort-Object Name) {
      $jobs.Add([pscustomobject]@{ name = $t.Name; line = "$python `"$($t.FullName)`"" })
    }
  } else {
    $notRun += 'the Python tests (no Python 3.9 or later: the py launcher finds none)'
  }
}
if ($Target -eq 'all') {
  $jobs.Add([pscustomobject]@{ name = 'launcher_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\launcher_tests.ps1')`"" })
  $jobs.Add([pscustomobject]@{ name = 'update_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\update_tests.ps1')`"" })
  $jobs.Add([pscustomobject]@{ name = 'update_cut_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\update_cut_tests.ps1')`"" })
  $jobs.Add([pscustomobject]@{ name = 'report_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\report_tests.ps1')`"" })
  $jobs.Add([pscustomobject]@{ name = 'package_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\package_tests.ps1')`"" })
  $jobs.Add([pscustomobject]@{ name = 'live_loop_tests.ps1'; line = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $root 'tests\live_loop_tests.ps1')`"" })
}

$failed = @()
# The Python tests that run labs side by side run as many at a time as the build runs tests.
$env:GTA6_TEST_JOBS = "$TestJobs"
if ($jobs.Count) {
  $outDir = Join-Path $objRoot 'test-output'
  New-Item -ItemType Directory -Force -Path $outDir | Out-Null
  $timesFile = Join-Path $objRoot 'test-times.txt'
  $last = @{}
  if (Test-Path $timesFile) { foreach ($l in Get-Content $timesFile) { $f = $l.Split("`t"); if ($f.Count -eq 2) { $last[$f[1]] = [double]$f[0] } } }
  # Longest first. A test not timed before counts as long, and the later in the list the longer (the
  # loop test, then the Python tests, then the C++ ones).
  $order = @(0..($jobs.Count - 1) | Sort-Object { if ($last.ContainsKey($jobs[$_].name)) { -$last[$jobs[$_].name] } else { -1e9 } }, { -$_ })
  $cmdExe = Join-Path $env:WINDIR 'System32\cmd.exe'
  $running = @{}
  $results = @{}
  $nextJob = 0
  $printed = 0
  $testsWatch = [Diagnostics.Stopwatch]::StartNew()
  while ($printed -lt $jobs.Count) {
    while ($running.Count -lt $TestJobs -and $nextJob -lt $order.Count) {
      $i = $order[$nextJob++]
      $out = Join-Path $outDir ($jobs[$i].name + '.txt')
      $psi = New-Object Diagnostics.ProcessStartInfo $cmdExe
      $psi.Arguments = "/d /s /c `"$($jobs[$i].line) > `"$out`" 2>&1`""
      $psi.UseShellExecute = $false
      $psi.WorkingDirectory = $root
      $psi.RedirectStandardInput = $true   # and closed at once: nothing can wait for a key
      $proc = [Diagnostics.Process]::Start($psi)
      $proc.StandardInput.Close()
      $running[$i] = [pscustomobject]@{ proc = $proc; watch = [Diagnostics.Stopwatch]::StartNew(); out = $out }
    }
    $moved = $false
    foreach ($i in @($running.Keys)) {
      $r = $running[$i]
      if ($r.proc.HasExited) {
        $r.proc.WaitForExit()
        $results[$i] = [pscustomobject]@{ code = $r.proc.ExitCode; seconds = $r.watch.Elapsed.TotalSeconds; out = $r.out }
        $r.proc.Dispose()
        $running.Remove($i)
        $moved = $true
      } elseif ($r.watch.Elapsed.TotalMinutes -gt $testLimitMinutes) {
        & (Join-Path $env:WINDIR 'System32\taskkill.exe') /t /f /pid $r.proc.Id | Out-Null
        if (-not $r.proc.WaitForExit(10000)) { throw "$($jobs[$i].name) hangs and cannot be stopped." }
        $results[$i] = [pscustomobject]@{ code = 1; seconds = $r.watch.Elapsed.TotalSeconds; out = $r.out }
        $jobs[$i].name += " (stopped after $testLimitMinutes minutes)"
        $running.Remove($i)
        $moved = $true
      }
    }
    while ($printed -lt $jobs.Count -and $results.ContainsKey($printed)) {
      $r = $results[$printed]
      if (Test-Path -LiteralPath $r.out) {
        $said = @(Get-Content -LiteralPath $r.out)
        $said
        $skips = @($said | Where-Object { $_ -cmatch '^SKIP' })
        if ($skips.Count) { $notRun += "$($jobs[$printed].name): $($skips -join '; ')" }
      }
      if ($r.code -ne 0) { $failed += $jobs[$printed].name }
      $printed++
      $moved = $true
    }
    if (-not $moved) { Start-Sleep -Milliseconds 50 }
  }
  Add-Time "tests, $TestJobs at a time" $testsWatch.Elapsed.TotalSeconds
  $slowest = @(0..($jobs.Count - 1) | Sort-Object { -$results[$_].seconds } | Select-Object -First 4)
  foreach ($i in $slowest) { Add-Time "  $($jobs[$i].name)" $results[$i].seconds }
  Set-Content -Path $timesFile -Value @(0..($jobs.Count - 1) | ForEach-Object { "{0:F2}`t{1}" -f $results[$_].seconds, $jobs[$_].name }) -Encoding ASCII
}
Write-Times
if ($failed.Count) { throw "Tests failed: $($failed -join ', ')" }
if ($notRun.Count) {
  Write-Host 'Not run:' -ForegroundColor Yellow
  $notRun | ForEach-Object { Write-Host "  $_" -ForegroundColor Yellow }
  Write-Host '=== GTA6 Director build passed, and so did every offline test that ran ===' -ForegroundColor Green
} else {
  Write-Host '=== GTA6 Director build and offline tests passed ===' -ForegroundColor Green
}

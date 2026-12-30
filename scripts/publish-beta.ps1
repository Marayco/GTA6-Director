# Packages and optionally publishes a Beta pre-release to GitHub (tag v<version>-beta<n>).
#
#   scripts/publish-beta.ps1 -Tag beta3                   build, test, and pack GTA6-Director-<ver>-beta3 zips
#   scripts/publish-beta.ps1 -Tag beta3 -Publish          also upload as a GitHub prerelease (requires gh CLI)
#   scripts/publish-beta.ps1 -Tag beta3 -Notes "notes.md" attach custom release notes
#
# Users opted into Settings > Editor > Update channel: Beta (or `GTA6 Director.cmd channel beta`)
# automatically receive the top-bar "New update available" banner and launcher [U] Update for this release.

param(
  [Parameter(Mandatory)][ValidatePattern('^beta\d+$')][string]$Tag,
  [string]$Out,
  [string]$KinHookRoot,
  [string]$Notes,
  [switch]$NoTests,
  [switch]$NoBuild,
  [switch]$Publish
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$root = $script:Gta6Root
if (-not $Out) { $Out = Join-Path $root 'build\release' }
if (-not $KinHookRoot) { $KinHookRoot = Get-Gta6Setting 'kinhookRoot' 'KINHOOK_ROOT' }

$header = [IO.File]::ReadAllText((Join-Path $root 'src\plugin\commands.h'))
if ($header -notmatch 'kPluginVersion\[\]\s*=\s*"(\d+\.\d+\.\d+)(?:-(beta\d+))?"') { throw 'no version in src\plugin\commands.h' }
$baseVersion = $Matches[1]
$embeddedTag = $Matches[2]
$fullVersion = "$baseVersion-$Tag"
$gitTag = "v$fullVersion"

if (-not $NoBuild) {
  $buildArgs = @{ Target = 'all'; Config = 'Release'; KinHookRoot = $KinHookRoot }
  if ($NoTests) { $buildArgs['NoTests'] = $true }
  & (Join-Path $PSScriptRoot 'build.ps1') @buildArgs
  if ($LASTEXITCODE -ne 0) { throw 'build/test gate failed; nothing packaged.' }
}

$packTag = if ($embeddedTag -eq $Tag) { '' } else { $Tag }
& (Join-Path $PSScriptRoot 'package.ps1') -NoBuild -Tag $packTag -Out $Out -KinHookRoot $KinHookRoot
if ($LASTEXITCODE -ne 0) { throw 'packaging failed.' }

$mainZip = Join-Path $Out "GTA6-Director-$fullVersion-win-x64.zip"
$mainSha = "$mainZip.sha256"
$pluginZip = Join-Path $Out "GTA6-Director-$fullVersion-plugin.zip"
$pluginSha = "$pluginZip.sha256"

if (-not $Publish) {
  Write-Host "Beta package ready ($gitTag) in $Out. Re-run with -Publish to upload as a GitHub pre-release." -ForegroundColor Cyan
  return
}

if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { throw 'GitHub CLI (gh) is required for -Publish.' }
$ghArgs = @('release', 'create', $gitTag, $mainZip, $mainSha, $pluginZip, $pluginSha,
            '--prerelease', '--title', "GTA6 Director $fullVersion (Beta)")
if ($Notes) { $ghArgs += @('--notes-file', $Notes) }
else { $ghArgs += @('--generate-notes') }
& gh @ghArgs
if ($LASTEXITCODE -ne 0) { throw "gh release create failed for $gitTag." }
Write-Host "Published Beta pre-release $gitTag." -ForegroundColor Green

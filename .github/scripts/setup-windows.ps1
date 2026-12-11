$ErrorActionPreference = 'Stop'

$cmakeFile = Join-Path $PSScriptRoot '../../CMakeLists.txt'
$versionMatch = Select-String -LiteralPath $cmakeFile -Pattern '^set\(SLINT_VERSION ([0-9.]+)\)$'
if (-not $versionMatch)
{
    throw 'Could not find SLINT_VERSION in CMakeLists.txt.'
}

$version = $versionMatch.Matches[0].Groups[1].Value
# The Slint build for the runner's processor, which is what CI compiles for. RUNNER_ARCH is set
# by GitHub ("X64" or "ARM64"); PROCESSOR_ARCHITECTURE would say AMD64 if PowerShell itself
# ran under emulation.
$architecture = if ($env:RUNNER_ARCH -eq 'ARM64') { 'ARM64' } else { 'AMD64' }
$assetName = "Slint-cpp-${version}-win64-MSVC-${architecture}.exe"
$releaseUrl = "https://github.com/slint-ui/slint/releases/download/v$version"
$installer = Join-Path $env:RUNNER_TEMP $assetName
$slintDir = Join-Path $env:RUNNER_TEMP 'slint'

Invoke-WebRequest -Uri "$releaseUrl/$assetName" -OutFile $installer
$install = Start-Process -FilePath $installer -ArgumentList "/S /D=$slintDir" -Wait -PassThru
if ($install.ExitCode -ne 0)
{
    throw "Slint installer exited with code $($install.ExitCode)."
}

"CMAKE_PREFIX_PATH=$slintDir" >> $env:GITHUB_ENV

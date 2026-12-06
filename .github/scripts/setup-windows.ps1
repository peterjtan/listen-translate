$ErrorActionPreference = 'Stop'

# cpr uses Meson to build libpsl for its bundled libcurl.
python -m pip install meson
if ($LASTEXITCODE -ne 0)
{
    exit $LASTEXITCODE
}

$cmakeFile = Join-Path $PSScriptRoot '../../CMakeLists.txt'
$versionMatch = Select-String -LiteralPath $cmakeFile -Pattern '^set\(SLINT_VERSION ([0-9.]+)\)$'
if (-not $versionMatch)
{
    throw 'Could not find SLINT_VERSION in CMakeLists.txt.'
}

$version = $versionMatch.Matches[0].Groups[1].Value
$assetName = "Slint-cpp-${version}-win64-MSVC-AMD64.exe"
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
'CXXFLAGS=/utf-8' >> $env:GITHUB_ENV

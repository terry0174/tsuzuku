# Makes the Windows packages of Tsuzuku from a release build
# (docs/milestones/M20-packaging-release.md): the folder "cmake --install"
# makes, with the third-party notices; the portable ZIP. Then checks what they
# hold and opens pictures with the packaged program in portable mode (drawn in
# memory, not on the screen), with nothing but Windows' own folders on PATH.
#
# Run it through: scripts\build.cmd package <release preset>
#   (dev-release here, ci-windows in CI), which builds the preset first.
# The packages are written to <build folder>\package.

param(
    [Parameter(Mandatory = $true)] [string] $BuildDir,
    [string] $OutDir = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = (Resolve-Path $BuildDir).Path
if (-not $OutDir) {
    $OutDir = Join-Path $BuildDir 'package'
}

function Invoke-Native([string] $What, [scriptblock] $Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) {
        throw "$What failed (exit code $LASTEXITCODE)"
    }
}

$infoPath = Join-Path $BuildDir 'package-info.json'
if (-not (Test-Path $infoPath)) {
    throw "$infoPath is missing: configure the build with the tools (TSUZUKU_BUILD_TOOLS)"
}
$info = Get-Content $infoPath -Raw | ConvertFrom-Json
if ($info.build_type -eq 'Debug') {
    throw "$BuildDir is a Debug build: package a release build (dev-release, ci-windows)"
}
$name = "Tsuzuku-$($info.version)-windows-x64"

if (Test-Path $OutDir) {
    Remove-Item -Recurse -Force $OutDir
}
New-Item -ItemType Directory -Force $OutDir | Out-Null
$stage = Join-Path $OutDir 'Tsuzuku'

Write-Host "== Installing into $stage"
Invoke-Native 'cmake --install' { cmake --install $BuildDir --prefix $stage }

Write-Host '== The third-party notices'
Invoke-Native 'tsuzuku-make-notices' {
    & $info.make_notices --output (Join-Path $stage 'THIRD-PARTY-NOTICES.txt') `
        --vcpkg $info.vcpkg_installed `
        --qt-sbom (Join-Path $info.qt_prefix 'sbom') --qt-version $info.qt_version `
        --licenses (Join-Path $Root 'resources\licenses') `
        --components (Join-Path $Root 'third_party\notices.json')
}

Write-Host '== Checking the folder'
$required = @(
    'tsuzuku.exe', 'LICENSE.txt', 'THIRD-PARTY-NOTICES.txt',
    'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Svg.dll', 'Qt6Network.dll',
    'platforms\qwindows.dll', 'imageformats\qgif.dll', 'imageformats\qtiff.dll',
    'translations\qt_zh_TW.qm',
    'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll',
    'archive.dll', 'avif.dll', 'dav1d.dll', 'jxl.dll', 'libwebp.dll', 'turbojpeg.dll', 'zip.dll'
)
# Not needed (cmake/Install.cmake): TLS and network information (M6-R3),
# touch input, the software OpenGL and the shader compilers; vcpkg's build
# tool; debug builds and symbols.
$forbidden = @(
    'tls', 'networkinformation', 'generic',
    'opengl32sw.dll', 'd3dcompiler_47.dll', 'dxcompiler.dll', 'dxil.dll',
    'pkgconf-8.dll', 'Qt6Cored.dll', 'portable.ini'
)
foreach ($file in $required) {
    if (-not (Test-Path (Join-Path $stage $file))) {
        throw "missing in the package: $file"
    }
}
foreach ($file in $forbidden) {
    if (Test-Path (Join-Path $stage $file)) {
        throw "should not be in the package: $file"
    }
}
$symbols = @(Get-ChildItem $stage -Recurse -Include *.pdb, *.ilk)
if ($symbols.Count -gt 0) {
    throw "debug files in the package: $($symbols[0].Name)"
}

Write-Host '== Opening pictures with the packaged program'
$smoke = Join-Path $OutDir 'smoke-test'
Copy-Item -Recurse $stage $smoke
Copy-Item (Join-Path $Root 'resources\windows\portable.ini') $smoke
$shot = Join-Path $smoke 'screenshot.png'
$start = New-Object System.Diagnostics.ProcessStartInfo
$start.FileName = Join-Path $smoke 'tsuzuku.exe'
$start.Arguments = "--screenshot `"$shot`" `"$(Join-Path $Root 'tests\images\jpeg')`""
$start.UseShellExecute = $false
$start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
foreach ($variable in 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_QPA_PLATFORM') {
    $start.EnvironmentVariables.Remove($variable)
}
$process = [System.Diagnostics.Process]::Start($start)
if (-not $process.WaitForExit(60000)) {
    $process.Kill()
    throw 'the packaged program did not end within a minute'
}
if ($process.ExitCode -ne 0 -or -not (Test-Path $shot)) {
    throw "the packaged program failed (exit code $($process.ExitCode)); its log is in $smoke\data\logs"
}
if (-not (Test-Path (Join-Path $smoke 'data'))) {
    throw 'the packaged program did not keep its data beside it (portable mode)'
}

Write-Host '== The portable package'
$portable = Join-Path $OutDir 'portable\Tsuzuku'
New-Item -ItemType Directory -Force (Split-Path -Parent $portable) | Out-Null
Copy-Item -Recurse $stage $portable
Copy-Item (Join-Path $Root 'resources\windows\portable.ini') $portable
$zip = Join-Path $OutDir "$name-portable.zip"
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $portable, $zip, [System.IO.Compression.CompressionLevel]::Optimal, $true)

$folderSize = (Get-ChildItem $stage -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ''
Write-Host ('Folder: {0} ({1:N1} MB)' -f $stage, ($folderSize / 1MB))
Write-Host ('Portable: {0} ({1:N1} MB)' -f $zip, ((Get-Item $zip).Length / 1MB))

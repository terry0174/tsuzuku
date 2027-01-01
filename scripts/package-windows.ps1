# Makes the Windows packages of Tsuzuku from a release build
# (docs/milestones/M20-packaging-release.md): the folder "cmake --install"
# makes, with the third-party notices; the portable ZIP; the installer (Inno
# Setup 7: winget install JRSoftware.InnoSetup.7). Checks what the folder holds
# and opens pictures with the packaged program in portable mode (drawn in
# memory, not on the screen), with nothing but Windows' own folders on PATH.
# The installer itself is tried in CI (scripts/test-windows-installer.ps1).
# The debug symbols, to read the crash dumps of this build, go in a ZIP of
# their own.
#
# Run it through: scripts\build.cmd package <release preset>
#   (dev-release here, ci-windows in CI), which builds the preset first.
# Each run writes to a folder of its own, <build folder>\package\<time>; or to
# -OutDir, which must not exist yet (CI).

param(
    [Parameter(Mandatory = $true)] [string] $BuildDir,
    [string] $OutDir = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = (Resolve-Path $BuildDir).Path
if ($OutDir) {
    # Absolute: Inno Setup reads a relative path from the .iss file's folder,
    # and .NET's ZIP functions from the process's folder, not PowerShell's
    # (M20 code review).
    $OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
    if (Test-Path $OutDir) {
        throw "$OutDir is there already"
    }
} else {
    # The packages of earlier runs go, as far as they can: a file of them can
    # be held open for minutes (an indexer or antivirus reading new text files,
    # seen on the development computer), which must not stop this run.
    $packages = Join-Path $BuildDir 'package'
    if (Test-Path $packages) {
        foreach ($old in Get-ChildItem $packages) {
            try {
                if ($old.PSIsContainer) {
                    [System.IO.Directory]::Delete($old.FullName, $true)
                } else {
                    [System.IO.File]::Delete($old.FullName)
                }
            } catch {
                Write-Host "(left for now: $($old.FullName))"
            }
        }
    }
    $OutDir = Join-Path $packages (Get-Date -Format 'yyyyMMdd-HHmmss')
}

# Inno Setup 7's compiler, where its installer puts it (for the current user
# or for all). Not an ISCC.exe on PATH: GitHub's Windows machines have Inno
# Setup 6 there, which has no Traditional Chinese (M20).
function Find-Iscc {
    foreach ($folder in "$env:LOCALAPPDATA\Programs", $env:ProgramFiles, ${env:ProgramFiles(x86)}) {
        if ($folder) {
            $candidate = Join-Path $folder 'Inno Setup 7\ISCC.exe'
            if (Test-Path $candidate) {
                return $candidate
            }
        }
    }
    throw 'Inno Setup 7 is missing: winget install --id JRSoftware.InnoSetup.7 --source winget --scope user'
}

function Invoke-Native([string] $What, [scriptblock] $Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) {
        throw "$What failed (exit code $LASTEXITCODE)"
    }
}

# A ZIP of what is in $Folder (and the folder itself, with -WithFolder), its
# names with '/' as the ZIP format has them: ZipFile.CreateFromDirectory()
# writes '\' under Windows PowerShell 5.1 (.NET Framework), which unzip on
# Linux keeps in the names; PowerShell 7 (CI) writes '/' (M24). Empty folders
# are kept, as CreateFromDirectory() keeps them. Checked once written.
function New-Zip([string] $Folder, [string] $Zip, [switch] $WithFolder) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $base = if ($WithFolder) { Split-Path -Parent $Folder } else { $Folder }
    $nameOf = { param($path) $path.Substring($base.Length).TrimStart('\', '/').Replace('\', '/') }
    $archive = [System.IO.Compression.ZipFile]::Open($Zip, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($item in Get-ChildItem -LiteralPath $Folder -Recurse -Force) {
            if (-not $item.PSIsContainer) {
                [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $archive, $item.FullName, (& $nameOf $item.FullName),
                    [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
            } elseif (-not (Get-ChildItem -LiteralPath $item.FullName -Force)) {
                $archive.CreateEntry((& $nameOf $item.FullName) + '/') | Out-Null
            }
        }
    } finally {
        $archive.Dispose()
    }
    $written = [System.IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        $backslash = @($written.Entries | Where-Object { $_.FullName.Contains('\') })
    } finally {
        $written.Dispose()
    }
    if ($backslash.Count -gt 0) {
        throw "$Zip has names with '\', such as $($backslash[0].FullName)"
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
    'translations\qt_zh_TW.qm', 'translations\qt_zh_CN.qm',
    'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll',
    'archive.dll', 'avif.dll', 'dav1d.dll', 'jxl.dll', 'libwebp.dll', 'turbojpeg.dll', 'zip.dll'
)
# Not needed (cmake/Install.cmake): TLS and network information (M6-R3),
# touch input, the software OpenGL and the shader compilers, the image formats
# besides GIF and TIFF (M31); vcpkg's build tool; debug builds and symbols.
$forbidden = @(
    'tls', 'networkinformation', 'generic',
    'imageformats\qicns.dll', 'imageformats\qico.dll', 'imageformats\qjpeg.dll',
    'imageformats\qsvg.dll', 'imageformats\qtga.dll', 'imageformats\qwbmp.dll',
    'imageformats\qwebp.dll',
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
# The exploit mitigations of the release, on every program and library:
# ASLR, DEP, Control Flow Guard and CET compatibility (cmake/ReleaseBuild.cmake,
# vcpkg-triplets/).
& (Join-Path $PSScriptRoot 'check-mitigations.ps1') -Folder $stage
# The program's PDB with line numbers for the crash dumps, which /Zi puts in
# (cmake/ReleaseBuild.cmake keeps it): the paths of its source files are in
# it then, not only those of the object files. Read in parts: it is hundreds
# of megabytes.
$sourcePath = '\src\main.cpp'
$found = $false
$stream = [System.IO.File]::OpenRead($info.program_pdb)
try {
    $part = New-Object byte[] (16MB)
    $tail = ''
    while (-not $found -and ($read = $stream.Read($part, 0, $part.Length)) -gt 0) {
        $text = $tail + [System.Text.Encoding]::ASCII.GetString($part, 0, $read)
        $found = $text.IndexOf($sourcePath, [StringComparison]::OrdinalIgnoreCase) -ge 0
        $tail = $text.Substring([Math]::Max(0, $text.Length - $sourcePath.Length))
    }
} finally {
    $stream.Dispose()
}
if (-not $found) {
    throw "the program's PDB has no line numbers (compiled without /Zi?): $($info.program_pdb)"
}
# Each folder of plugins is cleared before an upgrade (installer.iss,
# [InstallDelete]): Qt loads what an earlier version left in them (M31.5).
$script = Get-Content (Join-Path $Root 'resources\windows\installer.iss') -Raw
foreach ($folder in Get-ChildItem $stage -Directory) {
    if ($folder.Name -eq 'translations') {
        continue
    }
    $line = "Type: filesandordirs; Name: `"{app}\$($folder.Name)`""
    if (-not $script.Contains($line)) {
        throw "the installer does not clear $($folder.Name) before an upgrade: add $line to [InstallDelete]"
    }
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
New-Zip $portable $zip -WithFolder

Write-Host '== The debug symbols'
# The PDBs of the program and of vcpkg's DLLs (not of its build tool), for
# the crash dumps of this build (docs/BUILD.md, 分析當機的傾印檔). Qt's are
# Qt's own (its installer's debug information files).
$symbols = Join-Path $OutDir 'symbols'
New-Item -ItemType Directory -Force $symbols | Out-Null
Copy-Item $info.program_pdb $symbols
Get-ChildItem (Join-Path $info.vcpkg_installed 'bin') -Filter *.pdb |
    Where-Object { $_.Name -notlike 'pkgconf*' } | Copy-Item -Destination $symbols
$symbolsZip = Join-Path $OutDir "$name-symbols.zip"
New-Zip $symbols $symbolsZip

Write-Host '== The installer'
$iscc = Find-Iscc
Invoke-Native 'ISCC' {
    & $iscc /Q "/DVersion=$($info.version)" "/DSourceDir=$stage" "/DOutputDir=$OutDir" `
        (Join-Path $Root 'resources\windows\installer.iss')
}
$setup = Join-Path $OutDir "$name-setup.exe"
if (-not (Test-Path $setup)) {
    throw "the installer was not made: $setup"
}

$folderSize = (Get-ChildItem $stage -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ''
Write-Host ('Folder: {0} ({1:N1} MB)' -f $stage, ($folderSize / 1MB))
Write-Host ('Portable: {0} ({1:N1} MB)' -f $zip, ((Get-Item $zip).Length / 1MB))
Write-Host ('Installer: {0} ({1:N1} MB)' -f $setup, ((Get-Item $setup).Length / 1MB))
Write-Host ('Symbols: {0} ({1:N1} MB)' -f $symbolsZip, ((Get-Item $symbolsZip).Length / 1MB))

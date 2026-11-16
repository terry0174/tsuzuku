<#
.SYNOPSIS
Creates the test folders for the M3 acceptance (docs/milestones/M3-file-browsing.md).

.DESCRIPTION
Creates, under -Path (default: %TEMP%\tsuzuku-test):
  natural-sort  numbers in names: 1, 2, 10; 第1話, 第2話, 第10話; full-width 第１巻
  sort-test     A.jpg, B.jpg, C.jpg with different dates and sizes
  unicode       Japanese, Chinese, Korean and emoji names
  images        001.jpg to 003.jpg
  archives      sample.zip and sample.cbz
  empty         an empty folder
  no-access     a folder the current user may not list
  10000-files   10,000 files, for the speed check
The files are placeholders, not real images: M3 does not decode images.
Running it again replaces the folders. -Remove deletes everything it created.
The script only deletes a folder that has its marker file, so a mistyped
-Path cannot delete anything else.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove
#>
param(
    [string]$Path = (Join-Path $env:TEMP 'tsuzuku-test'),
    [switch]$Remove
)

$ErrorActionPreference = 'Stop'
$marker = '.tsuzuku-test'
$user = [System.Security.Principal.WindowsIdentity]::GetCurrent().Name

function Remove-TestFolders {
    if (-not (Test-Path -LiteralPath $Path)) {
        return
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Path $marker))) {
        throw "$Path was not created by this script (no $marker file); not deleting it."
    }
    $noAccess = Join-Path $Path 'no-access'
    if (Test-Path -LiteralPath $noAccess) {
        # Give the listing permission back, or the folder cannot be deleted.
        icacls $noAccess /remove:d $user | Out-Null
    }
    Remove-Item -LiteralPath $Path -Recurse -Force
}

# A file of $Size bytes, optionally last modified on $Date.
function New-TestFile([string]$File, [int]$Size = 0, [Nullable[datetime]]$Date = $null) {
    [System.IO.File]::WriteAllBytes($File, (New-Object byte[] $Size))
    if ($Date) {
        (Get-Item -LiteralPath $File).LastWriteTime = $Date
    }
}

function New-Folder([string]$Name) {
    $folder = Join-Path $Path $Name
    New-Item -ItemType Directory -Path $folder | Out-Null
    return $folder
}

Remove-TestFolders
if ($Remove) {
    Write-Host "Removed $Path"
    return
}

New-Item -ItemType Directory -Path $Path | Out-Null
New-TestFile (Join-Path $Path $marker)

$folder = New-Folder 'natural-sort'
foreach ($name in '1.jpg', '2.jpg', '10.jpg') {
    New-TestFile (Join-Path $folder $name)
}
foreach ($name in '第1話', '第2話', '第10話', '第１巻', '第２巻', '第１０巻', 'Vol 2', 'Vol 10') {
    New-Item -ItemType Directory -Path (Join-Path $folder $name) | Out-Null
}

# By name: A, B, C. By date: A, C, B. By size: B, C, A.
$folder = New-Folder 'sort-test'
New-TestFile (Join-Path $folder 'A.jpg') 3072 (Get-Date '2020-01-01 12:00')
New-TestFile (Join-Path $folder 'B.jpg') 1024 (Get-Date '2022-01-01 12:00')
New-TestFile (Join-Path $folder 'C.jpg') 2048 (Get-Date '2021-01-01 12:00')

$folder = New-Folder 'unicode'
foreach ($name in '日本語のファイル名.jpg', '中文檔名.png', '한국어.gif', '😀 emoji.webp',
                  'Ünïcödé.bmp', '[作者] とても長いタイトルの漫画 第01巻 (完全版) 特装版.jpg') {
    New-TestFile (Join-Path $folder $name)
}

$folder = New-Folder 'images'
foreach ($name in '001.jpg', '002.jpg', '003.jpg') {
    New-TestFile (Join-Path $folder $name)
}

$folder = New-Folder 'archives'
$page = Join-Path $folder '001.jpg'
New-TestFile $page 16
Compress-Archive -LiteralPath $page -DestinationPath (Join-Path $folder 'sample.zip')
Copy-Item -LiteralPath (Join-Path $folder 'sample.zip') -Destination (Join-Path $folder 'sample.cbz')
Remove-Item -LiteralPath $page

New-Folder 'empty' | Out-Null

$folder = New-Folder 'no-access'
New-TestFile (Join-Path $folder '001.jpg')
# Deny listing the folder (RD: read data / list directory) to the current user.
icacls $folder /deny "${user}:(RD)" | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "icacls could not deny access to $folder"
}

$folder = New-Folder '10000-files'
for ($i = 1; $i -le 10000; $i++) {
    New-TestFile (Join-Path $folder ('{0:D5}.jpg' -f $i))
}

Write-Host "Created the test folders in $Path"
Write-Host "Open them with: build\dev\tsuzuku.exe `"$Path`""
Write-Host "Delete them with: powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove"

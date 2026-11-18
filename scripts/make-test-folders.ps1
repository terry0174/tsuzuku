<#
.SYNOPSIS
Creates the test folders for the acceptance of M3 (docs/milestones/M3-file-browsing.md),
M5 (docs/milestones/M5-thumbnails.md) and M7 (docs/milestones/M7-preview-mode.md).

.DESCRIPTION
Creates, under -Path (default: %TEMP%\tsuzuku-test):
  natural-sort  numbers in names: 1, 2, 10; 第1話, 第2話, 第10話; full-width 第１巻
  sort-test     A.jpg, B.jpg, C.jpg with different dates and sizes
  unicode       Japanese, Chinese, Korean and emoji names
  images        001.jpg to 003.jpg
  archives      sample.zip and sample.cbz
  empty         an empty folder
  no-access     a folder the current user may not list (NTFS only)
  10000-files   10,000 files, for the speed of listing
  1000-images   1,000 pages of 1600 x 2400 pixels (JPEG, with page numbers and
                screentones, so that decoding them takes about as long as
                decoding scanned pages), for the speed of the thumbnails
  10000-images  10,000 hard links to those pages (NTFS only), for scrolling
  covers        folder covers: each folder's name says what it should show
  volumes       第01卷 (10 pages), 第02卷 (8) and 第03卷 (6), the pages labelled
                volume-page (2-05); between the first two, a folder without
                images and an archive, which turning pages passes over
  sizes         tall.jpg, wide.jpg, small.jpg, huge.jpg (6000 x 9000) and
                broken.jpg, for the display modes, zooming and the error
                placeholder: squares of 400 pixels with their position
  delete        001.jpg to 003.jpg, to delete and put back in the preview mode
The files of the M3 folders are placeholders, not real images: their
thumbnails fail, as empty files. -PagesOnly creates 1000-images only, for
timing on another drive (for example a hard disk).
Running it again replaces the folders. -Remove deletes everything it created.
The script only deletes a folder that has its marker file, so a mistyped
-Path cannot delete anything else.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Path E:\tsuzuku-test -PagesOnly
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove
#>
param(
    [string]$Path = (Join-Path $env:TEMP 'tsuzuku-test'),
    [switch]$PagesOnly,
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

# Pages drawn with System.Drawing, part of Windows PowerShell.
Add-Type -AssemblyName System.Drawing
$jpegCodec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() |
    Where-Object { $_.MimeType -eq 'image/jpeg' }
$jpegQuality = New-Object System.Drawing.Imaging.EncoderParameters 1
$jpegQuality.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter(
    [System.Drawing.Imaging.Encoder]::Quality, [long]90)

# A screentone: a grid of grey dots with some noise, used to fill panels.
function New-Screentone {
    $random = New-Object System.Random 1
    $tile = New-Object System.Drawing.Bitmap 48, 48
    for ($y = 0; $y -lt 48; $y++) {
        for ($x = 0; $x -lt 48; $x++) {
            $dx = ($x % 6) - 2.5
            $dy = ($y % 6) - 2.5
            $value = if ($dx * $dx + $dy * $dy -lt 5) { 60 } else { 240 }
            $value = [math]::Max(0, [math]::Min(255, $value + $random.Next(-30, 31)))
            $tile.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($value, $value, $value))
        }
    }
    return New-Object System.Drawing.TextureBrush $tile
}

# A 1600 x 2400 page: its label (by default its number) in the top panel,
# screentones, speed lines and strokes in the others, arranged differently on
# odd and even pages.
function New-Page([string]$File, [int]$Number, [string]$Label = '') {
    if (-not $Label) {
        $Label = '{0:D3}' -f $Number
    }
    $random = New-Object System.Random $Number
    $bitmap = New-Object System.Drawing.Bitmap 1600, 2400
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $graphics.Clear([System.Drawing.Color]::White)
        $split = if ($Number % 2) { 620 } else { 980 }
        $panels = @(
            (New-Object System.Drawing.Rectangle 80, 80, 1440, 700),
            (New-Object System.Drawing.Rectangle 80, 840, ($split - 110), 760),
            (New-Object System.Drawing.Rectangle ($split + 30), 840, (1490 - $split), 760),
            (New-Object System.Drawing.Rectangle 80, 1660, 1440, 660)
        )
        $graphics.FillRectangle($screentone, $panels[1])
        $graphics.FillRectangle($screentone, $panels[3])
        $line = New-Object System.Drawing.Pen ([System.Drawing.Color]::Black), 3
        $speed = $panels[2]
        $cx = $speed.X + $speed.Width / 2
        $cy = $speed.Y + $speed.Height / 2
        $graphics.SetClip($speed)
        for ($i = 0; $i -lt 48; $i++) {
            $angle = $i * [math]::PI / 24 + $random.NextDouble() * 0.05
            $graphics.DrawLine($line, [float]($cx + 120 * [math]::Cos($angle)),
                [float]($cy + 120 * [math]::Sin($angle)), [float]($cx + 900 * [math]::Cos($angle)),
                [float]($cy + 900 * [math]::Sin($angle)))
        }
        $graphics.SetClip($panels[3])
        for ($i = 0; $i -lt 30; $i++) {
            $graphics.DrawLine($line, $random.Next(80, 1520), $random.Next(1660, 2320),
                $random.Next(80, 1520), $random.Next(1660, 2320))
        }
        $graphics.ResetClip()
        $font = New-Object System.Drawing.Font 'Arial', 260, ([System.Drawing.FontStyle]::Bold),
            ([System.Drawing.GraphicsUnit]::Pixel)
        $format = New-Object System.Drawing.StringFormat
        $format.Alignment = [System.Drawing.StringAlignment]::Center
        $format.LineAlignment = [System.Drawing.StringAlignment]::Center
        $graphics.DrawString($Label, $font, [System.Drawing.Brushes]::Black,
            [System.Drawing.RectangleF]($panels[0]), $format)
        $border = New-Object System.Drawing.Pen ([System.Drawing.Color]::Black), 10
        foreach ($panel in $panels) {
            $graphics.DrawRectangle($border, $panel)
        }
        $bitmap.Save($File, $jpegCodec, $jpegQuality)
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

# An image of $Width x $Height: squares of 400 pixels, each with its position,
# the name and size in the middle and the corners named, so that what part of
# it is shown can be seen.
function New-Pattern([string]$File, [int]$Width, [int]$Height, [string]$Name) {
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height,
        ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.Clear([System.Drawing.Color]::White)
        $shade = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(214, 228, 245))
        $small = New-Object System.Drawing.Font 'Arial', 40, ([System.Drawing.FontStyle]::Regular),
            ([System.Drawing.GraphicsUnit]::Pixel)
        $cell = 400
        for ($y = 0; $y -lt $Height; $y += $cell) {
            for ($x = 0; $x -lt $Width; $x += $cell) {
                if ((($x / $cell) + ($y / $cell)) % 2) {
                    $graphics.FillRectangle($shade, $x, $y, $cell, $cell)
                }
                $graphics.DrawString("$x, $y", $small, [System.Drawing.Brushes]::Black, ($x + 20), ($y + 20))
            }
        }
        $format = New-Object System.Drawing.StringFormat
        $format.Alignment = [System.Drawing.StringAlignment]::Center
        $format.LineAlignment = [System.Drawing.StringAlignment]::Center
        $size = [math]::Max(24, [math]::Min(240, [math]::Min($Width, $Height) / 6))
        $big = New-Object System.Drawing.Font 'Arial', $size, ([System.Drawing.FontStyle]::Bold),
            ([System.Drawing.GraphicsUnit]::Pixel)
        $whole = New-Object System.Drawing.RectangleF 0, 0, $Width, $Height
        $graphics.DrawString("$Name`n$Width x $Height", $big, [System.Drawing.Brushes]::Black, $whole, $format)
        $corner = New-Object System.Drawing.Font 'Arial', ($size / 2), ([System.Drawing.FontStyle]::Bold),
            ([System.Drawing.GraphicsUnit]::Pixel)
        # The corners of a large image only: a small one is all in view.
        $red = [System.Drawing.Brushes]::DarkRed
        $corners = @(@('top left', 'Near', 'Near'), @('top right', 'Far', 'Near'),
                     @('bottom left', 'Near', 'Far'), @('bottom right', 'Far', 'Far'))
        if ([math]::Min($Width, $Height) -lt 800) {
            $corners = @()
        }
        foreach ($place in $corners) {
            $at = New-Object System.Drawing.StringFormat
            $at.Alignment = [System.Drawing.StringAlignment]::($place[1])
            $at.LineAlignment = [System.Drawing.StringAlignment]::($place[2])
            $inside = New-Object System.Drawing.RectangleF 10, 70, ($Width - 20), ($Height - 80)
            $graphics.DrawString($place[0], $corner, $red, $inside, $at)
        }
        $bitmap.Save($File, $jpegCodec, $jpegQuality)
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

# 1000-images: the pages, 0001.jpg to 1000.jpg.
function New-Pages {
    $folder = New-Folder '1000-images'
    for ($i = 1; $i -le 1000; $i++) {
        New-Page (Join-Path $folder ('{0:D4}.jpg' -f $i)) $i
        if ($i % 100 -eq 0) {
            Write-Host "  $i / 1000 pages"
        }
    }
    return $folder
}

Remove-TestFolders
if ($Remove) {
    Write-Host "Removed $Path"
    return
}

New-Item -ItemType Directory -Path $Path | Out-Null
New-TestFile (Join-Path $Path $marker)
$screentone = New-Screentone
if ($PagesOnly) {
    New-Pages | Out-Null
    Write-Host "Created the pages in $(Join-Path $Path '1000-images')"
    Write-Host "Delete them with: powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Path `"$Path`" -Remove"
    return
}
# Access control and hard links need NTFS (not FAT or exFAT).
$ntfs = (New-Object System.IO.DriveInfo ([System.IO.Path]::GetPathRoot((Resolve-Path $Path).Path))).DriveFormat -eq 'NTFS'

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

if ($ntfs) {
    $folder = New-Folder 'no-access'
    New-TestFile (Join-Path $folder '001.jpg')
    # Deny listing the folder (RD: read data / list directory) to the current user.
    icacls $folder /deny "${user}:(RD)" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "icacls could not deny access to $folder"
    }
} else {
    Write-Host 'Skipped no-access: the drive is not NTFS'
}

$folder = New-Folder '10000-files'
for ($i = 1; $i -le 10000; $i++) {
    New-TestFile (Join-Path $folder ('{0:D5}.jpg' -f $i))
}

Write-Host 'Drawing 1000-images (a few minutes)'
$pages = New-Pages

if ($ntfs) {
    # Hard links: 10,000 names for the 1,000 pages, without taking more space.
    Add-Type -Namespace TsuzukuTest -Name Native -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode, SetLastError = true)]
public static extern bool CreateHardLink(string newFile, string existingFile, System.IntPtr securityAttributes);
'@
    $folder = New-Folder '10000-images'
    for ($i = 1; $i -le 10000; $i++) {
        $page = Join-Path $pages ('{0:D4}.jpg' -f ((($i - 1) % 1000) + 1))
        $link = Join-Path $folder ('{0:D5}.jpg' -f $i)
        if (-not [TsuzukuTest.Native]::CreateHardLink($link, $page, [System.IntPtr]::Zero)) {
            throw "Cannot create the hard link $link"
        }
    }
} else {
    Write-Host 'Skipped 10000-images: the drive is not NTFS'
}

# covers: the folder names say what each should show.
$covers = New-Folder 'covers'
function Copy-Page([int]$Number, [string]$To) {
    $target = Join-Path $covers $To
    New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath (Join-Path $pages ('{0:D4}.jpg' -f $Number)) -Destination $target
}
Copy-Page 1 '1 封面是 001（這一層的第一張）\001.jpg'
Copy-Page 2 '1 封面是 001（這一層的第一張）\002.jpg'
Copy-Page 3 '2 封面是 003（下一層）\第1話\001.jpg'
Copy-Page 4 '3 封面是 004（下兩層）\第1卷\第1話\001.jpg'
Copy-Page 5 '4 沒有封面（圖片在下三層）\a\b\c\001.jpg'
New-Item -ItemType Directory -Path (Join-Path $covers '5 沒有封面（空的）') | Out-Null
$folder = Join-Path $covers '6 沒有封面（只有文字檔）'
New-Item -ItemType Directory -Path $folder | Out-Null
New-TestFile (Join-Path $folder '說明.txt') 10
Copy-Page 7 '7 沒有封面（第一張損毀，提示說明原因）\001.jpg'
# A JPEG header, then noise.
[System.IO.File]::WriteAllBytes((Join-Path $covers '7 沒有封面（第一張損毀，提示說明原因）\000.jpg'),
    [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0) + @(0x33) * 200))
$folder = Join-Path $covers '8 沒有封面（只有壓縮檔，M9 起才有）'
New-Item -ItemType Directory -Path $folder | Out-Null
Copy-Item -LiteralPath (Join-Path $Path 'archives\sample.zip') -Destination (Join-Path $folder '第1卷.zip')
Copy-Page 10 '9 封面是 002（自然排序：2 在 10 之前）\10.jpg'
Copy-Page 2 '9 封面是 002（自然排序：2 在 10 之前）\2.jpg'
Copy-Item -LiteralPath (Join-Path $Path 'archives\sample.zip') -Destination (Join-Path $covers '第05卷.zip')

# volumes: three volumes; between the first two (the names sort there, being
# 第01卷 and more), a folder without images and an archive, which turning the
# pages passes over (M7).
Write-Host 'Drawing volumes and sizes'
$volumes = New-Folder 'volumes'
foreach ($volume in @(@(1, 10), @(2, 8), @(3, 6))) {
    $folder = Join-Path $volumes ('第{0:D2}卷' -f $volume[0])
    New-Item -ItemType Directory -Path $folder | Out-Null
    for ($page = 1; $page -le $volume[1]; $page++) {
        New-Page (Join-Path $folder ('{0:D3}.jpg' -f $page)) (100 * $volume[0] + $page) `
            ('{0}-{1:D2}' -f $volume[0], $page)
    }
}
$folder = Join-Path $volumes '第01卷 番外篇（沒有圖片）'
New-Item -ItemType Directory -Path $folder | Out-Null
New-TestFile (Join-Path $folder '說明.txt') 10
Copy-Item -LiteralPath (Join-Path $Path 'archives\sample.zip') -Destination (Join-Path $volumes '第01卷 特典.zip')

# sizes: the display modes, zooming a large image, and the error placeholder
# (M7). broken.jpg is first by name: the pages after it still turn.
$folder = New-Folder 'sizes'
New-Pattern (Join-Path $folder 'tall.jpg') 1600 9600 'tall'
New-Pattern (Join-Path $folder 'wide.jpg') 6400 1600 'wide'
New-Pattern (Join-Path $folder 'small.jpg') 240 320 'small'
New-Pattern (Join-Path $folder 'huge.jpg') 6000 9000 'huge'
[System.IO.File]::WriteAllBytes((Join-Path $folder 'broken.jpg'),
    [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0) + @(0x33) * 200))

# delete: three pages to delete and put back in the preview mode (M7).
$folder = New-Folder 'delete'
for ($i = 1; $i -le 3; $i++) {
    Copy-Item -LiteralPath (Join-Path $pages ('{0:D4}.jpg' -f $i)) `
        -Destination (Join-Path $folder ('{0:D3}.jpg' -f $i))
}

Write-Host "Created the test folders in $Path"
Write-Host "Open them with: build\dev\tsuzuku.exe `"$Path`""
Write-Host "Delete them with: powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove"

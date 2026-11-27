<#
.SYNOPSIS
Creates the test folders for the acceptance of M3 (docs/milestones/M3-file-browsing.md),
M5 (docs/milestones/M5-thumbnails.md), M7 (docs/milestones/M7-preview-mode.md), M9
(docs/milestones/M9-zip-cbz.md), M10 (docs/milestones/M10-progress-diagnostics.md),
M11 (docs/milestones/M11-interpolation.md), M12 (docs/milestones/M12-animation.md),
M13 (docs/milestones/M13-double-page.md), M14 (docs/milestones/M14-reading-mode.md),
M17 (docs/milestones/M17-rar-7z.md) and M18.5 (docs/milestones/M18.5-memory.md).

.DESCRIPTION
Creates, under -Path (default: %TEMP%\tsuzuku-test):
  natural-sort  numbers in names: 1, 2, 10; 第1話, 第2話, 第10話; full-width 第１巻
  sort-test     A.jpg, B.jpg, C.jpg with different dates and sizes
  unicode       Japanese, Chinese, Korean and emoji names
  images        001.jpg to 003.jpg
  archives      ZIP archives named for what they test: names in Shift-JIS,
                Big5, GBK, EUC-KR and UTF-8, folders inside, an outer folder,
                a .cbz;
                damaged, a RAR renamed .zip, an unsupported compression
                method, encrypted pages, a wrong checksum, names that cannot
                be decoded
  empty         an empty folder
  no-access     a folder the current user may not list (NTFS only)
  10000-files   10,000 files, for the speed of listing
  1000-images   1,000 pages of 1600 x 2400 pixels (JPEG, with page numbers and
                screentones, so that decoding them takes about as long as
                decoding scanned pages), for the speed of the thumbnails
  10000-images  10,000 hard links to those pages (NTFS only), for scrolling
  covers        folder covers: each folder's name says what it should show
  volumes       第01卷 (10 pages), 第02卷 (8) and 第03卷 (6), the pages labelled
                volume-page (2-05); between the first two, a folder and an
                archive without images, where the folder keys and turning
                pages stop (M9.5)
  sizes         tall.jpg, wide.jpg, small.jpg, huge.jpg (6000 x 9000) and
                broken.jpg, for the display modes, zooming and the error
                placeholder: squares of 400 pixels with their position
  interpolation test charts for the interpolations (M11): lines one pixel
                wide, rings that narrow outwards, a checkerboard of single
                pixels, text, screentones and a gradient, in chart.png
                (1600 x 2400, shrunk to fit), small.png (400 x 600, enlarged)
                and large.jpg (4800 x 7200, shrunk a lot); transparent.png
                (800 x 1200), shapes and text on transparency
  animation     animations (M12), written by the test image tool of the
                build (build first): 01 counter.gif (480 x 480, 30 numbered
                frames of 0.1 s), 02 still.jpg, 03 counter.webp, 04 delays.gif
                (frames of 0, 10, 20, 500 and 2000 ms), 05 disposal.gif,
                06 blend.webp, 07 once.gif (played once by the file),
                08 counter.jxl, 09 sequence.avif (of the test images),
                10 large.webp (1920 x 1080, 300 frames of 33 ms) and
                11 truncated.gif
  double-page   21 pages for the double page (M13), written by the test image
                tool: 001.jpg the cover, 006.jpg a spread, 009.jpg narrower,
                013.jpg an advertisement put in, 017.jpg stored turned with
                its EXIF orientation, 018.gif and 019.webp animations. The
                pages that face each other share a circle across the middle,
                whole only when they are paired so: from 013 on, only once a
                blank page goes before it (Shift+D)
  double-page.zip  the same pages in an archive
  delete        001.jpg to 003.jpg, to delete and put back in the preview mode
  archive-volumes  第01卷.zip (6 pages), 第02卷 (a folder, 5) and 第03卷.zip (4),
                labelled volume-page; between the first two, an archive
                without images and a damaged one, where the folder keys and
                turning pages stop (M9.5)
  archive-pages.zip  the 1,000 pages of 1000-images, deflated, for the speed
                of turning pages in an archive
  100-archives  100 archives of 5 pages from 1000-images, for the speed of
                the archives' covers
  archives-m17  RAR, 7z and TAR (M17): RAR4.cbr, RAR5.cbr and 其實是 RAR.cbz
                (stored, written here); RAR4 Shift-JIS.rar, names without RAR's
                Unicode names (表紙, ソ\能: their second bytes are 0x5C); pages
                marked encrypted, a damaged header, a RAR cut in half;
                libarchive's test RAR files (solid RAR 5, encrypted names) and
                a RAR 4 solid one; 7z made by 7-Zip (solid, not solid,
                encrypted, damaged, animations) and TAR made by Windows'
                tar.exe (plain, gzip)
  archive-pages.7z  the 1,000 pages of 1000-images in a solid 7z (7-Zip's
                default), for the speed of a solid archive (M17). The 7z
                archives are made only when 7-Zip is installed
  history       books to read for the reading history (M10): 作品A (第01卷,
                第02卷 of 20 pages, 第03卷.zip, 第04卷.zip with an outer folder),
                作品B (another 第01卷), 作品C (8 volumes of 3 pages: more than
                10 books); the pages labelled book-page (A2-05)
  errors        300 pages, with broken files after the first screen (M10):
                corrupt 150.jpg and 299.jpg, 250.png that is not an image,
                220.jpg cut in half (shown in part, with a warning), a damaged
                archive and a folder that cannot be listed (NTFS only)
  webtoon       the reading mode (M14): 第01話, 12 strips of 800 x 4000 whose
                bands and slanting lines go on across the seams (the pages
                join without a line between them), the 7th not an image;
                第02話, pages of other widths (a narrower one enlarged, a wider
                one shrunk) and a strip of 800 x 20000; 第03話, two strips,
                the last folder
  memory        only with -Memory: the extreme cases of the memory
                measurements (M18.5, tsuzuku-memory-check). large-png, 12 PNG
                pages of 6000 x 9000, and webtoon, a strip of 800 x 80000
                (written by the test image tool of the build); 7z-default, 8
                solid 7z of 10 pages of 1000-images (7-Zip's default), and
                7z-256m, the same whose headers declare a dictionary of
                256 MiB, the most Tsuzuku reads (made only when 7-Zip is
                installed)
The files of the M3 folders are placeholders, not real images: their
thumbnails fail, as empty files. The archives take about 1.1 GB besides the
1.2 GB of 1000-images (0.8 GB without 7-Zip); memory about 80 MB more.
-PagesOnly creates 1000-images only, for timing on another drive (for example
a hard disk).
Running it again replaces the folders. -Remove deletes everything it created.
The script only deletes a folder that has its marker file, so a mistyped
-Path cannot delete anything else.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Path E:\tsuzuku-test -PagesOnly
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Memory
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove
#>
param(
    [string]$Path = (Join-Path $env:TEMP 'tsuzuku-test'),
    [switch]$PagesOnly,
    [switch]$Memory,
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
    foreach ($denied in (Join-Path $Path 'no-access'), (Join-Path $Path 'errors\私人（無法列出）')) {
        if (Test-Path -LiteralPath $denied) {
            # Give the listing permission back, or the folder cannot be deleted.
            icacls $denied /remove:d $user | Out-Null
        }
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

# A strip of a webtoon (M14), $Width x $Height, from $Top of its story (in
# pixels): its bands of colour and its slanting lines are where they are in
# the whole story, so that they go on from the strip before it across the
# seam. Its label and size at its top. PNG: no artefacts of JPEG at the seams.
function New-Strip([string]$File, [int]$Width, [int]$Height, [int]$Top, [string]$Label) {
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height,
        ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $palette = @(
            [System.Drawing.Color]::FromArgb(246, 205, 205), [System.Drawing.Color]::FromArgb(246, 222, 196),
            [System.Drawing.Color]::FromArgb(244, 238, 192), [System.Drawing.Color]::FromArgb(210, 240, 200),
            [System.Drawing.Color]::FromArgb(196, 236, 232), [System.Drawing.Color]::FromArgb(200, 220, 246),
            [System.Drawing.Color]::FromArgb(222, 208, 246), [System.Drawing.Color]::FromArgb(242, 204, 232))
        $band = 50
        for ($y = -(($Top) % $band); $y -lt $Height; $y += $band) {
            $index = [math]::Floor(($Top + $y) / $band) % $palette.Count
            $brush = New-Object System.Drawing.SolidBrush $palette[$index]
            $graphics.FillRectangle($brush, 0, $y, $Width, $band)
            $brush.Dispose()
        }
        # A line at x = y + Top + k * 160 of the story: the same lines across
        # each seam. Drawn on past the edges, whose flat ends would cut a
        # corner off at the seam.
        $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(40, 40, 60)), 6
        $period = 160
        for ($x = ($Top % $period) - $Height - $period; $x -lt $Width; $x += $period) {
            $graphics.DrawLine($pen, ($x - 20), -20, ($x + $Height + 20), ($Height + 20))
        }
        $pen.Dispose()
        $font = New-Object System.Drawing.Font 'Arial', 120, ([System.Drawing.FontStyle]::Bold),
            ([System.Drawing.GraphicsUnit]::Pixel)
        $small = New-Object System.Drawing.Font 'Arial', 40, ([System.Drawing.FontStyle]::Regular),
            ([System.Drawing.GraphicsUnit]::Pixel)
        $format = New-Object System.Drawing.StringFormat
        $format.Alignment = [System.Drawing.StringAlignment]::Center
        $white = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(235, 255, 255, 255))
        $graphics.FillRectangle($white, ($Width / 2 - 220), 40, 440, 220)
        $white.Dispose()
        $graphics.DrawString($Label, $font, [System.Drawing.Brushes]::Black,
            (New-Object System.Drawing.RectangleF 0, 50, $Width, 140), $format)
        $graphics.DrawString("$Width x $Height", $small, [System.Drawing.Brushes]::Black,
            (New-Object System.Drawing.RectangleF 0, 195, $Width, 60), $format)
        $bitmap.Save($File, [System.Drawing.Imaging.ImageFormat]::Png)
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

# A test chart for the interpolations (M11) of $Width x $Height, drawn in
# proportion to its size but with details of single pixels: lines one pixel
# wide and one pixel apart, rings that narrow outwards (moire where they are
# shrunk badly), a checkerboard of single pixels, text of several sizes,
# screentones, slanting lines and a gradient. Saved as PNG, without the
# artefacts of JPEG, unless the file is a .jpg.
function New-Chart([string]$File, [int]$Width, [int]$Height) {
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height,
        ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.Clear([System.Drawing.Color]::White)
        $unit = $Width / 16  # 100 pixels on a chart 1600 wide
        $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::Black), 1
        # Horizontal lines one pixel wide, in groups one, two and three pixels
        # apart; vertical ones beside them.
        $y = [int]($unit / 2)
        foreach ($gap in 2, 3, 4) {
            for ($i = 0; $i -lt [int]($unit / 4); $i++) {
                $graphics.DrawLine($pen, [int]($unit / 2), $y, [int]($unit * 7.5), $y)
                $y += $gap
            }
            $y += [int]($unit / 4)
        }
        $x = [int]($unit * 8.5)
        foreach ($gap in 2, 3, 4) {
            for ($i = 0; $i -lt [int]($unit / 4); $i++) {
                $graphics.DrawLine($pen, $x, [int]($unit / 2), $x, [int]($unit * 4))
                $x += $gap
            }
            $x += [int]($unit / 4)
        }
        # Rings: the n-th at the square root of n, narrowing outwards.
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $centre = New-Object System.Drawing.PointF ([float]($unit * 4)), ([float]($unit * 8.5))
        $outer = $unit * 3.5
        $rings = [int]([math]::Pow($outer / ($unit / 10), 2) / 4)
        for ($n = 1; $n -le $rings; $n++) {
            $radius = [float]($outer * [math]::Sqrt($n / $rings))
            $graphics.DrawEllipse($pen, $centre.X - $radius, $centre.Y - $radius, 2 * $radius,
                2 * $radius)
        }
        # Slanting lines in a fan, beside the rings.
        for ($i = 0; $i -le 24; $i++) {
            $angle = $i * [math]::PI / 48
            $graphics.DrawLine($pen, [float]($unit * 8.5), [float]($unit * 12),
                [float]($unit * 8.5 + $unit * 7 * [math]::Cos($angle)),
                [float]($unit * 12 - $unit * 7 * [math]::Sin($angle)))
        }
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::None
        # A checkerboard of single pixels, and screentones.
        $tile = New-Object System.Drawing.Bitmap 2, 2
        $tile.SetPixel(0, 0, [System.Drawing.Color]::Black)
        $tile.SetPixel(1, 1, [System.Drawing.Color]::Black)
        $tile.SetPixel(1, 0, [System.Drawing.Color]::White)
        $tile.SetPixel(0, 1, [System.Drawing.Color]::White)
        $checker = New-Object System.Drawing.TextureBrush $tile
        $graphics.FillRectangle($checker, [int]($unit / 2), [int]($unit * 13), [int]($unit * 3),
            [int]($unit * 3))
        $graphics.FillRectangle($screentone, [int]($unit * 4), [int]($unit * 13), [int]($unit * 3.5),
            [int]($unit * 3))
        # Text of several sizes.
        $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
        $y = $unit * 16.5
        foreach ($size in 8, 12, 16, 24, 36) {
            $pixels = [float]([math]::Max(6, $size * $unit / 100))
            $font = New-Object System.Drawing.Font 'Microsoft JhengHei', $pixels,
                ([System.Drawing.FontStyle]::Regular), ([System.Drawing.GraphicsUnit]::Pixel)
            $graphics.DrawString("續 Tsuzuku 永東國酬愛鬱靈鷹 0123456789 ($size)", $font,
                [System.Drawing.Brushes]::Black, [float]($unit / 2), [float]$y)
            $y += $pixels * 1.5
        }
        # A gradient from black to white at the bottom. The brush reaches a
        # pixel beyond each end: it starts again at its edge.
        $bar = New-Object System.Drawing.Rectangle ([int]($unit / 2)), ([int]($unit * 22)),
            ([int]($unit * 15)), ([int]($unit * 1.5))
        $reach = New-Object System.Drawing.Rectangle ($bar.X - 1), $bar.Y, ($bar.Width + 2), $bar.Height
        $gradient = New-Object System.Drawing.Drawing2D.LinearGradientBrush $reach,
            ([System.Drawing.Color]::Black), ([System.Drawing.Color]::White), 0.0
        $graphics.FillRectangle($gradient, $bar)
        if ($File.EndsWith('.jpg')) {
            $bitmap.Save($File, $jpegCodec, $jpegQuality)
        } else {
            $bitmap.Save($File, [System.Drawing.Imaging.ImageFormat]::Png)
        }
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

# A transparent chart (M11): black and white shapes with sharp edges, a white
# line one pixel wide on black next to transparency (where bicubic and Lanczos
# could give colours brighter than their alpha), text and a translucent
# gradient, on transparency.
function New-TransparentChart([string]$File, [int]$Width, [int]$Height) {
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height,
        ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $unit = $Width / 8  # 100 pixels on a chart 800 wide
        $graphics.FillRectangle([System.Drawing.Brushes]::Black, [int]($unit / 2), [int]($unit / 2),
            [int]($unit * 3), [int]($unit * 3))
        $graphics.FillRectangle([System.Drawing.Brushes]::White, [int]($unit * 4.5), [int]($unit / 2),
            [int]($unit * 3), [int]($unit * 3))
        # Black, then a white line, then transparency.
        $graphics.FillRectangle([System.Drawing.Brushes]::Black, [int]($unit / 2), [int]($unit * 4),
            [int]($unit * 3), [int]($unit * 2))
        $graphics.FillRectangle([System.Drawing.Brushes]::White, [int]($unit * 3.5), [int]($unit * 4),
            1, [int]($unit * 2))
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $graphics.FillEllipse([System.Drawing.Brushes]::Black, [int]($unit * 4.5), [int]($unit * 4),
            [int]($unit * 3), [int]($unit * 2))
        $font = New-Object System.Drawing.Font 'Microsoft JhengHei', ([float]($unit / 2)),
            ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
        $graphics.DrawString('續 Tsuzuku', $font, [System.Drawing.Brushes]::Black,
            [float]($unit / 2), [float]($unit * 6.5))
        $graphics.DrawString('續 Tsuzuku', $font, [System.Drawing.Brushes]::White,
            [float]($unit / 2), [float]($unit * 7.5))
        $bar = New-Object System.Drawing.Rectangle ([int]($unit / 2)), ([int]($unit * 9)),
            ([int]($unit * 7)), ([int]($unit * 2))
        $reach = New-Object System.Drawing.Rectangle ($bar.X - 1), $bar.Y, ($bar.Width + 2), $bar.Height
        $gradient = New-Object System.Drawing.Drawing2D.LinearGradientBrush $reach,
            ([System.Drawing.Color]::FromArgb(255, 220, 30, 30)),
            ([System.Drawing.Color]::FromArgb(0, 220, 30, 30)), 0.0
        $graphics.FillRectangle($gradient, $bar)
        $bitmap.Save($File, [System.Drawing.Imaging.ImageFormat]::Png)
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

# ZIP archives (M9) are written by TsuzukuTest.Zip, compiled below. Like
# tests/archive/ZipWriter.h, it writes what other tools would not: names in
# any encoding with or without the UTF-8 flag, compression methods no reader
# supports, the encryption flag on data that is not encrypted, wrong checksums.
$zipWriterSource = @'
using System;
using System.IO;
using System.IO.Compression;

namespace TsuzukuTest
{
    // An entry of an archive.
    public class ZipItem
    {
        public byte[] Name;        // as stored; ending with '/' for a folder
        public byte[] Data;        // the content; null to read File
        public string File;
        public ushort Method = 8;  // 0: stored, 8: deflated; other methods store the data as it is
        public bool Utf8;          // general purpose bit 11: the name is UTF-8
        public bool Encrypted;     // bit 0, and 12 bytes in front of the data, not really encrypted
        public bool WrongCrc;      // a CRC-32 that does not match the content
    }

    public static class Zip
    {
        static readonly uint[] crcTable = MakeCrcTable();

        // 2024-05-06 07:08:10 in MS-DOS format.
        internal const ushort DosTime = (7 << 11) | (8 << 5) | (10 / 2);
        internal const ushort DosDate = ((2024 - 1980) << 9) | (5 << 5) | 6;

        static uint[] MakeCrcTable()
        {
            uint[] table = new uint[256];
            for (uint n = 0; n < 256; n++)
            {
                uint c = n;
                for (int k = 0; k < 8; k++)
                {
                    c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                }
                table[n] = c;
            }
            return table;
        }

        internal static uint Crc32(byte[] data)
        {
            uint crc = 0xFFFFFFFFu;
            for (int i = 0; i < data.Length; i++)
            {
                crc = crcTable[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
            }
            return crc ^ 0xFFFFFFFFu;
        }

        static byte[] Deflate(byte[] data)
        {
            using (MemoryStream output = new MemoryStream())
            {
                using (DeflateStream deflate = new DeflateStream(output, CompressionLevel.Fastest, true))
                {
                    deflate.Write(data, 0, data.Length);
                }
                return output.ToArray();
            }
        }

        // Writes the archive at path, the entries in their order. No ZIP64:
        // under 4 GB.
        public static void Write(string path, ZipItem[] items)
        {
            using (FileStream file = new FileStream(path, FileMode.Create, FileAccess.Write))
            using (MemoryStream directory = new MemoryStream())
            {
                BinaryWriter writer = new BinaryWriter(file);
                BinaryWriter central = new BinaryWriter(directory);
                foreach (ZipItem item in items)
                {
                    byte[] data = item.Data != null ? item.Data : System.IO.File.ReadAllBytes(item.File);
                    uint crc = Crc32(data);
                    if (item.WrongCrc)
                    {
                        crc ^= 0xFFFFFFFFu;
                    }
                    byte[] stored = item.Method == 8 ? Deflate(data) : data;
                    if (item.Encrypted)
                    {
                        byte[] withHeader = new byte[stored.Length + 12];
                        Buffer.BlockCopy(stored, 0, withHeader, 12, stored.Length);
                        stored = withHeader;
                    }
                    if (file.Position + stored.Length > uint.MaxValue)
                    {
                        throw new IOException(path + ": over 4 GB, which needs ZIP64");
                    }
                    ushort flags = (ushort)((item.Encrypted ? 0x0001 : 0) | (item.Utf8 ? 0x0800 : 0));
                    uint offset = (uint)file.Position;
                    bool folder = item.Name.Length > 0 && item.Name[item.Name.Length - 1] == (byte)'/';

                    writer.Write(0x04034b50u);
                    writer.Write((ushort)20);
                    writer.Write(flags);
                    writer.Write(item.Method);
                    writer.Write(DosTime);
                    writer.Write(DosDate);
                    writer.Write(crc);
                    writer.Write((uint)stored.Length);
                    writer.Write((uint)data.Length);
                    writer.Write((ushort)item.Name.Length);
                    writer.Write((ushort)0);
                    writer.Write(item.Name);
                    writer.Write(stored);

                    central.Write(0x02014b50u);
                    central.Write((ushort)20);  // made by: MS-DOS, 2.0
                    central.Write((ushort)20);  // needed
                    central.Write(flags);
                    central.Write(item.Method);
                    central.Write(DosTime);
                    central.Write(DosDate);
                    central.Write(crc);
                    central.Write((uint)stored.Length);
                    central.Write((uint)data.Length);
                    central.Write((ushort)item.Name.Length);
                    central.Write((ushort)0);  // extra field
                    central.Write((ushort)0);  // comment
                    central.Write((ushort)0);  // disk
                    central.Write((ushort)0);  // internal attributes
                    central.Write(folder ? 0x10u : 0u);  // external: MS-DOS folder
                    central.Write(offset);
                    central.Write(item.Name);
                }
                writer.Flush();
                central.Flush();
                uint directoryOffset = (uint)file.Position;
                directory.Position = 0;
                directory.CopyTo(file);
                writer.Write(0x06054b50u);
                writer.Write((ushort)0);
                writer.Write((ushort)0);
                writer.Write((ushort)items.Length);
                writer.Write((ushort)items.Length);
                writer.Write((uint)directory.Length);
                writer.Write(directoryOffset);
                writer.Write((ushort)0);
                writer.Flush();
            }
        }
    }

    // An entry of a RAR archive (M17).
    public class RarItem
    {
        public byte[] Name;  // RAR 4: as stored, without RAR's Unicode name; RAR 5: UTF-8
        public byte[] Data;
        // RAR 4: marked encrypted (FHD_PASSWORD), the data as it is. Readers
        // that cannot decrypt (libarchive) say so from the mark.
        public bool Encrypted;
    }

    // RAR archives, stored (RAR's technical notes): only WinRAR compresses
    // RAR. The readers decompress libarchive's test files in the unit tests
    // (tests/archives).
    public static class Rar
    {
        // RAR 1.5 to 4: the marker, the main header, a file header and its
        // data for each entry, the end of the archive.
        public static void Write4(string path, RarItem[] items)
        {
            using (FileStream file = new FileStream(path, FileMode.Create, FileAccess.Write))
            {
                BinaryWriter writer = new BinaryWriter(file);
                writer.Write(new byte[] { 0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x00 });
                WriteHeader4(writer, 0x73, 0, new byte[6]);  // the main header: 6 bytes reserved
                foreach (RarItem item in items)
                {
                    MemoryStream bytes = new MemoryStream();
                    BinaryWriter fields = new BinaryWriter(bytes);
                    fields.Write((uint)item.Data.Length);  // packed
                    fields.Write((uint)item.Data.Length);  // unpacked
                    fields.Write((byte)2);                 // made on Windows
                    fields.Write(Zip.Crc32(item.Data));
                    fields.Write(((uint)Zip.DosDate << 16) | Zip.DosTime);
                    fields.Write((byte)29);    // the version to extract it: 2.9
                    fields.Write((byte)0x30);  // stored
                    fields.Write((ushort)item.Name.Length);
                    fields.Write(0x20u);       // attributes: archive
                    fields.Write(item.Name);
                    fields.Flush();
                    // 0x8000: the data follows; 0x0004: encrypted
                    ushort flags = (ushort)(0x8000 | (item.Encrypted ? 0x0004 : 0));
                    WriteHeader4(writer, 0x74, flags, bytes.ToArray());
                    writer.Write(item.Data);
                }
                WriteHeader4(writer, 0x7B, 0x4000, new byte[0]);  // the end of the archive
                writer.Flush();
            }
        }

        // A RAR 4 header: the low 16 bits of the CRC-32 of the rest, its
        // type, flags and size, then fields.
        static void WriteHeader4(BinaryWriter writer, byte type, ushort flags, byte[] fields)
        {
            MemoryStream bytes = new MemoryStream();
            BinaryWriter header = new BinaryWriter(bytes);
            header.Write(type);
            header.Write(flags);
            header.Write((ushort)(7 + fields.Length));
            header.Write(fields);
            header.Flush();
            byte[] rest = bytes.ToArray();
            writer.Write((ushort)(Zip.Crc32(rest) & 0xFFFF));
            writer.Write(rest);
        }

        // RAR 5: the signature, the main header, a file header and its data
        // for each entry, the end of the archive.
        public static void Write5(string path, RarItem[] items)
        {
            using (FileStream file = new FileStream(path, FileMode.Create, FileAccess.Write))
            {
                BinaryWriter writer = new BinaryWriter(file);
                writer.Write(new byte[] { 0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x01, 0x00 });
                WriteHeader5(writer, 1, 0, Vint(0));  // the main header: no archive flags
                foreach (RarItem item in items)
                {
                    MemoryStream bytes = new MemoryStream();
                    BinaryWriter fields = new BinaryWriter(bytes);
                    fields.Write(Vint((ulong)item.Data.Length));  // the data's size
                    fields.Write(Vint(0x0002 | 0x0004));          // file flags: a time, a CRC-32
                    fields.Write(Vint((ulong)item.Data.Length));  // unpacked
                    fields.Write(Vint(0x20));                     // attributes: archive
                    fields.Write(1714979290u);                    // 2024-05-06 07:08:10 UTC
                    fields.Write(Zip.Crc32(item.Data));
                    fields.Write(Vint(0));  // compression: stored, the smallest dictionary
                    fields.Write(Vint(0));  // made on Windows
                    fields.Write(Vint((ulong)item.Name.Length));
                    fields.Write(item.Name);
                    fields.Flush();
                    WriteHeader5(writer, 2, 0x0002, bytes.ToArray());  // 0x0002: the data follows
                    writer.Write(item.Data);
                }
                WriteHeader5(writer, 5, 0, Vint(0));  // the end of the archive
                writer.Flush();
            }
        }

        // A RAR 5 header: the CRC-32 of the rest, its size (from its type on),
        // type and flags, then fields.
        static void WriteHeader5(BinaryWriter writer, ulong type, ulong flags, byte[] fields)
        {
            MemoryStream body = new MemoryStream();
            body.Write(Vint(type), 0, Vint(type).Length);
            body.Write(Vint(flags), 0, Vint(flags).Length);
            body.Write(fields, 0, fields.Length);
            byte[] size = Vint((ulong)body.Length);
            MemoryStream rest = new MemoryStream();
            rest.Write(size, 0, size.Length);
            body.Position = 0;
            body.CopyTo(rest);
            byte[] covered = rest.ToArray();
            writer.Write(Zip.Crc32(covered));
            writer.Write(covered);
        }

        // A number of 7 bits a byte, the lowest first; the high bit: more follow.
        static byte[] Vint(ulong value)
        {
            MemoryStream bytes = new MemoryStream();
            do
            {
                byte low = (byte)(value & 0x7F);
                value >>= 7;
                bytes.WriteByte(value != 0 ? (byte)(low | 0x80) : low);
            } while (value != 0);
            return bytes.ToArray();
        }
    }

    // 7z archives that 7-Zip would not write (M18.5, -Memory).
    public static class SevenZip
    {
        // Declares in the header of a 7z written by 7-Zip with -mhc=off (an
        // uncompressed header) an LZMA2 dictionary of the size property
        // encodes (32: 256 MiB), and puts the header's checksums right, as
        // tests/archives' dictionary-256mib.7z (M17). 7-Zip makes the
        // dictionary no larger than the content; a larger one decompresses
        // the same content all the same, but a reader allocates it.
        public static void SetLzma2Dictionary(string path, byte property)
        {
            byte[] data = System.IO.File.ReadAllBytes(path);
            byte[] signature = { 0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C };
            for (int i = 0; i < signature.Length; i++)
            {
                if (data.Length < 32 || data[i] != signature[i])
                {
                    throw new InvalidDataException(path + " is not a 7z archive");
                }
            }
            int start = checked((int)(32 + BitConverter.ToInt64(data, 12)));
            int length = checked((int)BitConverter.ToInt64(data, 20));
            // The coder: flags 0x21 (an ID of one byte, with properties), the
            // ID 0x21 (LZMA2), one byte of properties.
            int at = -1;
            for (int i = start; i + 3 < start + length; i++)
            {
                if (data[i] == 0x21 && data[i + 1] == 0x21 && data[i + 2] == 0x01)
                {
                    if (at >= 0)
                    {
                        throw new InvalidDataException(path + ": more than one LZMA2 coder");
                    }
                    at = i;
                }
            }
            if (at < 0)
            {
                throw new InvalidDataException(path + ": no LZMA2 coder in an uncompressed header");
            }
            data[at + 3] = property;
            byte[] header = new byte[length];
            Array.Copy(data, start, header, 0, length);
            BitConverter.GetBytes(Zip.Crc32(header)).CopyTo(data, 28);
            byte[] startHeader = new byte[20];
            Array.Copy(data, 12, startHeader, 0, 20);
            BitConverter.GetBytes(Zip.Crc32(startHeader)).CopyTo(data, 8);
            System.IO.File.WriteAllBytes(path, data);
        }
    }
}
'@

# The encodings of the names in the archives.
$encodings = @{
    'utf-8' = New-Object System.Text.UTF8Encoding $false
    'shift-jis' = [System.Text.Encoding]::GetEncoding(932)
    'big5' = [System.Text.Encoding]::GetEncoding(950)
    'gbk' = [System.Text.Encoding]::GetEncoding(936)
    'euc-kr' = [System.Text.Encoding]::GetEncoding(949)
}

# An entry of an archive: the name in $Encoding, or bytes as they are; the
# content from $Data or $File. A name in UTF-8 that is not ASCII gets the
# UTF-8 flag, as 7-Zip writes it.
function New-ZipItem {
    param(
        $Name,
        [byte[]]$Data = $null,
        [string]$File = '',
        [string]$Encoding = 'utf-8',
        [int]$Method = 8,
        [switch]$Encrypted,
        [switch]$WrongCrc
    )
    $item = New-Object TsuzukuTest.ZipItem
    if ($Name -is [byte[]]) {
        $item.Name = $Name
    } else {
        $item.Name = $encodings[$Encoding].GetBytes($Name)
        $item.Utf8 = ($Encoding -eq 'utf-8') -and ($Name -match '[^\x00-\x7F]')
    }
    if ($null -ne $Data) {
        $item.Data = $Data
    } elseif ($File) {
        $item.File = $File
    } else {
        $item.Data = New-Object byte[] 0
        $Method = 0
    }
    $item.Method = $Method
    $item.Encrypted = [bool]$Encrypted
    $item.WrongCrc = [bool]$WrongCrc
    return $item
}

function Write-Zip([string]$File, [object[]]$Items) {
    [TsuzukuTest.Zip]::Write($File, [TsuzukuTest.ZipItem[]]$Items)
}

# A damaged archive: the first half of one, without its central directory.
function Write-DamagedZip([string]$File, [object[]]$Items) {
    Write-Zip $File $Items
    $stream = [System.IO.File]::Open($File, [System.IO.FileMode]::Open)
    try {
        $stream.SetLength([long][math]::Floor($stream.Length / 2))
    } finally {
        $stream.Dispose()
    }
}

# An archive with a text file only: no images, so no cover, and turning pages
# passes over it.
function New-ArchiveWithoutImages([string]$File) {
    Write-Zip $File @(New-ZipItem '說明.txt' -Data ($encodings['utf-8'].GetBytes('這個壓縮檔沒有圖片')))
}

# A page (New-Page) as the bytes of a JPEG file, for an archive.
function Get-PageBytes([int]$Number, [string]$Label) {
    $file = Join-Path $Path '.page.jpg'
    New-Page $file $Number $Label
    $bytes = [System.IO.File]::ReadAllBytes($file)
    Remove-Item -LiteralPath $file
    return , $bytes
}

# An entry with a page drawn for it, labelled $Label.
$pageNumber = 200
function New-PageItem([string]$Name, [string]$Label, [string]$Encoding = 'utf-8') {
    $script:pageNumber++
    return New-ZipItem $Name -Data (Get-PageBytes $script:pageNumber $Label) -Encoding $Encoding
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
Add-Type -TypeDefinition $zipWriterSource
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

# archives (M9): each archive's name says what it tests. The pages are
# labelled for their archive (JP-1: the first page of the Japanese one). The
# names start with numbers, so that the first page is the cover.
Write-Host 'Drawing the archives'
$folder = New-Folder 'archives'
Write-Zip (Join-Path $folder '日文（Shift-JIS）.zip') @(
    (New-PageItem '01 表紙.jpg' 'JP-1' 'shift-jis'),
    (New-PageItem '02 目次.jpg' 'JP-2' 'shift-jis'),
    (New-PageItem '03 第1話 はじまり.jpg' 'JP-3' 'shift-jis'),
    (New-PageItem '04 あとがき.jpg' 'JP-4' 'shift-jis'))
Write-Zip (Join-Path $folder '中文（Big5）.zip') @(
    (New-PageItem '01 封面.jpg' 'TW-1' 'big5'),
    (New-PageItem '02 第001頁.jpg' 'TW-2' 'big5'),
    (New-PageItem '03 第002頁.jpg' 'TW-3' 'big5'),
    (New-PageItem '04 後記.jpg' 'TW-4' 'big5'))
Write-Zip (Join-Path $folder '簡體中文（GBK）.zip') @(
    (New-PageItem '01 封面.jpg' 'CN-1' 'gbk'),
    (New-PageItem '02 第001页.jpg' 'CN-2' 'gbk'),
    (New-PageItem '03 第002页.jpg' 'CN-3' 'gbk'),
    (New-PageItem '04 后记.jpg' 'CN-4' 'gbk'))
# Korean (M17-03): its syllables are common hanzi in GBK, so it is taken for
# GBK unless EUC-KR is chosen for it or set as the default.
Write-Zip (Join-Path $folder '韓文（EUC-KR）.zip') @(
    (New-PageItem '01 표지.jpg' 'KR-1' 'euc-kr'),
    (New-PageItem '02 제1화.jpg' 'KR-2' 'euc-kr'),
    (New-PageItem '03 제2화.jpg' 'KR-3' 'euc-kr'),
    (New-PageItem '04 후기.jpg' 'KR-4' 'euc-kr'))
Write-Zip (Join-Path $folder 'UTF-8.zip') @(
    (New-PageItem '01 表紙.jpg' 'U8-1'),
    (New-PageItem '02 中文.jpg' 'U8-2'),
    (New-PageItem '03 한국어.jpg' 'U8-3'),
    (New-PageItem '04 Ünïcödé.jpg' 'U8-4'))
$cbz = @((New-PageItem '001.jpg' 'CBZ-1'), (New-PageItem '002.jpg' 'CBZ-2'), (New-PageItem '003.jpg' 'CBZ-3'))
Write-Zip (Join-Path $folder 'CBZ.cbz') $cbz
# Folders with their own entries, as most tools write them.
Write-Zip (Join-Path $folder '有子資料夾.zip') @(
    (New-ZipItem '第1話/'),
    (New-PageItem '第1話/001.jpg' '1-01'),
    (New-PageItem '第1話/002.jpg' '1-02'),
    (New-PageItem '第1話/003.jpg' '1-03'),
    (New-ZipItem '第2話/'),
    (New-PageItem '第2話/001.jpg' '2-01'),
    (New-PageItem '第2話/002.jpg' '2-02'),
    (New-PageItem '第2話/003.jpg' '2-03'))
# The outer folder only in the paths of the pages.
Write-Zip (Join-Path $folder '有外層資料夾.zip') @(
    (New-PageItem '某漫畫 第01卷/001.jpg' 'OUT-1'),
    (New-PageItem '某漫畫 第01卷/002.jpg' 'OUT-2'),
    (New-PageItem '某漫畫 第01卷/003.jpg' 'OUT-3'))
# The ones that fail. The pages that cannot be read come first: the cover
# then says why.
Write-DamagedZip (Join-Path $folder '損毀.zip') $cbz
[System.IO.File]::WriteAllBytes((Join-Path $folder 'RAR 改名.zip'),
    [byte[]](@(0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x01, 0x00) + @(0x33) * 200))
$page = $cbz[0].Data
Write-Zip (Join-Path $folder '不支援的壓縮方式.zip') @(
    (New-ZipItem '001.jpg' -Data $page -Method 9),
    (New-ZipItem '002.jpg' -Data $page -Method 9),
    (New-PageItem '003.jpg' 'M-3'))
Write-Zip (Join-Path $folder '加密.zip') @(
    (New-ZipItem '001.jpg' -Data $page -Encrypted),
    (New-ZipItem '002.jpg' -Data $page -Encrypted),
    (New-PageItem '003.jpg' 'ENC-3'))
Write-Zip (Join-Path $folder '資料損毀.zip') @(
    (New-ZipItem '001.jpg' -Data $page -WrongCrc),
    (New-PageItem '002.jpg' 'CRC-2'),
    (New-PageItem '003.jpg' 'CRC-3'))
# Names with bytes that are not Shift-JIS, Big5 or GBK (0x81 0x20); the rest
# of the names make the archive Shift-JIS.
$sjis = $encodings['shift-jis']
$bad = [byte[]](0x81, 0x20)
Write-Zip (Join-Path $folder '檔名無法解碼.zip') @(
    (New-PageItem '01 表紙.jpg' 'BAD-1' 'shift-jis'),
    (New-ZipItem ([byte[]]($sjis.GetBytes('02 ページ') + $bad + $sjis.GetBytes('.jpg'))) -Data (Get-PageBytes 290 'BAD-2')),
    (New-ZipItem ([byte[]]($sjis.GetBytes('03 ') + $bad + $sjis.GetBytes('あ.jpg'))) -Data (Get-PageBytes 291 'BAD-3')))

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
# 8 and 第05卷.zip: archives without images, as before M9 (M5: the system's
# icon); 10: the cover in an archive (M9).
$folder = Join-Path $covers '8 沒有封面（只有沒有圖片的壓縮檔）'
New-Item -ItemType Directory -Path $folder | Out-Null
New-ArchiveWithoutImages (Join-Path $folder '第1卷.zip')
Copy-Page 10 '9 封面是 002（自然排序：2 在 10 之前）\10.jpg'
Copy-Page 2 '9 封面是 002（自然排序：2 在 10 之前）\2.jpg'
$folder = Join-Path $covers '10 封面是 006（在壓縮檔中）'
New-Item -ItemType Directory -Path $folder | Out-Null
Write-Zip (Join-Path $folder '第1卷.zip') @(
    (New-ZipItem '006.jpg' -File (Join-Path $pages '0006.jpg')),
    (New-ZipItem '007.jpg' -File (Join-Path $pages '0007.jpg')))
New-ArchiveWithoutImages (Join-Path $covers '第05卷.zip')

# volumes: three volumes; between the first two (the names sort there, being
# 第01卷 and more), a folder and an archive without images, where the folder
# keys and turning the pages stop: the preview mode goes back to the
# thumbnails there (M9.5; M7 and M9 passed over them).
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
New-ArchiveWithoutImages (Join-Path $volumes '第01卷 特典.zip')

# sizes: the display modes, zooming a large image, and the error placeholder
# (M7). broken.jpg is first by name: the pages after it still turn.
$folder = New-Folder 'sizes'
New-Pattern (Join-Path $folder 'tall.jpg') 1600 9600 'tall'
New-Pattern (Join-Path $folder 'wide.jpg') 6400 1600 'wide'
New-Pattern (Join-Path $folder 'small.jpg') 240 320 'small'
New-Pattern (Join-Path $folder 'huge.jpg') 6000 9000 'huge'
[System.IO.File]::WriteAllBytes((Join-Path $folder 'broken.jpg'),
    [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0) + @(0x33) * 200))

# interpolation: test charts for the interpolations (M11), shrunk, enlarged and
# shrunk a lot to fit a window, and one with transparency.
Write-Host 'Drawing interpolation'
$folder = New-Folder 'interpolation'
New-Chart (Join-Path $folder 'chart.png') 1600 2400
New-Chart (Join-Path $folder 'small.png') 400 600
New-Chart (Join-Path $folder 'large.jpg') 4800 7200
New-TransparentChart (Join-Path $folder 'transparent.png') 800 1200

# animation: the animations of M12, written by the test image tool, which has
# to be built first (scripts\build.cmd build); a still page, and the AVIF image
# sequence of the test images (the project's libavif cannot write one).
Write-Host 'Writing animation'
$folder = New-Folder 'animation'
$tool = Join-Path $PSScriptRoot '..\build\dev\tsuzuku-make-test-images.exe'
if (-not (Test-Path -LiteralPath $tool)) {
    throw "$tool is missing: build first (scripts\build.cmd build)"
}
& $tool --animations $folder | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "tsuzuku-make-test-images could not write the animations (exit code $LASTEXITCODE)"
}
New-Page (Join-Path $folder '02 still.jpg') 2 'still'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\tests\images\avif\sequence.avif') `
    -Destination (Join-Path $folder '09 sequence.avif')

# double-page (M13): the pages of the double page, written by the test image
# tool (built above); double-page.zip has the same pages, next to the folder
# (Ctrl+Right goes from one to the other).
Write-Host 'Writing double-page'
$folder = New-Folder 'double-page'
& $tool --double-page $folder | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "tsuzuku-make-test-images could not write the double page (exit code $LASTEXITCODE)"
}
Write-Zip (Join-Path $Path 'double-page.zip') @(Get-ChildItem -LiteralPath $folder -File |
    Sort-Object Name | ForEach-Object { New-ZipItem $_.Name -File $_.FullName })

# delete: three pages to delete and put back in the preview mode (M7).
$folder = New-Folder 'delete'
for ($i = 1; $i -le 3; $i++) {
    Copy-Item -LiteralPath (Join-Path $pages ('{0:D4}.jpg' -f $i)) `
        -Destination (Join-Path $folder ('{0:D3}.jpg' -f $i))
}

# archive-volumes (M9): 第01卷.zip, 第02卷 (a folder) and 第03卷.zip, the pages
# labelled volume-page. Between the first two, an archive without images and
# a damaged one, where the folder keys and turning pages stop (M9.5; M9
# passed over them). Their names go on from 第01卷 with a Chinese character,
# which sorts after the '.' of 第01卷.zip (a space may sort before it).
Write-Host 'Drawing archive-volumes'
$archiveVolumes = New-Folder 'archive-volumes'
Write-Zip (Join-Path $archiveVolumes '第01卷.zip') @(1..6 | ForEach-Object {
    New-ZipItem ('{0:D3}.jpg' -f $_) -Data (Get-PageBytes (400 + $_) ('1-{0:D2}' -f $_)) })
$folder = Join-Path $archiveVolumes '第02卷'
New-Item -ItemType Directory -Path $folder | Out-Null
for ($page = 1; $page -le 5; $page++) {
    New-Page (Join-Path $folder ('{0:D3}.jpg' -f $page)) (500 + $page) ('2-{0:D2}' -f $page)
}
Write-Zip (Join-Path $archiveVolumes '第03卷.zip') @(1..4 | ForEach-Object {
    New-ZipItem ('{0:D3}.jpg' -f $_) -Data (Get-PageBytes (600 + $_) ('3-{0:D2}' -f $_)) })
New-ArchiveWithoutImages (Join-Path $archiveVolumes '第01卷特典（沒有圖片）.zip')
Write-DamagedZip (Join-Path $archiveVolumes '第01卷番外（損毀）.zip') $cbz

# history (M10): books to read in the preview mode, for the reading history
# and the label on the book read last. 作品A and 作品B both have a 第01卷 (the
# menu shows the folder above too); 第04卷.zip has an outer folder (labelled
# inside the archive only); 作品C has 8 short volumes: more than 10 books.
Write-Host 'Drawing history'
$history = New-Folder 'history'
function New-Book([string]$Folder, [string]$Label, [int]$Count, [int]$First) {
    New-Item -ItemType Directory -Force -Path $Folder | Out-Null
    for ($page = 1; $page -le $Count; $page++) {
        New-Page (Join-Path $Folder ('{0:D3}.jpg' -f $page)) ($First + $page) `
            ('{0}-{1:D2}' -f $Label, $page)
    }
}
New-Book (Join-Path $history '作品A\第01卷') 'A1' 20 700
New-Book (Join-Path $history '作品A\第02卷') 'A2' 20 720
Write-Zip (Join-Path $history '作品A\第03卷.zip') @(1..10 | ForEach-Object {
    New-ZipItem ('{0:D3}.jpg' -f $_) -Data (Get-PageBytes (740 + $_) ('A3-{0:D2}' -f $_)) })
Write-Zip (Join-Path $history '作品A\第04卷.zip') @(1..10 | ForEach-Object {
    New-ZipItem ('作品A 第04巻/{0:D3}.jpg' -f $_) -Data (Get-PageBytes (750 + $_) ('A4-{0:D2}' -f $_)) })
New-Book (Join-Path $history '作品B\第01卷') 'B1' 16 760
for ($volume = 1; $volume -le 8; $volume++) {
    New-Book (Join-Path $history ('作品C\第{0:D2}卷' -f $volume)) ('C{0}' -f $volume) 3 (780 + 3 * $volume)
}

# errors (M10): 300 pages from 1000-images; the broken files are after the
# first screen, where the thumbnails are made only when scrolled to, or
# checked while the error list is shown.
Write-Host 'Writing errors'
$errorsFolder = New-Folder 'errors'
for ($i = 1; $i -le 300; $i++) {
    Copy-Item -LiteralPath (Join-Path $pages ('{0:D4}.jpg' -f $i)) `
        -Destination (Join-Path $errorsFolder ('{0:D3}.jpg' -f $i))
}
# A JPEG header, then noise: corrupt.
foreach ($name in '150.jpg', '299.jpg') {
    [System.IO.File]::WriteAllBytes((Join-Path $errorsFolder $name),
        [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0) + @(0x33) * 200))
}
# Half of a page: shown in part, with a warning (not an error).
$bytes = [System.IO.File]::ReadAllBytes((Join-Path $pages '0220.jpg'))
[System.IO.File]::WriteAllBytes((Join-Path $errorsFolder '220.jpg'),
    [byte[]]$bytes[0..([int]($bytes.Length / 2))])
# Not an image, with an image's name.
[System.IO.File]::WriteAllBytes((Join-Path $errorsFolder '250.png'),
    [System.Text.Encoding]::UTF8.GetBytes('not an image'))
Write-DamagedZip (Join-Path $errorsFolder '損毀的壓縮檔.zip') $cbz
if ($ntfs) {
    $folder = Join-Path $errorsFolder '私人（無法列出）'
    New-Item -ItemType Directory -Path $folder | Out-Null
    New-TestFile (Join-Path $folder '001.jpg')
    icacls $folder /deny "${user}:(RD)" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "icacls could not deny access to $folder"
    }
}

# archive-pages.zip (M9): the pages of 1000-images, deflated, for the speed of
# turning pages in an archive against the same pages in a folder.
Write-Host 'Writing archive-pages.zip and 100-archives'
Write-Zip (Join-Path $Path 'archive-pages.zip') @(1..1000 | ForEach-Object {
    $name = '{0:D4}.jpg' -f $_
    New-ZipItem $name -File (Join-Path $pages $name) })

# 100-archives (M9): 第001卷.zip to 第100卷.zip, 5 pages each (001, 011, 021...
# on the covers), for the speed of the archives' covers.
$folder = New-Folder '100-archives'
for ($i = 1; $i -le 100; $i++) {
    Write-Zip (Join-Path $folder ('第{0:D3}卷.zip' -f $i)) @(1..5 | ForEach-Object {
        New-ZipItem ('{0:D3}.jpg' -f $_) -File (Join-Path $pages ('{0:D4}.jpg' -f (10 * ($i - 1) + $_))) })
}

# archives-m17 (M17): RAR, 7z and TAR. RAR stored by TsuzukuTest.Rar, with
# libarchive's test files (tests\archives) for what only WinRAR makes: a
# solid RAR 5, encrypted names. 7z by 7-Zip when it is installed; TAR by the
# tar.exe of Windows (libarchive's bsdtar).
Write-Host 'Writing archives-m17'
$m17 = New-Folder 'archives-m17'
$archiveData = Join-Path $PSScriptRoot '..\tests\archives'

# $Count pages labelled $Label-1 on, named 001.jpg on, or by $Names.
function New-ArchivePages([string]$Label, [int]$Count, [string[]]$Names = @()) {
    for ($i = 1; $i -le $Count; $i++) {
        $script:pageNumber++
        $name = if ($i -le $Names.Count) { $Names[$i - 1] } else { '{0:D3}.jpg' -f $i }
        [pscustomobject]@{ Name = $name; Data = (Get-PageBytes $script:pageNumber "$Label-$i") }
    }
}

# A stored RAR archive: RAR 4, the names in $Encoding as they are (without
# RAR's Unicode names), or RAR 5 (UTF-8). -Encrypted (RAR 4): the pages
# marked encrypted.
function Write-Rar([string]$File, [int]$Version, [object[]]$Pages, [string]$Encoding = 'utf-8',
                   [switch]$Encrypted) {
    $items = foreach ($page in $Pages) {
        $item = New-Object TsuzukuTest.RarItem
        $item.Name = $encodings[$Encoding].GetBytes($page.Name)
        $item.Data = $page.Data
        $item.Encrypted = [bool]$Encrypted
        $item
    }
    if ($Version -eq 4) {
        [TsuzukuTest.Rar]::Write4($File, [TsuzukuTest.RarItem[]]$items)
    } else {
        [TsuzukuTest.Rar]::Write5($File, [TsuzukuTest.RarItem[]]$items)
    }
}

Write-Rar (Join-Path $m17 'RAR4.cbr') 4 (New-ArchivePages 'RAR4' 5)
# 表, ソ and 能 end with byte 0x5C, RAR 4's folder separator.
Write-Rar (Join-Path $m17 'RAR4 Shift-JIS.rar') 4 `
    (New-ArchivePages 'SJIS' 3 @('表紙.jpg', 'ソ\能.jpg', 'ページ.jpg')) 'shift-jis'
Write-Rar (Join-Path $m17 'RAR5.cbr') 5 (New-ArchivePages 'RAR5' 5)
Write-Rar (Join-Path $m17 '其實是 RAR.cbz') 5 (New-ArchivePages 'CBZ' 3)
# Pages marked encrypted: libarchive's encrypted test files hold text files,
# not pages.
Write-Rar (Join-Path $m17 'RAR 加密內容.cbr') 4 (New-ArchivePages 'ENC' 3) -Encrypted
# Damaged: the CRC of RAR4.cbr's first file header changed (after the marker,
# 7 bytes, and the main header, 13): it cannot be opened. libarchive checks
# no CRC of stored data, so a page's data changed would not be noticed.
$bytes = [System.IO.File]::ReadAllBytes((Join-Path $m17 'RAR4.cbr'))
$bytes[20] = $bytes[20] -bxor 0xFF
[System.IO.File]::WriteAllBytes((Join-Path $m17 'RAR 損毀.rar'), $bytes)
# RAR5.cbr cut in half, as an unfinished download: the pages before the cut
# are read, the one cut is damaged, the rest are not listed.
$cut = Join-Path $m17 'RAR 截斷.cbr'
Copy-Item -LiteralPath (Join-Path $m17 'RAR5.cbr') -Destination $cut
$stream = [System.IO.File]::Open($cut, [System.IO.FileMode]::Open)
try {
    $stream.SetLength([long][math]::Floor($stream.Length / 2))
} finally {
    $stream.Dispose()
}
foreach ($copy in @(
        @('libarchive\test_read_format_rar5_multiple_files_solid.rar', 'RAR5 solid（文字檔）.rar'),
        @('libarchive\test_read_format_rar5_encrypted_filenames.rar', 'RAR 加密檔名.rar'),
        @('rar4-solid-flag.rar', 'RAR4 solid.rar'))) {
    Copy-Item -LiteralPath (Join-Path $archiveData $copy[0]) -Destination (Join-Path $m17 $copy[1])
}

$m17Pages = Join-Path $Path '.archives-m17-pages'
New-Item -ItemType Directory -Path $m17Pages | Out-Null
foreach ($page in New-ArchivePages 'M17' 10) {
    [System.IO.File]::WriteAllBytes((Join-Path $m17Pages $page.Name), $page.Data)
}
$m17Names = @(Get-ChildItem -LiteralPath $m17Pages -Name)

# Stops when the archiver run last (tar.exe or 7-Zip) could not write $File.
function Assert-Archived([string]$File) {
    if ($LASTEXITCODE -ne 0) {
        throw "Could not write $File (exit code $LASTEXITCODE)"
    }
}

# Windows' own tar.exe by its path: a GNU tar found first on PATH (Git's)
# takes the C: of a path for a remote host.
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
if (Test-Path -LiteralPath $tar) {
    $file = Join-Path $m17 'TAR.cbt'
    & $tar -cf $file -C $m17Pages @m17Names
    Assert-Archived $file
    $file = Join-Path $m17 'TAR gzip.cbt'
    & $tar -czf $file -C $m17Pages @m17Names
    Assert-Archived $file
} else {
    Write-Host "Windows' tar.exe was not found: no TAR archives in archives-m17"
}
$sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
if (Test-Path -LiteralPath $sevenZip) {
    $source = Join-Path $m17Pages '*.jpg'
    $file = Join-Path $m17 '7z solid.cb7'
    & $sevenZip a -t7z $file $source | Out-Null
    Assert-Archived $file
    $file = Join-Path $m17 '7z 非 solid.7z'
    & $sevenZip a -t7z '-ms=off' $file $source | Out-Null
    Assert-Archived $file
    $file = Join-Path $m17 '7z 加密內容.7z'
    & $sevenZip a -t7z '-ptest' $file $source | Out-Null
    Assert-Archived $file
    $file = Join-Path $m17 '7z 加密檔名.7z'
    & $sevenZip a -t7z '-ptest' '-mhe=on' $file $source | Out-Null
    Assert-Archived $file
    # Animations played from the data read for their page (M12-R5).
    $file = Join-Path $m17 '7z 動畫.7z'
    & $sevenZip a -t7z $file (Join-Path $Path 'animation\01 counter.gif') `
        (Join-Path $Path 'animation\03 counter.webp') | Out-Null
    Assert-Archived $file
    # A damaged 7z: its first half, without its header (at its end).
    $damaged = Join-Path $m17 '7z 損毀.7z'
    Copy-Item -LiteralPath (Join-Path $m17 '7z solid.cb7') -Destination $damaged
    $stream = [System.IO.File]::Open($damaged, [System.IO.FileMode]::Open)
    try {
        $stream.SetLength([long][math]::Floor($stream.Length / 2))
    } finally {
        $stream.Dispose()
    }
    # archive-pages.7z: the pages of 1000-images as a solid 7z (7-Zip's
    # default), for the speed of turning pages in a solid archive.
    Write-Host 'Writing archive-pages.7z (a few minutes)'
    $file = Join-Path $Path 'archive-pages.7z'
    & $sevenZip a -t7z $file (Join-Path $pages '*.jpg') | Out-Null
    Assert-Archived $file
} else {
    Write-Host '7-Zip is not installed: no 7z archives in archives-m17, no archive-pages.7z'
}
Remove-Item -LiteralPath $m17Pages -Recurse

# webtoon (M14): the reading mode. 第01話: strips of the same width whose
# patterns go on across the seams, one of them not an image (its error
# placeholder in the column). 第02話: pages of other widths, centred in the
# column at its width (narrower ones enlarged, wider ones shrunk), and a long
# strip, scaled in bands near the view. 第03話: two strips, the last folder:
# the end block says so.
Write-Host 'Drawing webtoon'
$webtoon = New-Folder 'webtoon'
$episode = Join-Path $webtoon '第01話'
New-Item -ItemType Directory -Path $episode | Out-Null
for ($i = 1; $i -le 12; $i++) {
    $file = Join-Path $episode ('{0:D3}.png' -f $i)
    if ($i -eq 7) {
        [System.IO.File]::WriteAllBytes($file, [System.Text.Encoding]::UTF8.GetBytes('not an image'))
        continue
    }
    New-Strip $file 800 4000 (($i - 1) * 4000) "1-$i"
}
$episode = Join-Path $webtoon '第02話'
New-Item -ItemType Directory -Path $episode | Out-Null
$top = 0
$strips = @(@(800, 3000), @(600, 3000), @(1200, 3000), @(400, 2000), @(800, 20000), @(800, 3000))
for ($i = 0; $i -lt $strips.Count; $i++) {
    New-Strip (Join-Path $episode ('{0:D3}.png' -f ($i + 1))) $strips[$i][0] $strips[$i][1] $top "2-$($i + 1)"
    $top += $strips[$i][1]
}
$episode = Join-Path $webtoon '第03話'
New-Item -ItemType Directory -Path $episode | Out-Null
for ($i = 1; $i -le 2; $i++) {
    New-Strip (Join-Path $episode ('{0:D3}.png' -f $i)) 800 4000 (($i - 1) * 4000) "3-$i"
}

# memory (M18.5), only with -Memory: the extreme cases of the memory
# measurements (tsuzuku-memory-check). The large images by the test image
# tool; 8 solid 7z of 10 pages of 1000-images in each set, by 7-Zip:
# 7z-default with its default compression, 7z-256m with its best and an
# uncompressed header, in which the dictionary is then declared 256 MiB.
if ($Memory) {
    Write-Host 'Writing memory'
    # Not $memory: PowerShell's names ignore case, and that is the switch.
    $memoryFolder = New-Folder 'memory'
    & $tool --memory $memoryFolder | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "tsuzuku-make-test-images could not write the large images (exit code $LASTEXITCODE)"
    }
    if (Test-Path -LiteralPath $sevenZip) {
        $all = @(Get-ChildItem -LiteralPath $pages -Filter '*.jpg' | Sort-Object Name)
        $sets = [ordered]@{ '7z-default' = @('-mx5'); '7z-256m' = @('-mx9', '-mhc=off') }
        foreach ($name in $sets.Keys) {
            $folder = Join-Path $memoryFolder $name
            New-Item -ItemType Directory -Path $folder | Out-Null
            for ($i = 0; $i -lt 8; $i++) {
                $file = Join-Path $folder ('{0:D2}.cb7' -f ($i + 1))
                $files = @($all[($i * 10)..($i * 10 + 9)] | ForEach-Object { $_.FullName })
                & $sevenZip a -t7z '-ms=on' $sets[$name] $file $files | Out-Null
                Assert-Archived $file
                if ($name -eq '7z-256m') {
                    [TsuzukuTest.SevenZip]::SetLzma2Dictionary($file, 32)
                    & $sevenZip t $file | Out-Null
                    Assert-Archived $file
                }
            }
        }
    } else {
        Write-Host '7-Zip is not installed: no 7z archives in memory'
    }
}

Write-Host "Created the test folders in $Path"
Write-Host "Open them with: build\dev\tsuzuku.exe `"$Path`""
Write-Host "Delete them with: powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove"

# Regenerate the rounded branch glyph at each Windows icon size.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$sizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
$navy = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(23,54,90))
$edge = [Drawing.Pen]::new([Drawing.Color]::FromArgb(58,91,127),5)
$pen = [Drawing.Pen]::new([Drawing.Color]::FromArgb(240,246,252),15)
$rect = [Drawing.Drawing2D.GraphicsPath]::new()
$rect.AddArc(3,3,96,96,180,90)
$rect.AddArc(157,3,96,96,270,90)
$rect.AddArc(157,157,96,96,0,90)
$rect.AddArc(3,157,96,96,90,90)
$rect.CloseFigure()
$stream = [IO.MemoryStream]::new()
$out = [IO.BinaryWriter]::new($stream)
$out.Write([byte[]](0,0,1,0,$sizes.Count,0))
$offset = 6 + 16 * $sizes.Count
foreach ($size in $sizes) {
    $bmp = [Drawing.Bitmap]::new($size,$size)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'Half'
    $g.ScaleTransform($size/256,$size/256)
    $g.FillPath($navy,$rect)
    $g.DrawPath($edge,$rect)
    $pen.Width = if ($size -le 24) {18} else {15}
    $g.DrawLine($pen,83,69,83,188)
    $g.DrawBezier($pen,83,166,95,110,173,153,173,77)
    foreach ($point in @(@(83,66),@(83,190),@(173,66))) {
        $g.FillEllipse($navy,($point[0]-20),($point[1]-20),40,40)
        $g.DrawEllipse($pen,($point[0]-20),($point[1]-20),40,40)
    }
    $mem = [IO.MemoryStream]::new()
    $bmp.Save($mem,[Drawing.Imaging.ImageFormat]::Png)
    $dim = $size % 256
    $out.Write([byte[]]($dim,$dim,0,0,1,0,32,0))
    $out.Write([int]$mem.Length)
    $out.Write([int]$offset)
    $pos = $stream.Position
    $stream.Position = $offset
    $out.Write($mem.ToArray())
    $offset += $mem.Length
    $stream.Position = $pos
    $mem.Dispose()
    $g.Dispose()
    $bmp.Dispose()
}
[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'EasyGIT.ico'),$stream.ToArray())
$out.Dispose()
$rect.Dispose()
$pen.Dispose()
$edge.Dispose()
$navy.Dispose()

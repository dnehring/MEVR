# SPDX-License-Identifier: MIT
# The driver's flight display, the artwork of SkycarCockpit.sky's layer 1 (the "Driver recess | flight systems" panel):
# what stays still. The skycar lab's cockpit-handoff-v013\draw_displays.ps1 drew it with its gauges painted in; the owner,
# 2026-12-10: the panel with the skycar's side view goes, and the gauges are live. So this draws the frame, the captions, the
# speed arc's twelve segments unlit and the three bars' empty tracks; the host's shader (src/plugin/SkycarControls.cpp,
# Gauges()) lights the segments, writes the speed and fills the bars, at the coordinates below (1600 x 720 pixels, y down).
#
#   powershell -NoProfile -File tools\cockpit\skycar\flight-display.ps1 -Out <Flight_Display.png>
#   python tools\cockpit\skycar\sky-layer.py <SkycarCockpit.sky> 1 <Flight_Display.png> <out .sky>
param([Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$fontFile = Join-Path $PSScriptRoot '..\..\..\third_party\fonts\Rajdhani-Bold.ttf'
$fontSet = [Drawing.Text.PrivateFontCollection]::new()
if (Test-Path $fontFile) { $fontSet.AddFontFile((Resolve-Path $fontFile).Path) }
$family = if ($fontSet.Families.Length) { $fontSet.Families[0] } else { [Drawing.FontFamily]::new('Arial') }
function Tone($intensity) { [Drawing.Color]::FromArgb($intensity, $intensity, $intensity) }
function Lines($coords, $value = 156, $wide = 2) {
    $pts = [Collections.Generic.List[Drawing.PointF]]::new()
    for ($i = 0; $i -lt $coords.Length; $i += 2) { $pts.Add([Drawing.PointF]::new($coords[$i], $coords[$i + 1])) }
    $pen = [Drawing.Pen]::new((Tone $value), $wide)
    $pen.LineJoin = [Drawing.Drawing2D.LineJoin]::Round
    $canvas.DrawLines($pen, $pts.ToArray())
    $pen.Dispose()
}
function Panel($x, $y, $w, $h, $background = 10, $stroke = 65) {
    $b = [Drawing.SolidBrush]::new((Tone $background))
    $p = [Drawing.Pen]::new((Tone $stroke), 2)
    $canvas.FillRectangle($b, [float]$x, [float]$y, [float]$w, [float]$h)
    $canvas.DrawRectangle($p, [float]$x, [float]$y, [float]$w, [float]$h)
    $b.Dispose()
    $p.Dispose()
}
function Caption($text, $x, $y, $size = 26, $ink = 204) {
    $font = [Drawing.Font]::new($family, [float]$size, [Drawing.FontStyle]::Regular, [Drawing.GraphicsUnit]::Pixel)
    $b = [Drawing.SolidBrush]::new((Tone $ink))
    $canvas.DrawString($text, $font, $b, [float]$x, [float]$y)
    $b.Dispose()
    $font.Dispose()
}
function Arc($x, $y, $diameter, $start, $sweep, $intensity = 200, $wide = 3) {
    $pen = [Drawing.Pen]::new((Tone $intensity), $wide)
    $canvas.DrawArc($pen, [float]$x, [float]$y, [float]$diameter, [float]$diameter, [float]$start, [float]$sweep)
    $pen.Dispose()
}
function Track($label, $x, $y, $width) {
    # The bar's empty track; the shader fills it from x (its left edge) at y + 28, 9 pixels high, `width` long.
    Caption $label $x $y 23 183
    Panel $x ($y + 28) $width 9 13 55
}
function DrawOutline($center, $rx, $ry, $bottom, $level) {
    $points = [Collections.Generic.List[float]]::new()
    for ($i = 0; $i -le 90; $i++) {
        $a = [Math]::PI * (1 - $i / 90)
        $points.Add($center + $rx * [Math]::Cos($a))
        $points.Add($bottom - $ry * [Math]::Sin($a))
    }
    Lines $points.ToArray() $level 3
}

$image = [Drawing.Bitmap]::new(1600, 720)
$canvas = [Drawing.Graphics]::FromImage($image)
$canvas.Clear([Drawing.Color]::Black)
$canvas.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
$canvas.TextRenderingHint = [Drawing.Text.TextRenderingHint]::AntiAliasGridFit

DrawOutline 805 684 596 671 100
DrawOutline 805 653 574 658 32
Lines @(149, 670, 424, 670, 512, 613, 1055, 613, 1138, 665, 1460, 665) 145 4
Lines @(150, 686, 385, 686) 214 6
Lines @(1202, 686, 1449, 686) 214 6

# The speed cluster and the bars sit in the arch's lower corners: the hub's sleeve hides its middle from the driver's eye
# (tools/cockpit/skycar/blender/project_display.py finds where they must go; the owner, 2026-12-10: ALTITUDE ran into the hub).
# The shader (SkycarControls.cpp, Gauges()) uses the same places: change both together.
$cx = 325; $cy = 599; $bx = 1227; $by = 445
# Speed: the arc round ($cx, $cy); its twelve segments (radius 100, 11 wide, from 189 degrees every 13, each 10 long,
# clockwise from +x with y down) unlit here; the shader lights the first n and writes the number inside the arc, three
# 18 x 32 digits from ($cx - 34, $cy - 62), 25 apart.
Caption 'FLIGHT' ($cx - 83) ($cy - 157) 27 207
Arc ($cx - 134) ($cy - 133) 266 185 167 121 3
Arc ($cx - 115) ($cy - 115) 229 188 161 102 2
for ($i = 0; $i -lt 12; $i++) { Arc ($cx - 100) ($cy - 100) 200 (189 + 13 * $i) 10 94 11 }
Caption 'SPD' ($cx - 25) ($cy - 6) 25 211

# The bars' tracks: from x $bx at y $by, $by + 62 and $by + 124, 9 high (the shader's Bar() calls).
Track 'THRUST' $bx ($by - 28) 167
Track 'ATTITUDE' $bx ($by + 34) 151
Track 'ALTITUDE' $bx ($by + 96) 150

$canvas.Dispose()
$image.Save($Out, [Drawing.Imaging.ImageFormat]::Png)
$image.Dispose()
$fontSet.Dispose()
Write-Output "flight display: $Out (1600 x 720; no skycar panel, gauges unlit)"

# SPDX-License-Identifier: MIT
param(
    [Parameter(Mandatory)][string]$EyeReadback,
    [ValidateRange(55, 300)][double]$Distance = 145,
    [ValidateRange(15, 65)][int]$FieldOfView = 38
)

$ErrorActionPreference = 'Stop'
$number = '[-+]?[0-9]+(?:\.[0-9]+)?'
$pair = [regex]::Match($EyeReadback, "yaw=(?<yaw>-?[0-9]+) left=\((?<lx>$number) (?<ly>$number) (?<lz>$number)\) right=\((?<rx>$number) (?<ry>$number) (?<rz>$number)\)")
if (!$pair.Success) { throw 'The staged actor did not report a posed eye pair' }

$values = @{}
foreach ($name in 'yaw','lx','ly','lz','rx','ry','rz') {
    $values[$name] = [double]::Parse($pair.Groups[$name].Value, [Globalization.CultureInfo]::InvariantCulture)
}
$dx = $values.rx - $values.lx
$dy = $values.ry - $values.ly
$span = [math]::Sqrt($dx*$dx + $dy*$dy)
if ($span -lt 2 -or $span -gt 12) { throw 'The posed eye spacing is outside the human portrait range' }

# Put the camera perpendicular to the posed eye line. The body yaw chooses the front of that line.
$forwardX = $dy / $span
$forwardY = -$dx / $span
$bodyYaw = $values.yaw * 2 * [math]::PI / 65536
if ($forwardX * [math]::Cos($bodyYaw) + $forwardY * [math]::Sin($bodyYaw) -lt 0) {
    $forwardX = -$forwardX
    $forwardY = -$forwardY
}
$eye = @((($values.lx+$values.rx)/2), (($values.ly+$values.ry)/2), (($values.lz+$values.rz)/2))
$camera = @([int][math]::Round($eye[0] + $Distance*$forwardX),
            [int][math]::Round($eye[1] + $Distance*$forwardY), [int][math]::Round($eye[2]))
$yaw = [int][math]::Round([math]::Atan2($eye[1]-$camera[1], $eye[0]-$camera[0]) * 65536 / (2*[math]::PI)) -band 65535

[pscustomobject]@{
    Location = $camera
    EyeCenter = $eye
    Yaw = $yaw
    Pitch = 0
    Roll = 0
    FieldOfView = $FieldOfView
}

param(
	[Parameter(Mandatory)][string]$Exe,
	[Parameter(Mandatory)][string]$Bin
)

$ErrorActionPreference = 'Stop'
$run = Join-Path $env:TEMP ('ctr-tiger-' + [guid]::NewGuid().ToString('N'))
$shots = Join-Path $run 'shots'
$null = & "$PSScriptRoot/devrun.ps1" -Exe $Exe -Bin $Bin -Track -1 -Frames 2960 `
	-From 2947 -Every 65 -RunDir $run -Out $shots `
	-Env @{CTR_DEV_RACE=4; CTR_DEV_MODE='tt'; CTR_DEV_WARP='-9411,-78,1230,871'; CTR_DEV_CAMERA='-9615,50,1176,1948,-1177,-14'} `
	-Config @{render_scale=2; increase_draw_distance='true'; 'State.camera_far'='true'; 'Archipelago.update_check'='false'}

Add-Type -AssemblyName System.Drawing
$frame = [System.Drawing.Bitmap]::new((Join-Path $shots 'f002947.png'))
try {
	if ($frame.Width -ne 1024 -or $frame.Height -ne 432) {
		throw "Unexpected render dimensions in $shots"
	}

	# These points cross the diagonal on the blue pillar in the F7 replay.
	$points = @(@(467,157), @(473,151), @(478,144), @(490,131), @(498,115), @(502,111), @(511,101))
	$blue = 0
	foreach ($point in $points) {
		$pixel = $frame.GetPixel($point[0], $point[1])
		$blue += [int]($pixel.B -gt $pixel.G + 8 -and $pixel.G -gt $pixel.R + 8)
	}
	if ($blue -lt 6) {
		throw "Sloped floor geometry covers the pillar ($blue of $($points.Count) points blue) in $shots"
	}
	"Tiger Temple pillar passed ($blue of $($points.Count) points blue) in $shots"
}
finally {
	$frame.Dispose()
}

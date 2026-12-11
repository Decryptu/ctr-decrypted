param(
	[Parameter(Mandatory)][string]$Exe,
	[Parameter(Mandatory)][string]$Bin
)

$ErrorActionPreference = 'Stop'
$run = Join-Path $env:TEMP ('ctr-ice-' + [guid]::NewGuid().ToString('N'))
$shots = Join-Path $run 'shots'
$null = & "$PSScriptRoot/devrun.ps1" -Exe $Exe -Bin $Bin -Track -1 -Frames 3410 `
	-From 3405 -Every 65 -RunDir $run -Out $shots `
	-Env @{CTR_DEV_RACE=2; CTR_DEV_AUTOPILOT=1} `
	-Config @{render_scale=2; 'Archipelago.update_check'='false'}

Add-Type -AssemblyName System.Drawing
$frame = [System.Drawing.Bitmap]::new((Join-Path $shots 'f003405.png'))
try {
	if ($frame.Width -ne 1024 -or $frame.Height -ne 432) {
		throw "Unexpected render dimensions in $shots"
	}

	# Front face of the left crate and its image beneath the ice.
	$orange = 0
	$reflection = 0
	for ($y = 243; $y -le 250; $y++) {
		for ($x = 160; $x -le 193; $x++) {
			$face = $frame.GetPixel($x, $y)
			$mirror = $frame.GetPixel($x, $y + 27)
			$orange += [int]($face.R -gt $face.B + 80)
			$reflection += [int]($mirror.R -gt 150 -and $mirror.B -gt 110)
		}
	}
	if ($orange -lt 240 -or $reflection -lt 180) {
		throw "Crate face or reflection has the wrong tint ($orange orange, $reflection reflected) in $shots"
	}
	"Blizzard Bluff crate and reflection passed ($orange orange, $reflection reflected) in $shots"
}
finally {
	$frame.Dispose()
}

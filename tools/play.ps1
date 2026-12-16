# Plays the game off screen by a list of keys (see AlPlay.h): ./tools/play.ps1 -Keys "hold;W|wait;2|let;W|shot;a" -Start bassin
# Pictures: Saved/Play/<name>.png
param([string]$Keys, [string]$Start = 'bassin', [int]$Width = 1600, [int]$Height = 900, [string]$Extra = '', [int]$Timeout = 1800, [switch]$Sound)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/engine.ps1"
$log = Join-Path $repo 'Saved/Logs/play.txt'
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
$arguments = @("`"$project`"", '-game', '-RenderOffScreen', '-ForceRes', "-ResX=$Width", "-ResY=$Height", '-nosplash', '-unattended', '-DisablePython', $(if ($Sound) { '-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0' } # a window nobody looks at is mute otherwise
		 else { '-nosound' }),
	"-alplay=$Keys", "-alstart=$Start", "-ABSLOG=`"$log`"") + $engineArgs + ($Extra -split ' ' | Where-Object { $_ })
$process = Start-Process -FilePath "$engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $arguments -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit($Timeout * 1000)) { Stop-Process -Id $process.Id -Force; Write-Output "Timed out after $Timeout s" }
Select-String -Path $log -Pattern 'AlPlay|LogScript|Failed to compile|\(Node |error X|\.ush\(|Fatal error|Assertion failed|Ensure condition failed|Out of video memory|LogAfterlight' |
	ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' } | Select-Object -Unique -First 40 | ForEach-Object { $_.Substring(0, [Math]::Min(300, $_.Length)) }

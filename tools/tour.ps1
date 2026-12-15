# Runs the game off screen and takes a picture of each chapter: ./tools/tour.ps1 -Stops marees,iris [-Wait 6]
# "all" visits every chapter. Pictures: Saved/Tour/<chapter>.png
param([string]$Stops = 'all', [double]$Wait = 6, [int]$Width = 1600, [int]$Height = 900, [string]$Extra = '', [int]$Timeout = 1800)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/engine.ps1"
$log = Join-Path $repo 'Saved/Logs/tour.txt'
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
$arguments = @("`"$project`"", '-game', '-RenderOffScreen', '-ForceRes', "-ResX=$Width", "-ResY=$Height", '-nosplash', '-unattended', '-nosound', '-DisablePython',
	"-altour=$Stops", "-alwait=$Wait", "-ABSLOG=`"$log`"") + $engineArgs + ($Extra -split ' ' | Where-Object { $_ })
$process = Start-Process -FilePath "$engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $arguments -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit($Timeout * 1000)) { Stop-Process -Id $process.Id -Force; Write-Output "Timed out after $Timeout s" }
Select-String -Path $log -Pattern 'AlTour|Failed to compile|\(Node |error X|\.ush\(|Fatal error|Assertion failed|Ensure condition failed|Out of video memory|LogAfterlight' |
	ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' } | Select-Object -Unique -First 40 | ForEach-Object { $_.Substring(0, [Math]::Min(300, $_.Length)) }

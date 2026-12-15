# Compiles the project. ./tools/build.ps1 [-Target Afterlight] [-Configuration Shipping]
param([string]$Target = 'AfterlightEditor', [string]$Configuration = 'Development')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/engine.ps1"
& "$engine\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Configuration "-Project=$project" -WaitMutex -NoHotReloadFromIDE
exit $LASTEXITCODE

# Packages the game into Packaged/Windows. ./tools/package.ps1 [-Configuration Shipping]
param([string]$Configuration = 'Development')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/engine.ps1"
& "$engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 "-clientconfig=$Configuration" -build -cook -stage -pak -iostore -compressed `
	-archive "-archivedirectory=$(Join-Path $repo 'Packaged')" -utf8output -unattended -nodebuginfo "-AdditionalCookerOptions=$engineArgs"
exit $LASTEXITCODE

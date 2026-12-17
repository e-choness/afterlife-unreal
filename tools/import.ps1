# -Named imports only the meshes whose names contain it.
# -Cut imports only the meshes with leaves, nets and other cut-outs.
# -Moving imports only the meshes of things that move and of glass and falling water.
# Runs the importer: ./tools/import.ps1 -Steps textures,masters,materials,meshes,cloth,world,level [-Only hall]
param([string]$Steps = 'textures,masters,materials,meshes,cloth,world,level', [string]$Only = '', [string]$Source = '', [switch]$Moving, [string]$Named = '', [switch]$Cut)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/engine.ps1"
if (-not $Source) { $Source = Join-Path $repo '.work' }
$log = Join-Path $repo 'Saved/Logs/import.txt'
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
& "$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project -run=AlImport "-steps=$Steps" "-only=$Only" "-source=$Source" $(if ($Moving) { "-moving" }) $(if ($Cut) { "-cut" }) $(if ($Named) { "-named=$Named" }) -AllowCommandletRendering -unattended -nosplash -DisablePython -stdout -FullStdOutLogOutput @engineArgs *> $log
$code = $LASTEXITCODE
Select-String -Path $log -Pattern 'LogAlImport|Error:|Fatal|Assertion|\.ush\(' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(700, $_.Line.Length)) } | Select-Object -Unique -Last 60
Write-Output "exit $code"
exit $code

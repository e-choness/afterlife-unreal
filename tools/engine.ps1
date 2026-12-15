# Dot-sourced by every script that starts Unreal. Everything the engine writes besides the project (derived data,
# temporary files, shader work) goes to .cache in this folder, never to C.
$repo = (Resolve-Path "$PSScriptRoot/..").Path
$project = Join-Path $repo 'Afterlight.uproject'
$engine = if ($env:UE_ROOT) { $env:UE_ROOT } else { 'D:\Program Files\Epic Games\UE_5.9' }
if (-not (Test-Path "$engine\Engine\Binaries\Win64\UnrealEditor.exe")) { throw "No Unreal Engine at $engine" }
$engineCache = Join-Path $repo '.cache'
foreach ($folder in 'Zen\Data', 'DerivedDataCache', 'ShaderWorkingDir', 'Temp', 'UnrealBuildAccelerator') { New-Item -ItemType Directory -Force (Join-Path $engineCache $folder) | Out-Null }
$env:TEMP = Join-Path $engineCache 'Temp'
$env:TMP = $env:TEMP
[Environment]::SetEnvironmentVariable('UE-ZenDataPath', (Join-Path $engineCache 'Zen\Data'), 'Process')
[Environment]::SetEnvironmentVariable('UE-LocalDataCachePath', (Join-Path $engineCache 'DerivedDataCache'), 'Process')
$env:UBA_ROOT = Join-Path $engineCache 'UnrealBuildAccelerator'
$engineArgs = @("-ShaderWorkingDir=$((Join-Path $engineCache 'ShaderWorkingDir') -replace '\\', '/')")

[CmdletBinding()]
param(
    [string]$OutputPath = (Join-Path $PSScriptRoot '..\release'),
    [string]$ViseSdkPath = $env:VISE_SDK_INCLUDE_DIR,
    [switch]$SkipNative,
    [switch]$TestNative,
    # Optional: a VISE source tree with a built vise_mod_test enables the runtime and end-to-end tests.
    [string]$ViseSource,
    [string]$ViseBuild,
    [string]$ViseLuauPlugin,
    # Only read: its mods' config files are copied into a scratch folder for the end-to-end test.
    [string[]]$RunnerRoot
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$sourceRoot = Join-Path $projectRoot 'src\scripts'
$resolvedOutput = [System.IO.Path]::GetFullPath($OutputPath)
$manifest = Join-Path $projectRoot 'vmod.json'
$null = & (Join-Path $PSScriptRoot 'vmod.ps1') -Manifest $manifest

if (-not $ViseSdkPath) {
    $siblingSdk = Join-Path (Split-Path $projectRoot -Parent) 'VISE\sdk\include'
    if (Test-Path -LiteralPath (Join-Path $siblingSdk 'vise.h') -PathType Leaf) {
        $ViseSdkPath = $siblingSdk
    }
}

if (-not $resolvedOutput.StartsWith($projectRoot + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "OutputPath must be a child directory inside the project."
}
foreach ($reserved in @('src', 'scripts', 'tests', 'docs', 'build')) {
    $path = Join-Path $projectRoot $reserved
    if ($resolvedOutput.Equals($path, [System.StringComparison]::OrdinalIgnoreCase) -or
        $resolvedOutput.StartsWith($path + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "OutputPath must not point inside $path."
    }
}
if (-not $SkipNative -and -not $ViseSdkPath) {
    throw 'Native VISE Menu scanner needs the VISE SDK: set VISE_SDK_INCLUDE_DIR, pass -ViseSdkPath, or use -SkipNative for a script-only build.'
}
if ($SkipNative -and $TestNative) {
    throw '-TestNative cannot be combined with -SkipNative.'
}

# Built and tested beside the release folder first: whatever watches that folder never sees a
# half-finished or failing build.
$finalOutput = $resolvedOutput
$workRoot = Join-Path $projectRoot 'build'
$resolvedOutput = Join-Path $workRoot 'payload'
if (Test-Path -LiteralPath $resolvedOutput) {
    Remove-Item -LiteralPath $resolvedOutput -Recurse -Force
}

$pluginDir = Join-Path $resolvedOutput 'plugins'
New-Item -ItemType Directory -Path $pluginDir -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $projectRoot 'src\config\UniversalSettings.ini') -Destination $pluginDir

if (-not $SkipNative) {
    & (Join-Path $PSScriptRoot 'build-native.ps1') -ViseSdkPath $ViseSdkPath -OutputPath $pluginDir -WorkPath (Join-Path $workRoot 'native') -Test:$TestNative -ViseSource $ViseSource -ViseBuild $ViseBuild -ViseLuauPlugin $ViseLuauPlugin -RunnerRoot $RunnerRoot
}
if ($ViseBuild) {
    $runner = Join-Path $ViseBuild 'hosts\mod-test\Release\vise-mod-test.exe'
    & $runner $sourceRoot --tests (Join-Path $projectRoot 'tests\runtime') --lib (Join-Path $ViseSource 'scripts\lib') --natives (Join-Path $ViseSource 'profiles\natives.1.0.2.1.json') --plugin $ViseLuauPlugin
    if ($LASTEXITCODE -ne 0) { throw "Runtime tests failed ($LASTEXITCODE)." }
}

$scriptsOutput = Join-Path $resolvedOutput 'scripts'
New-Item -ItemType Directory -Path $scriptsOutput -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $sourceRoot 'universal_settings.luau') -Destination $scriptsOutput
Copy-Item -LiteralPath (Join-Path $sourceRoot 'lib') -Destination $scriptsOutput -Recurse
Copy-Item -LiteralPath (Join-Path $projectRoot 'LICENSE') -Destination $resolvedOutput

$requiredFiles = @(
    (Join-Path $resolvedOutput 'LICENSE'),
    (Join-Path $pluginDir 'UniversalSettings.ini'),
    (Join-Path $scriptsOutput 'universal_settings.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_registry.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_batches.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_vise_menu.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_storage.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_native.luau'),
    (Join-Path $scriptsOutput 'lib\universal_settings_hubs.luau')
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Build output is missing $file"
    }
}

if ($SkipNative) {
    $existingPlugin = Join-Path $finalOutput 'plugins\UniversalSettings.asi'
    if (-not (Test-Path -LiteralPath $existingPlugin -PathType Leaf)) {
        $existingPlugin = Join-Path $finalOutput 'plugins\universal_settings_bridge.asi'
    }
    if (Test-Path -LiteralPath $existingPlugin -PathType Leaf) {
        Copy-Item -LiteralPath $existingPlugin -Destination (Join-Path $pluginDir 'UniversalSettings.asi') -Force
    }
}
$null = & (Join-Path $PSScriptRoot 'vmod.ps1') -Manifest $manifest -Payload $resolvedOutput -Write

New-Item -ItemType Directory -Path $finalOutput -Force | Out-Null
$payload = @(Get-ChildItem -LiteralPath $resolvedOutput -Recurse -File)
$names = @($payload | ForEach-Object { $_.FullName.Substring($resolvedOutput.Length + 1) })
foreach ($name in $names) {
    $from = Join-Path $resolvedOutput $name
    $to = Join-Path $finalOutput $name
    if ((Test-Path -LiteralPath $to) -and (Get-FileHash -LiteralPath $from).Hash -eq (Get-FileHash -LiteralPath $to).Hash) { continue }
    New-Item -ItemType Directory -Path (Split-Path $to -Parent) -Force | Out-Null
    Copy-Item -LiteralPath $from -Destination $to -Force
}
if (-not $SkipNative) {
    foreach ($file in Get-ChildItem -LiteralPath $finalOutput -Recurse -File) {
        if ($names -notcontains $file.FullName.Substring($finalOutput.Length + 1)) { Remove-Item -LiteralPath $file.FullName -Force }
    }
}

Write-Host "Built Universal Settings payload at $finalOutput"

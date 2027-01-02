[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$ViseSdkPath,
    [Parameter(Mandatory = $true)][string]$OutputPath,
    [Parameter(Mandatory = $true)][string]$WorkPath,
    [switch]$Test,
    # VISE source tree and its build tree; both are needed only for the end-to-end test.
    [string]$ViseSource,
    [string]$ViseBuild,
    [string]$ViseLuauPlugin,
    [string[]]$RunnerRoot
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$ViseSdkPath = [System.IO.Path]::GetFullPath($ViseSdkPath)
$header = Join-Path $ViseSdkPath 'vise.h'
if (-not (Test-Path -LiteralPath $header -PathType Leaf)) {
    throw "VISE SDK header not found at $header"
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'Visual Studio Build Tools were not found (vswhere.exe is missing).'
}
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) {
    throw 'Visual Studio C++ Build Tools were not found.'
}
$msvc = Get-ChildItem -LiteralPath (Join-Path $installation 'VC\Tools\MSVC') -Directory |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $msvc) { throw 'Visual Studio C++ toolset was not found.' }
$compiler = Join-Path $msvc.FullName 'bin\Hostx64\x64\cl.exe'
$kits = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue).KitsRoot10
if (-not $kits) { $kits = 'C:\Program Files (x86)\Windows Kits\10' }
$sdk = Get-ChildItem -LiteralPath (Join-Path $kits 'Include') -Directory |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $sdk) { throw 'Windows SDK headers were not found.' }
$includes = @(
    (Join-Path $msvc.FullName 'include'),
    (Join-Path $sdk.FullName 'ucrt'),
    (Join-Path $sdk.FullName 'um'),
    (Join-Path $sdk.FullName 'shared')
)
$libraries = @(
    (Join-Path $msvc.FullName 'lib\x64'),
    (Join-Path $kits "Lib\$($sdk.Name)\ucrt\x64"),
    (Join-Path $kits "Lib\$($sdk.Name)\um\x64")
)
$work = [System.IO.Path]::GetFullPath($WorkPath)
New-Item -ItemType Directory -Path $work -Force | Out-Null
$manifest = & (Join-Path $PSScriptRoot 'vmod.ps1') -Manifest (Join-Path $projectRoot 'vmod.json')
$escape = { param([string]$value) $value.Replace('\', '\\').Replace('"', '\"') }
$header = @(
    '#pragma once',
    ('#define US_VERSION "' + (& $escape $manifest.version) + '"'),
    ('#define US_AUTHOR "' + (& $escape $manifest.author) + '"')
) -join "`n"
[IO.File]::WriteAllText((Join-Path $work 'vmod.generated.hpp'), $header + "`n", (New-Object Text.UTF8Encoding($false)))

$config = [IO.File]::ReadAllText((Join-Path $projectRoot 'src\config\UniversalSettings.ini')).Replace("`r`n", "`n")
$configHeader = '#pragma once' + "`n" + 'namespace universal::config { inline constexpr const char* template_text = R"us_config(' + $config + ')us_config"; }' + "`n"
[IO.File]::WriteAllText((Join-Path $work 'config.generated.hpp'), $configHeader, (New-Object Text.UTF8Encoding($false)))

# The adapters are compiled in: mod managers keep an existing .ini, so a shipped one would go stale.
$generated = New-Object System.Text.StringBuilder
[void]$generated.AppendLine('#pragma once')
[void]$generated.AppendLine('namespace universal::ini { inline constexpr const char* embedded[] = {')
foreach ($adapter in Get-ChildItem -LiteralPath (Join-Path $projectRoot 'src\adapters') -Filter '*.ini' | Sort-Object Name) {
    $text = [System.IO.File]::ReadAllText($adapter.FullName).Replace("`r`n", "`n")
    # One string literal holds about 16,000 characters at most; neighbours are joined.
    for ($at = 0; $at -lt $text.Length; $at += 12000) {
        [void]$generated.AppendLine('R"us_adapter(' + $text.Substring($at, [Math]::Min(12000, $text.Length - $at)) + ')us_adapter"')
    }
    [void]$generated.AppendLine(',')
}
[void]$generated.AppendLine('}; }')
[System.IO.File]::WriteAllText((Join-Path $work 'adapters.generated.hpp'), $generated.ToString(), (New-Object System.Text.UTF8Encoding($false)))

$gameUi = [System.IO.Path]::GetFullPath((Join-Path $ViseSdkPath '..\..\core\include'))
if (-not (Test-Path -LiteralPath (Join-Path $gameUi 'vise\game_ui.hpp') -PathType Leaf)) {
    throw "-ViseSdkPath must be sdk\include inside a VISE 1.2.0 or newer source tree (core\include\vise\game_ui.hpp is missing)."
}
$common = @('/nologo', '/std:c++20', '/O2', '/W4', '/WX', '/EHsc', '/utf-8', "/I$ViseSdkPath", "/I$work", "/I$gameUi")
foreach ($path in $includes) { $common += "/I$path" }
$link = @('/link', '/INCREMENTAL:NO', 'version.lib')
foreach ($path in $libraries) { $link += "/LIBPATH:$path" }

$output = [System.IO.Path]::GetFullPath($OutputPath)
New-Item -ItemType Directory -Path $output -Force | Out-Null
$source = Join-Path $projectRoot 'src\native\launcher.cpp'
$plugin = Join-Path $output 'UniversalSettings.asi'
$object = Join-Path $work 'UniversalSettings.obj'
$implib = Join-Path $work 'UniversalSettings.lib'
& $compiler @common '/MT' '/LD' $source "/Fe:$plugin" "/Fo:$object" @link "/IMPLIB:$implib"
if ($LASTEXITCODE -ne 0) { throw "Native launcher compilation failed ($LASTEXITCODE)." }
if (-not (Test-Path -LiteralPath $plugin -PathType Leaf)) { throw "Native output is missing: $plugin" }

if ($Test) {
    $testSource = Join-Path $projectRoot 'tests\native.spec.cpp'
    $testExe = Join-Path $work 'native.spec.exe'
    $testObject = Join-Path $work 'native.spec.obj'
    & $compiler @common '/MT' $testSource "/Fe:$testExe" "/Fo:$testObject" @link
    if ($LASTEXITCODE -ne 0) { throw "Native test compilation failed ($LASTEXITCODE)." }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "Native launcher tests failed ($LASTEXITCODE)." }
}

if ($ViseBuild) {
    if (-not $ViseSource -or -not $ViseLuauPlugin -or -not $RunnerRoot) {
        throw 'The end-to-end test also needs -ViseSource, -ViseLuauPlugin and -RunnerRoot.'
    }
    $core = Join-Path $ViseBuild 'core\Release\vise_offline_core.lib'
    if (-not (Test-Path -LiteralPath $core -PathType Leaf)) { throw "VISE offline core not found at $core" }
    $e2eExe = Join-Path $work 'e2e.spec.exe'
    $e2eObject = Join-Path $work 'e2e.spec.obj'
    $extra = @("/I$(Join-Path $ViseSource 'core\include')")
    $compat = Join-Path $ViseBuild 'compat\Release\vise_compat_common.lib'
    & $compiler @common '/MT' @extra (Join-Path $projectRoot 'tests\e2e.spec.cpp') $core $compat "/Fe:$e2eExe" "/Fo:$e2eObject" @link 'windowscodecs.lib' 'ole32.lib' 'oleaut32.lib' 'uuid.lib' 'ws2_32.lib' 'gdi32.lib' 'user32.lib' 'advapi32.lib' 'shell32.lib'
    if ($LASTEXITCODE -ne 0) { throw "End-to-end test compilation failed ($LASTEXITCODE)." }
    foreach ($runner in $RunnerRoot) {
        Write-Host "End-to-end test with the mods in $runner"
        & $e2eExe $ViseLuauPlugin $plugin (Join-Path $projectRoot 'src\scripts') $runner (Join-Path $work 'e2e')
        if ($LASTEXITCODE -ne 0) { throw "End-to-end test failed ($LASTEXITCODE)." }
    }
}

Write-Host "Built the native bridge at $plugin"

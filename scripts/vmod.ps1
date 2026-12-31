[CmdletBinding()]
param(
    [string]$Manifest = (Join-Path $PSScriptRoot '..\vmod.json'),
    [string]$Payload,
    [switch]$Write,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'

function Read-Manifest([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 239 -and $bytes[1] -eq 187 -and $bytes[2] -eq 191) {
        throw "$Path must be UTF-8 without a BOM."
    }
    $text = [Text.Encoding]::UTF8.GetString($bytes)
    if ($text.Contains([char]0)) { throw "$Path contains a NUL character." }
    $data = $text | ConvertFrom-Json
    $allowed = @('schema', 'id', 'name', 'version', 'author', 'min_vise_version', 'depends', 'files')
    foreach ($key in $data.PSObject.Properties.Name) {
        if ($allowed -notcontains $key) { throw "Unknown vmod field: $key" }
    }
    if ($data.schema -cne 'vise.vmod.v1') { throw 'vmod schema must be vise.vmod.v1.' }
    if ($data.id -cnotmatch '^[a-z0-9]+(-[a-z0-9]+)*$' -or $data.id.Length -gt 64) { throw 'Invalid vmod id.' }
    foreach ($key in @('name', 'author')) {
        $value = $data.$key
        if ($value -isnot [string] -or $value.Length -lt 1 -or $value.Length -gt 120 -or $value.Trim() -cne $value -or $value -match '[\x00-\x1f\x7f]') {
            throw "Invalid vmod $key."
        }
    }
    foreach ($key in @('version', 'min_vise_version')) {
        $value = $data.$key
        if ($value -isnot [string] -or $value -cnotmatch '^[0-9]{1,8}(\.[0-9]{1,8}){1,3}$') { throw "Invalid vmod $key." }
    }
    if ($null -ne $data.depends) {
        if ($data.depends -isnot [array] -or @($data.depends).Count -gt 32) { throw 'Invalid vmod depends.' }
        $seen = @{}
        foreach ($id in $data.depends) {
            if ($id -isnot [string] -or $id -cnotmatch '^[a-z0-9]+(-[a-z0-9]+)*$' -or $id.Length -gt 64 -or $id -ceq $data.id -or $seen.ContainsKey($id)) {
                throw "Invalid or duplicate vmod dependency: $id"
            }
            $seen[$id] = $true
        }
    }
    return $data
}

function Hashes([string]$Root) {
    $rootPath = (Resolve-Path -LiteralPath $Root).Path
    $files = [ordered]@{}
    foreach ($file in Get-ChildItem -LiteralPath $rootPath -Recurse -File | Sort-Object FullName) {
        $rel = $file.FullName.Substring($rootPath.Length + 1).Replace('\', '/')
        if ($rel -ceq 'vmod.json') { continue }
        if ($rel -match '(^|/)\.\.?(/|$)' -or $rel -match '[\x00-\x1f\x7f:*?"<>|]') { throw "Unsafe vmod payload: $rel" }
        $files[$rel] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    if (!$files.Count) { throw 'A vmod needs at least one payload file.' }
    return $files
}

if ($Write -and $Check) { throw 'Use either -Write or -Check.' }
$source = Read-Manifest $Manifest
if (-not $Payload) { return $source }

$actual = Hashes $Payload
if ($Write) {
    $document = [ordered]@{
        schema = $source.schema
        id = $source.id
        name = $source.name
        version = $source.version
        author = $source.author
        min_vise_version = $source.min_vise_version
        depends = @($source.depends)
        files = $actual
    }
    $output = Join-Path $Payload 'vmod.json'
    $json = (ConvertTo-Json -InputObject $document -Depth 10) + "`n"
    $json = [regex]::Replace($json, '(?s)"depends":\s*\[\s*\]', '"depends": []')
    [IO.File]::WriteAllText($output, $json, (New-Object Text.UTF8Encoding($false)))
} elseif ($Check) {
    $output = Join-Path $Payload 'vmod.json'
    $packaged = Read-Manifest $output
    foreach ($key in @('schema', 'id', 'name', 'version', 'author', 'min_vise_version')) {
        if ($packaged.$key -cne $source.$key) { throw "Packaged vmod $key differs from source." }
    }
    if ((ConvertTo-Json -InputObject @($packaged.depends) -Compress) -cne (ConvertTo-Json -InputObject @($source.depends) -Compress)) {
        throw 'Packaged vmod dependencies differ from source.'
    }
    $declared = $packaged.files.PSObject.Properties
    if (@($declared).Count -ne $actual.Count) { throw 'Packaged vmod payload count differs from the release.' }
    foreach ($key in $actual.Keys) {
        if ($packaged.files.$key -cne $actual[$key]) { throw "Packaged vmod hash differs for $key." }
    }
}
return $source

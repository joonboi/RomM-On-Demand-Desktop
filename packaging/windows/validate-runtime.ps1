param(
    [Parameter(Mandatory = $true)][string]$Directory,
    [Parameter(Mandatory = $true)][ValidateSet('amd64', 'arm64')][string]$Architecture
)
$ErrorActionPreference = 'Stop'
$expected = @{ amd64 = 0x8664; arm64 = 0xAA64 }[$Architecture]
$root = (Resolve-Path $Directory).Path
$files = Get-ChildItem $root -Recurse -File | Where-Object { $_.Extension -in '.exe', '.dll' }
if (-not (Test-Path "$root\romm-on-demand-desktop.exe") -or
    -not (Test-Path "$root\platforms\qwindows.dll") -or (Test-Path "$root\sqldrivers")) {
    throw 'Missing Windows binary or platform plugin, or unexpected SQL drivers.'
}
foreach ($file in $files) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($file.FullName))
    try {
        if ($reader.ReadUInt16() -ne 0x5A4D) { throw "$file is missing its DOS header." }
        $reader.BaseStream.Position = 0x3C
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne $expected) {
            throw "$file does not contain native $Architecture code."
        }
    } finally {
        $reader.Dispose()
    }
    $dependencies = & dumpbin /nologo /dependents $file.FullName
    if ($LASTEXITCODE -ne 0) { throw "dumpbin failed for $file." }
    foreach ($line in $dependencies) {
        if ($line -notmatch '^\s+([\w.-]+\.dll)\s*$') { continue }
        $name = $Matches[1]
        if ($name -match '^(api-ms-|ext-ms-|msvcp140|vcruntime140|concrt140|vcomp140|winfsp-(x64|a64)\.dll$)') { continue }
        if ((Test-Path (Join-Path $root $name)) -or (Test-Path "$env:SystemRoot\System32\$name")) { continue }
        throw "Unresolved import $name in $file."
    }
}

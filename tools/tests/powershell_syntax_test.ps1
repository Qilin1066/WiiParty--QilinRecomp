# Parse our launchers on every machine with PowerShell, without game files.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
foreach ($relative in @("tools/build-party.ps1", "tools/player-kit/android-builder/build.ps1")) {
    $tokens = $null
    $parseErrors = $null
    $null = [System.Management.Automation.Language.Parser]::ParseFile(
        (Join-Path $root $relative), [ref]$tokens, [ref]$parseErrors)
    if ($parseErrors.Count) {
        throw "${relative}: $($parseErrors | Out-String)"
    }
    Write-Host "Parsed $relative"
}

# build-party.ps1's own helpers, taken from its parsed text and run here (without starting a build).
$ast = [System.Management.Automation.Language.Parser]::ParseFile(
    (Join-Path $root "tools/build-party.ps1"), [ref]$null, [ref]$null)
foreach ($name in @("Test-Disc", "Get-DiscId", "Format-Argument")) {
    $definition = $ast.Find({ param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq $name }, $true)
    if (-not $definition) { throw "build-party.ps1 has no function $name" }
    . ([ScriptBlock]::Create($definition.Extent.Text))
}
# A disc at a drive's root keeps its backslash: "E:\" alone would end in an escaped quote.
$cases = @(
    @('E:\', '"E:\\"'),
    @('D:\Wii Party', '"D:\Wii Party"'),
    @('C:\a b\\', '"C:\a b\\\\"')
)
foreach ($case in $cases) {
    $quoted = Format-Argument $case[0]
    if ($quoted -ne $case[1]) { throw "Format-Argument '$($case[0])' gave $quoted, not $($case[1])" }
}
# A disc folder whose name is a wildcard pattern to PowerShell ("[SUPE01]") is still found.
$scratch = Join-Path ([System.IO.Path]::GetTempPath()) ("party-ps-test-" + [guid]::NewGuid())
$disc = Join-Path $scratch "Wii Party [SUPE01]"
try {
    foreach ($d in @("files", "sys")) { $null = [System.IO.Directory]::CreateDirectory((Join-Path $disc $d)) }
    foreach ($f in @("sys/main.dol", "sys/fst.bin")) { Set-Content -LiteralPath (Join-Path $disc $f) -Value "x" }
    if (Test-Disc $disc) { throw "Test-Disc took a disc without sys/boot.bin (the game can't start from it)" }
    [System.IO.File]::WriteAllBytes((Join-Path $disc "sys/boot.bin"), [byte[]](0x53, 0x55, 0x50, 0x45, 0x30, 0x31, 0, 0, 0x5D, 0x1C))
    if (-not (Test-Disc $disc)) { throw "Test-Disc didn't find the disc in $disc" }
    $id = Get-DiscId $disc
    if ($id -ne "SUPE01") { throw "Get-DiscId read '$id', not SUPE01" }
    if (Test-Disc (Join-Path $scratch "missing")) { throw "Test-Disc found a disc in a missing folder" }
} finally {
    Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host "build-party.ps1's helpers: ok"

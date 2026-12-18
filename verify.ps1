# Build and run local, synthetic checks. Only the short hotkey probe needs an interactive desktop.
param([switch]$Stage)
$ErrorActionPreference = "Stop"
Set-Location -LiteralPath $PSScriptRoot
$checks = [System.Collections.Generic.List[string]]::new()
function Invoke-RecordedCheck([string]$Program, [string[]]$Options) {
    $checks.Add("## $Program $Options")
    & $Program @Options | ForEach-Object {
        $checks.Add($_.ToString())
        Write-Host $_
    }
    if ($LASTEXITCODE -ne 0) { throw "Check failed: $Program $Options" }
}
Invoke-RecordedCheck "python" @("tests/fixtures.py")
& .\build.ps1 -Target all -Stage:$Stage
$app = if ($Stage) { "build\ShiJian.exe" } else { "dist\ShiJian.exe" }
$checks.Add("Windows $([Environment]::OSVersion.Version) x64")
$checks.Add("Release bytes: $((Get-Item -LiteralPath $app).Length)")
$checks.Add("Release SHA-256: $((Get-FileHash -Algorithm SHA256 -LiteralPath $app).Hash)")
$imports = (& objdump -p $app | Select-String 'DLL Name:' | ForEach-Object { $_.Line.Split(':')[1].Trim() })
if (-not $imports -or ($imports -match 'libgcc|libstdc|libwinpthread|msvcp|vcruntime')) { throw "Unexpected runtime dependency" }
foreach ($library in $imports) {
    if (-not (Test-Path -LiteralPath (Join-Path "$env:WINDIR\System32" $library))) { throw "Missing system library $library" }
}
$checks.Add("System imports: $($imports -join ', ')")
Invoke-RecordedCheck ".\build\core.exe" @()
Invoke-RecordedCheck ".\build\core.exe" @("clipboard")
Invoke-RecordedCheck ".\build\ui-tests.exe" @("hotkeys")
Invoke-RecordedCheck ".\build\ui-tests.exe" @()
Invoke-RecordedCheck ".\build\ui-tests.exe" @("bench")
$checks | Set-Content -LiteralPath "verification\checks.txt" -Encoding UTF8
Write-Host "All checks finished."

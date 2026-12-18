param(
    [ValidateSet("app","core","ui","all")][string]$Target="app",
    [switch]$DebugBuild,
    [switch]$Stage
)
$ErrorActionPreference = "Stop"
Set-Location -LiteralPath $PSScriptRoot
[void](New-Item -ItemType Directory -Force -Path build,dist,verification)
function Invoke-CheckedTool([string]$Tool, [string[]]$Parameters) {
    & $Tool @Parameters
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited $LASTEXITCODE" }
}
Invoke-CheckedTool "dlltool" @("-d","src/winsqlite3.def","-l","build/libwinsqlite3.a","-m","i386:x86-64")
$flags = @("-std=c++17","-Wall","-Wextra","-Wpedantic","-Isrc","-finput-charset=UTF-8","-fexec-charset=UTF-8","-static","-fno-rtti","-ffunction-sections","-fdata-sections","-Wl,--gc-sections","-Wl,--nxcompat,--dynamicbase,--high-entropy-va","-DUNICODE","-D_UNICODE")
if ($DebugBuild) { $flags += @("-Og","-g") } else { $flags += @("-Os","-s") }
$libs = @("-Lbuild","-lwinsqlite3","-lwindowscodecs","-lcrypt32","-lbcrypt","-lshell32","-lshlwapi","-luser32","-lgdi32","-lgdiplus","-lcomdlg32","-lcomctl32","-lole32","-loleaut32","-luuid","-ldwmapi","-lpsapi","-ladvapi32","-limm32")
if ($Target -in @("core","all")) {
    Invoke-CheckedTool "g++" ($flags + @("tests/core.cpp","-o","build/core.exe") + $libs)
}
if ($Target -in @("app","ui","all")) {
    Invoke-CheckedTool "windres" @("--preprocessor=gcc","--preprocessor-arg=-E","--preprocessor-arg=-xc","--preprocessor-arg=-DRC_INVOKED","-i","assets/app.rc","-O","coff","-o","build/resources.o","--codepage=65001")
    if ($Target -in @("app","all")) {
        $outputFile = if ($Stage) { "build/ShiJian.exe" } else { "dist/ShiJian.exe" }
        Invoke-CheckedTool "g++" ($flags + @("-mwindows","-municode","src/main.cpp","build/resources.o","-o",$outputFile) + $libs)
    }
    if ($Target -in @("ui","all")) {
        Invoke-CheckedTool "g++" ($flags + @("tests/ui.cpp","build/resources.o","-o","build/ui-tests.exe") + $libs)
    }
}

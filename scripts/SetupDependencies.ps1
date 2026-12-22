[CmdletBinding()]
param([string]$ZigArchive)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$tools = Join-Path $root 'tools'
$zigDir = Join-Path $tools 'zig-x86_64-windows-0.14.1'
$zig = Join-Path $zigDir 'zig.exe'
if (-not (Test-Path $zig)) {
    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    if ($ZigArchive) { $archive = (Resolve-Path -LiteralPath $ZigArchive).Path }
    else {
        $archive = Join-Path $tools 'zig-0.14.1.zip'
        if (-not (Test-Path $archive)) {
            Invoke-WebRequest 'https://ziglang.org/download/0.14.1/zig-x86_64-windows-0.14.1.zip' -OutFile $archive
        }
    }
    $hash = (Get-FileHash $archive -Algorithm SHA256).Hash
    if ($hash -ne '554F5378228923FFD558EAC35E21AF020C73789D87AFEABF4BFD16F2E6FEED2C') { throw 'Zig archive checksum mismatch; nothing was extracted.' }
    Expand-Archive -LiteralPath $archive -DestinationPath $tools -Force
}
if ((& $zig version).Trim() -ne '0.14.1') { throw 'Expected Zig 0.14.1.' }
if (-not (Test-Path (Join-Path $root 'third_party\minhook-1.3.4\include\MinHook.h'))) { throw 'Vendored MinHook 1.3.4 sources are missing.' }
if (-not (Test-Path (Join-Path $root 'third_party\imgui-1.91.9b\imgui.cpp'))) { throw 'Vendored Dear ImGui 1.91.9b sources are missing.' }
Write-Output 'Ready: Zig 0.14.1, MinHook 1.3.4 and Dear ImGui 1.91.9b.'

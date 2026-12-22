[CmdletBinding()]
param([switch]$SkipTests,[string]$DemoOutput = 'build\HunterLink-DX11-Demo.exe',[string]$MhwExecutable = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Push-Location $root
try {
    $zig = Join-Path $root 'tools\zig-x86_64-windows-0.14.1\zig.exe'
    # Reuse a compiler already installed in an adjacent workspace project.
    if (-not (Test-Path -LiteralPath $zig -PathType Leaf)) {
        $parent = Split-Path -Parent $root
        foreach ($project in (Get-ChildItem -LiteralPath $parent -Directory -ErrorAction SilentlyContinue)) {
            $candidate = Join-Path $project.FullName 'tools\zig-x86_64-windows-0.14.1\zig.exe'
            if (Test-Path -LiteralPath $candidate -PathType Leaf) { $zig = $candidate; break }
        }
    }
    if (-not (Test-Path -LiteralPath $zig -PathType Leaf)) { throw "Zig 0.14.1 was not found at $zig. Run scripts\SetupDependencies.ps1 first." }
    $zig = (Resolve-Path -LiteralPath $zig).Path
    $minhook = Join-Path $root 'third_party\minhook-1.3.4'
    if (-not (Test-Path (Join-Path $minhook 'include\MinHook.h'))) { throw 'MinHook 1.3.4 sources are missing.' }
    New-Item -ItemType Directory -Force -Path build | Out-Null
    $inc = '-I' + $minhook + '\include'
    $common = @('cc','-target','x86_64-windows-gnu','-std=c17','-O2','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers','-Isrc',$inc)
    $hooks = @("$minhook\src\buffer.c", "$minhook\src\hook.c", "$minhook\src\trampoline.c", "$minhook\src\hde\hde64.c")
    $imgui = Join-Path $root 'third_party\imgui-1.91.9b'
    $imguiSources = @("$imgui\imgui.cpp", "$imgui\imgui_draw.cpp", "$imgui\imgui_tables.cpp", "$imgui\imgui_widgets.cpp", "$imgui\backends\imgui_impl_win32.cpp", "$imgui\backends\imgui_impl_dx11.cpp")
    $cpp = @('-target','x86_64-windows-gnu','-std=c++17','-O2','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers','-Isrc',('-I'+$imgui),('-I'+(Join-Path $imgui 'backends')),$inc)
    New-Item -ItemType Directory -Force -Path build\obj | Out-Null
    $cSources = @('src/core.c','src/camera_facing.c','src/settings_io.c','src/native_modules.c') + $hooks
    $cObjects = @()
    foreach ($source in $cSources) {
        $object = Join-Path $root ('build\obj\' + [IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
        & $zig @common '-c' $source '-o' $object
        if ($LASTEXITCODE -ne 0) { throw "C compilation failed for $source" }
        $cObjects += $object
    }
    $cppObjects = @()
    foreach ($source in (@('src/ui_d3d11.cpp') + $imguiSources)) {
        $object = Join-Path $root ('build\obj\' + [IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
        & $zig 'c++' @cpp '-c' $source '-o' $object
        if ($LASTEXITCODE -ne 0) { throw "C++ compilation failed for $source" }
        $cppObjects += $object
    }
    if ($MhwExecutable) {
        python tests/mhw_build_preflight.py $MhwExecutable
        if ($LASTEXITCODE -ne 0) { throw 'Monster Hunter: World build preflight failed.' }
    }
    if (-not $SkipTests) {
        & $zig @common src/core.c tests/core_tests.c -o build/core_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'Core test compilation failed.' }
        & .\build\core_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'Core tests failed.' }
        & $zig @common src/camera_facing.c tests/camera_facing_tests.c '-lm' '-o' build/camera_facing_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'CameraFacingAttack unit test compilation failed.' }
        & .\build\camera_facing_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'CameraFacingAttack tests failed.' }
        & $zig @common tests/native_gathering_tests.c '-luser32' '-lm' '-o' build/native_gathering_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'Native gathering regression test compilation failed.' }
        & .\build\native_gathering_tests.exe
        if ($LASTEXITCODE -ne 0) { throw 'Native gathering regression tests failed.' }
    }
    $dll = Join-Path $root 'build\HunterLink.dll'
    $pluginObject = Join-Path $root 'build\obj\plugin.obj'
    & $zig @common '-c' src/plugin.c '-o' $pluginObject
    if ($LASTEXITCODE -ne 0) { throw 'Native plugin C compilation failed.' }
    & $zig 'c++' '-target' 'x86_64-windows-gnu' '-static' '-shared' @cObjects $pluginObject @cppObjects '-luser32' '-lgdi32' '-ldwmapi' '-limm32' '-ld3d11' '-ldxgi' '-lwindowscodecs' '-lole32' '-o' $dll
    if ($LASTEXITCODE -ne 0) { throw 'Native x64 DLL build failed.' }
    python tests/verify_pe.py $dll
    if ($LASTEXITCODE -ne 0) { throw 'PE / loader-export verification failed.' }
    if (-not $SkipTests) {
        & $zig @common tests/loader_smoke.c '-luser32' '-municode' '-o' build/MonsterHunterWorld.exe
        if ($LASTEXITCODE -ne 0) { throw 'Loader smoke host compilation failed.' }
        $absoluteDll = (Resolve-Path $dll).Path
        & .\build\MonsterHunterWorld.exe $absoluteDll
        if ($LASTEXITCODE -ne 0) { throw 'DLL and Stracker loader entry-point smoke test failed.' }
        Write-Output 'PASS native DLL load and optional Initialize export smoke check.'
    }
    $demoObject = Join-Path $root 'build\obj\platform_demo.obj'
    & $zig 'c++' @cpp '-c' tests/platform_demo.cpp '-o' $demoObject
    if ($LASTEXITCODE -ne 0) { throw 'DX11 demo host compilation failed.' }
    $demoPath = if ([IO.Path]::IsPathRooted($DemoOutput)) { $DemoOutput } else { Join-Path $root $DemoOutput }
    $demoDirectory = Split-Path -Parent $demoPath
    if ($demoDirectory) { New-Item -ItemType Directory -Force -Path $demoDirectory | Out-Null }
    & $zig 'c++' '-target' 'x86_64-windows-gnu' '-static' @cObjects @cppObjects $demoObject '-luser32' '-lgdi32' '-ldwmapi' '-limm32' '-ld3d11' '-ldxgi' '-lwindowscodecs' '-lole32' '-o' $demoPath
    if ($LASTEXITCODE -ne 0) { throw 'HUNTERLINK DX11 demo host compilation failed.' }
    Write-Output "Built $dll and $demoPath"
} finally { Pop-Location }

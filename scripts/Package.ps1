[CmdletBinding()]
param([string]$OutputDirectory = 'artifacts', [switch]$SkipBuild, [string]$MhwExecutable = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Push-Location $root
try {
    if (-not $SkipBuild) {
        $demoTag = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
        $demoOutput = "build\HunterLink-DX11-Demo-package-$demoTag.exe"
        & (Join-Path $PSScriptRoot 'Build.ps1') -DemoOutput $demoOutput -MhwExecutable $MhwExecutable
        if ($LASTEXITCODE -ne 0) { throw 'Build or tests failed; no package was created.' }
    } elseif (-not (Test-Path -LiteralPath (Join-Path $root 'build\HunterLink.dll'))) {
        throw 'No previously built DLL exists to package.'
    }
    $out = Join-Path $root $OutputDirectory
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $tag = Get-Date -Format 'yyyyMMdd-HHmmss'
    $stage = Join-Path $root "build\package-$tag"
    $plugins = Join-Path $stage 'nativePC\plugins'
    New-Item -ItemType Directory -Force -Path (Join-Path $plugins 'textures') | Out-Null
    Copy-Item build\HunterLink.dll (Join-Path $plugins 'HunterLink.dll')
    Copy-Item config\HunterLink.ini (Join-Path $plugins 'HunterLink.ini')
    Copy-Item textures\*.png (Join-Path $plugins 'textures')
    Copy-Item -Path README.md, CHANGELOG.md, LICENSE, THIRD_PARTY_NOTICES.md -Destination $stage
    $stageDocs = Join-Path $stage 'docs'
    New-Item -ItemType Directory -Force -Path (Join-Path $stageDocs 'images') | Out-Null
    Copy-Item (Join-Path $root 'docs\gathering-policy-v4.md') (Join-Path $stageDocs 'gathering-policy-v4.md')
    if (Test-Path -LiteralPath (Join-Path $root 'docs\images') -PathType Container) {
        Copy-Item (Join-Path $root 'docs\images\*') (Join-Path $stageDocs 'images') -Recurse -Force
    }
    Copy-Item (Join-Path $root 'third_party\minhook-1.3.4\LICENSE.txt') (Join-Path $stage 'LICENSE-MINHOOK.txt')
    Copy-Item (Join-Path $root 'third_party\imgui-1.91.9b\LICENSE.txt') (Join-Path $stage 'LICENSE-IMGUI.txt')
    Copy-Item (Join-Path $root 'third_party\PickupAll-LICENSE.txt') (Join-Path $stage 'LICENSE-PICKUPALL.txt')
    $sourceDirectory = Join-Path $stage 'source'
    New-Item -ItemType Directory -Force -Path $sourceDirectory | Out-Null
    $sourceArchive = Join-Path $sourceDirectory 'HunterLink-0.5.9-dev-source.zip'
    $sourcePayload = Join-Path $root ("build\source-payload-" + $tag)
    $sourceSrc = Join-Path $sourcePayload 'src'
    New-Item -ItemType Directory -Force -Path $sourceSrc | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $root 'src') -File | Copy-Item -Destination $sourceSrc
    foreach ($folder in @('tests', 'scripts', 'third_party', 'config', 'textures')) {
        Copy-Item -LiteralPath (Join-Path $root $folder) -Destination $sourcePayload -Recurse
    }
    $sourceDocs = Join-Path $sourcePayload 'docs'
    New-Item -ItemType Directory -Force -Path (Join-Path $sourceDocs 'images') | Out-Null
    Copy-Item (Join-Path $root 'docs\gathering-policy-v4.md') (Join-Path $sourceDocs 'gathering-policy-v4.md')
    if (Test-Path -LiteralPath (Join-Path $root 'docs\images') -PathType Container) {
        Copy-Item (Join-Path $root 'docs\images\*') (Join-Path $sourceDocs 'images') -Recurse -Force
    }
    Copy-Item -Path README.md, CHANGELOG.md, LICENSE, THIRD_PARTY_NOTICES.md, .gitignore -Destination $sourcePayload
    Compress-Archive -Path (Join-Path $sourcePayload '*') -DestinationPath $sourceArchive -CompressionLevel Optimal
    $archive = Join-Path $out "HunterLink-v0.5.9-dev-$tag.zip"
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive -CompressionLevel Optimal
    Write-Output "Created $archive"
} finally { Pop-Location }

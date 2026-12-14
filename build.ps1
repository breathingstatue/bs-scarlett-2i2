# SPDX-License-Identifier: GPL-3.0-only
[CmdletBinding()]
param(
    [switch]$NoInstaller,
    [string]$InnoCompiler,
    [string]$BuildRoot = "$env:USERPROFILE\CodexLocal\ScarlettDriver\public",
    [string]$PackageCache = "$env:USERPROFILE\CodexLocal\ScarlettDriver\deps"
)
$ErrorActionPreference = 'Stop'
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$PackageCache = [IO.Path]::GetFullPath($PackageCache)
$build = Join-Path $BuildRoot 'build'
New-Item -ItemType Directory -Force -Path $build,$PackageCache | Out-Null

function Get-VerifiedPackage([string]$Name, [string]$Url, [string]$Hash) {
    $file = Join-Path $PackageCache $Name
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
        $download = "$file.$([guid]::NewGuid()).part"
        Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $download
        if ((Get-FileHash -LiteralPath $download).Hash -ne $Hash) { throw "Unexpected checksum for $Name" }
        Move-Item -LiteralPath $download -Destination $file
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $Hash) { throw "Unexpected checksum for $file" }
    return $file
}

# The matching release source ZIP includes the three redistributable SDK headers.
$headers = Join-Path $PSScriptRoot 'third_party\asio'
if (!(Test-Path -LiteralPath $headers)) {
    $archive = Get-VerifiedPackage 'asio-2.3.4.zip' 'https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip' 'D5EBF0C20DD2C5F43771FD0C1418F4B361BF52434EE670097CFA6B3A335E2ECA'
    $sdk = Join-Path $BuildRoot 'deps\asio-2.3.4'
    $headers = Join-Path $sdk 'ASIOSDK\common'
    if (!(Test-Path -LiteralPath $headers)) { Expand-Archive -LiteralPath $archive -DestinationPath $sdk }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -format json | ConvertFrom-Json
if (!$vs) { throw 'Install Visual Studio 2022 or 2026 with Desktop development with C++, CMake and the Windows SDK.' }
$bin = Join-Path $vs.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$generator = if (([version]$vs.installationVersion).Major -eq 18) { 'Visual Studio 18 2026' } else { 'Visual Studio 17 2022' }
Push-Location $build
try {
    & "$bin\cmake.exe" -S $PSScriptRoot -B $build -G $generator -A x64 "-DASIO_INCLUDE=$headers"
    if ($LASTEXITCODE) { throw 'Configure failed' }
    & "$bin\cmake.exe" --build $build --config Release
    if ($LASTEXITCODE) { throw 'Build failed' }
    & "$bin\ctest.exe" --test-dir $build -C Release --output-on-failure
    if ($LASTEXITCODE) { throw 'Tests failed' }
    if ($NoInstaller) { return }
    if (!$InnoCompiler) {
        $InnoCompiler = @('C:\SOFTWARE\Inno Setup 6\ISCC.exe',
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") |
            Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    }
    if (!$InnoCompiler) { throw 'Pass -InnoCompiler with the full path to ISCC.exe, or use -NoInstaller.' }
    $cable = Get-VerifiedPackage 'VBCABLE_Driver_Pack46.zip' 'https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack46.zip' 'BC44E8974191A5A2427D6C979E2DAB08DBB09925F3F435DFA2F0BA3E45B6EB90'
    & $InnoCompiler "/DBuildDir=$build" "/DCableZip=$cable" "/DAsioLicense=$headers\LICENSE.txt" (Join-Path $PSScriptRoot 'setup.iss')
    if ($LASTEXITCODE) { throw 'Installer build failed' }
} finally { Pop-Location }

# SPDX-License-Identifier: GPL-3.0-only
[CmdletBinding()]
param(
    [string]$InnoCompiler = 'C:\SOFTWARE\Inno Setup 6\ISCC.exe',
    [string]$BuildRoot = "$env:USERPROFILE\CodexLocal\ScarlettDriver\public",
    [string]$PackageCache = "$env:USERPROFILE\CodexLocal\ScarlettDriver\deps"
)
$ErrorActionPreference = 'Stop'
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$PackageCache = [IO.Path]::GetFullPath($PackageCache)
$build = Join-Path $BuildRoot 'build'
$out = Join-Path $BuildRoot 'release'
$name = 'BS-Scarlett-2i2-0.5.7'
& "$PSScriptRoot\build.ps1" -InnoCompiler $InnoCompiler -BuildRoot $BuildRoot -PackageCache $PackageCache
New-Item -ItemType Directory -Force -Path $out | Out-Null
$cable = Join-Path $PackageCache 'VBCABLE_Driver_Pack46.zip'
& $InnoCompiler "/DBuildDir=$build" "/DCableZip=$cable" (Join-Path $PSScriptRoot 'verify-installer.iss')
if ($LASTEXITCODE) { throw 'Package test compilation failed' }
$log = Join-Path $build 'verify-package.log'
$tempBefore = $env:TEMP
$tmpBefore = $env:TMP
try {
    $env:TEMP = $env:TMP = $build
    $check = Start-Process -FilePath "$build\VerifyPackage.exe" -WindowStyle Hidden -Wait -PassThru -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/BSMODE=windows',('/LOG="' + $log + '"')
    if ($check.ExitCode -ne 0 -or !(Select-String -LiteralPath $log -SimpleMatch 'PASS: both mode selections')) {
        throw "Package check failed. See $log"
    }
} finally {
    $env:TEMP = $tempBefore
    $env:TMP = $tmpBefore
}

# Deliberately allowlist release files. Never pick up .git, local settings, logs or binary dependencies.
$files = Get-ChildItem -LiteralPath $PSScriptRoot -File -Force | Where-Object {
    $_.Extension -in '.cpp','.h','.def','.rc','.iss','.ps1','.md' -or
    $_.Name -in '.gitignore','.gitattributes','LICENSE','INSTALL.txt','CMakeLists.txt','wrench-windows.ico','BS-symbol.png'
}
$docs = Get-ChildItem -LiteralPath "$PSScriptRoot\docs" -Filter '*.md' -File
$headers = Join-Path $PSScriptRoot 'third_party\asio'
if (!(Test-Path -LiteralPath $headers)) { $headers = Join-Path $BuildRoot 'deps\asio-2.3.4\ASIOSDK\common' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$sourceFile = Join-Path $out "$name-source.zip"
$pending = Join-Path $build "source-$([guid]::NewGuid()).zip"
$archive = [IO.Compression.ZipFile]::Open($pending, 'Create')
try {
    foreach ($item in $files) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $item.FullName, "$name/$($item.Name)") | Out-Null
    }
    foreach ($item in $docs) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $item.FullName, "$name/docs/$($item.Name)") | Out-Null
    }
    foreach ($file in 'asio.h','asiosys.h','iasiodrv.h','LICENSE.txt') {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, "$headers\$file", "$name/third_party/asio/$file") | Out-Null
    }
} finally { $archive.Dispose() }
Move-Item -LiteralPath $pending -Destination $sourceFile -Force
Copy-Item -LiteralPath "$build\$name-Setup.exe" -Destination $out -Force
$hashes = foreach ($asset in "$name-Setup.exe","$name-source.zip") {
    $hash = (Get-FileHash -LiteralPath "$out\$asset" -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $asset"
}
[IO.File]::WriteAllLines("$out\SHA256SUMS.txt", [string[]]$hashes, [Text.Encoding]::ASCII)
Write-Output "Release files in $out"
Write-Output $hashes

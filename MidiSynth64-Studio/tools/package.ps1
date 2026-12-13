# Run from a source checkout. The stage directory holds only the CMake install manifest.
[CmdletBinding()]
param(
    [string]$BuildDir = 'build-x64',
    [string]$OutputDir = 'dist'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $root
try {
    & cmake -S . -B $BuildDir -G 'Visual Studio 17 2022' -A x64 -DBUILD_TESTING=ON
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    & cmake --build $BuildDir --config Release --parallel 1
    if ($LASTEXITCODE) { throw 'Release build failed' }
    & ctest --test-dir $BuildDir -C Release --output-on-failure
    if ($LASTEXITCODE) { throw 'Tests failed' }

    $exe = Get-Item -LiteralPath (Join-Path $BuildDir 'Release\MidiSynth64Studio.exe')
    $version = $exe.VersionInfo.ProductVersion
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid product version' }
    $name = "MidiSynth64-Studio-$version-win-x64"
    $stage = Join-Path $BuildDir ("stage-" + [guid]::NewGuid().ToString('N'))
    $package = Join-Path $stage $name
    & cmake --install $BuildDir --config Release --prefix $package
    if ($LASTEXITCODE) { throw 'CMake install failed' }
    $bad = Get-ChildItem -LiteralPath $package -Recurse -File |
        Where-Object { $_.Extension -notin '.md', '.txt' -and $_.Name -ne 'MidiSynth64Studio.exe' }
    if ($bad) { throw 'Unexpected file in portable distribution' }

    $out = New-Item -ItemType Directory -Path $OutputDir -Force
    $archive = Join-Path $out.FullName "$name.zip"
    $temporary = Join-Path (Resolve-Path -LiteralPath $stage).Path "$name.zip"
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $folder = (Resolve-Path -LiteralPath $package).Path
    [IO.Compression.ZipFile]::CreateFromDirectory($folder, $temporary, [IO.Compression.CompressionLevel]::Optimal, $true)
    Copy-Item -LiteralPath $temporary -Destination $archive -Force
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content -LiteralPath "$archive.sha256" -Encoding ascii -Value "$hash  $name.zip"
    Write-Output $archive
    Write-Output $hash
} finally {
    Pop-Location
}


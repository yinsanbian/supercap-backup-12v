[CmdletBinding()]
param(
    [string]$InstallRoot = (Join-Path $PSScriptRoot '..\..\.tools\toolchains')
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
[IO.Directory]::CreateDirectory($InstallRoot) | Out-Null
$archiveRoot = Join-Path $InstallRoot '_archives'
[IO.Directory]::CreateDirectory($archiveRoot) | Out-Null

$packages = @(
    @{
        Name = 'arm-gnu-toolchain-14.3.rel1-mingw-w64-i686-arm-none-eabi'
        Url = 'https://developer.arm.com/-/media/Files/downloads/gnu/14.3.rel1/binrel/arm-gnu-toolchain-14.3.rel1-mingw-w64-i686-arm-none-eabi.zip'
        Sha256 = '836ebe51fd71b6542dd7884c8fb2011192464b16c28e4b38fddc9350daba5ee8'
        Executable = 'bin\arm-none-eabi-gcc.exe'
        HasRootFolder = $false
    },
    @{
        Name = 'llvm-mingw-20260908-ucrt-x86_64'
        Url = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20260908/llvm-mingw-20260908-ucrt-x86_64.zip'
        Sha256 = '1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6'
        Executable = 'bin\clang.exe'
        HasRootFolder = $true
    }
)

foreach ($package in $packages) {
    $compilerPath = Join-Path (Join-Path $InstallRoot $package.Name) $package.Executable
    if (Test-Path -LiteralPath $compilerPath) {
        Write-Host ('Already available: ' + $compilerPath)
        continue
    }
    $archivePath = Join-Path $archiveRoot ($package.Name + '.zip')
    if (-not (Test-Path -LiteralPath $archivePath)) {
        Write-Host ('Downloading pinned official package: ' + $package.Name)
        Invoke-WebRequest -Uri $package.Url -OutFile $archivePath
    }
    $actualHash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualHash -ne $package.Sha256) {
        throw ('SHA256 mismatch for ' + $archivePath + '. Existing file was retained for inspection.')
    }
    # Packages are preserved intact. Extraction is local and does not install drivers or edit PATH.
    $extractRoot = $InstallRoot
    if (-not $package.HasRootFolder) {
        $extractRoot = Join-Path $InstallRoot $package.Name
        [IO.Directory]::CreateDirectory($extractRoot) | Out-Null
    }
    Expand-Archive -LiteralPath $archivePath -DestinationPath $extractRoot -Force
    if (-not (Test-Path -LiteralPath $compilerPath)) {
        throw ('Expected compiler was not extracted: ' + $compilerPath)
    }
    & $compilerPath --version | Select-Object -First 1
    if ($LASTEXITCODE -ne 0) { throw ('Compiler failed its version probe: ' + $compilerPath) }
}

Write-Host 'Toolchains are ready. No system PATH or registry values were changed.'

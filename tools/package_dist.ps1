# Create a fresh package per invocation. Never consume or delete a previous release.
param(
    [string]$BuildDir = "build/Desktop_Qt_6_11_1_MinGW_64_bit_Release",
    [string]$DistDir = "dist",
    [string]$QtRoot = "D:\QT\6.11.1\mingw_64",
    [string]$MingwBin = "D:\QT\Tools\mingw1310_64\bin",
    [string]$CMakeBin = "D:\QT\Tools\CMake_64\bin",
    [string]$Configuration = "Release",
    [switch]$SkipConfigure,
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot

$ReleaseStage = 'validate-cache'
# Ninja captures the child process output. Expose only fixed stage names and
# source lines to GitHub annotations, never paths or machine-specific data.
trap {
    if ($env:GITHUB_ACTIONS -eq 'true') {
        $line = $_.InvocationInfo.ScriptLineNumber
        $cause = $_.Exception.GetBaseException().GetType().Name
        Write-Host "::error file=tools/package_dist.ps1,line=$($line)::Release packaging failed at $ReleaseStage (line $line, $cause)."
    }
    break
}

function Resolve-DeliveryPath([string]$Path) {
    if (![IO.Path]::IsPathRooted($Path)) { $Path = Join-Path $RepoRoot $Path }
    return [IO.Path]::GetFullPath($Path)
}

# Use the same SHA-256 implementation for every binary and ZIP entry. The
# CMake child shell need not have the PowerShell hash module on its path.
function Get-DeliveryStreamHash([System.IO.Stream]$Stream) {
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try {
        $digest = $algorithm.ComputeHash($Stream)
        return [System.BitConverter]::ToString($digest).Replace('-', '')
    } finally {
        $algorithm.Dispose()
    }
}

function Get-DeliveryHash([string]$Path) {
    # Permit concurrent readers, never a writer, while hashing release files.
    for ($attempt = 0; ; $attempt++) {
        try {
            $inputFile = [System.IO.File]::OpenRead($Path)
            break
        } catch [System.IO.IOException] {
            $reason = $_.Exception.GetBaseException().HResult -band 0xffff
            if ($attempt -ge 4 -or $reason -notin @(32, 33)) { throw }
            Start-Sleep -Milliseconds (250 * ($attempt + 1))
        }
    }
    try {
        return (Get-DeliveryStreamHash -Stream $inputFile)
    } finally {
        $inputFile.Dispose()
    }
}

function Get-CacheEntry([string]$Name) {
    $line = $Cache | Where-Object { $_ -match "^${Name}:[^=]+=" } | Select-Object -First 1
    if (!$line) { throw "Missing $Name in CMakeCache.txt" }
    return ($line -split '=', 2)[1]
}

function Assert-ReleaseCache {
    $source = Resolve-DeliveryPath (Get-CacheEntry 'CMAKE_HOME_DIRECTORY')
    if ($source -ne $RepoRoot) { throw "Build directory belongs to another source tree." }
    if ((Get-CacheEntry 'CMAKE_BUILD_TYPE') -ne 'Release') {
        throw "Select a single-configuration MinGW Release kit. Debug packaging is disabled."
    }
    $qt = Resolve-DeliveryPath (Join-Path (Get-CacheEntry 'Qt6_DIR') '../../..')
    $compiler = Resolve-DeliveryPath (Get-CacheEntry 'CMAKE_CXX_COMPILER')
    $driver = [IO.Path]::GetFileName($compiler)
    if ($qt -ne $QtRoot -or [IO.Path]::GetDirectoryName($compiler) -ne $MingwBin -or
        $driver -notmatch '^(?:x86_64-w64-mingw32-)?[cg]\+\+\.exe$') {
        throw "Packaging toolchain does not match the selected Qt/MinGW kit."
    }
}

function Read-ReleaseReceipt([string]$Name) {
    $exe = Join-Path $BuildDir $Name
    $record = ConvertFrom-StringData (Get-Content -Raw -LiteralPath "$exe.build-info")
    if ($record.Configuration -ne 'Release' -or !$record.QtVersion -or
        $record.BinaryHash -ne (Get-DeliveryHash $exe)) {
        throw "$Name is stale, missing, or not a verified Release executable. Rebuild the Release target."
    }
    return $record
}

function New-PortableFolder([string]$Name, [string]$Destination, [string]$Readme, $Receipt) {
    New-Item -ItemType Directory -Path $Destination -ErrorAction Stop | Out-Null
    $exe = Join-Path $Destination $Name
    Copy-Item -LiteralPath (Join-Path $BuildDir $Name) -Destination $exe
    Copy-Item -LiteralPath $Icon -Destination $Destination
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $Readme) -Destination (Join-Path $Destination 'README.txt')
    & $Deploy --release --compiler-runtime --no-translations $exe
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed for $Name." }
    $runtime = @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')
    foreach ($file in $runtime) {
        Copy-Item -LiteralPath (Join-Path $MingwBin $file) -Destination $Destination -Force
    }
    $modules = @('Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Sql.dll')
    $plugins = @('platforms\qwindows.dll', 'sqldrivers\qsqlite.dll')
    if ($Name -eq 'DataLab.exe') {
        $help = New-Item -ItemType Directory -Path (Join-Path $Destination 'help')
        Copy-Item -LiteralPath $Catalog -Destination $help.FullName
        # Resource-based SVG icons need plugins even when the linker drops
        # the otherwise unused direct QtSvg dependency.
        $modules += @('Qt6Svg.dll', 'Qt6Network.dll')
        $plugins += @('iconengines\qsvgicon.dll', 'imageformats\qsvg.dll', 'tls\qschannelbackend.dll')
        if ((Get-DeliveryHash (Join-Path $Destination 'help\learning_center.sqlite')) -ne $Receipt.CatalogHash) {
            throw 'The learning catalog changed since linking. Rebuild DataLab.'
        }
    }
    # Only fill gaps from the kit checked against CMakeCache. Preserve any
    # runtime patching already performed by windeployqt on deployed files.
    foreach ($file in ($modules + $plugins)) {
        $target = Join-Path $Destination $file
        if (Test-Path -LiteralPath $target -PathType Leaf) { continue }
        $base = if ($file -in $plugins) { 'plugins' } else { 'bin' }
        $source = Join-Path (Join-Path $QtRoot $base) $file
        if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
            if ($env:GITHUB_ACTIONS -eq 'true') {
                Write-Host "::error::Required Qt runtime missing from kit: $file"
            }
            throw "Required Qt runtime missing from kit: $source"
        }
        $folder = Split-Path -Parent $target
        New-Item -ItemType Directory -Path $folder -Force | Out-Null
        Copy-Item -LiteralPath $source -Destination $target
    }
    foreach ($file in ($modules + $plugins + $runtime)) {
        $target = Join-Path $Destination $file
        if (!(Test-Path -LiteralPath $target -PathType Leaf) -or
            (Get-Item -LiteralPath $target).Length -eq 0) {
            throw "Missing or empty runtime: $target"
        }
    }
    $qt = (Get-Item -LiteralPath (Join-Path $Destination 'Qt6Core.dll')).VersionInfo
    $version = "$($qt.FileMajorPart).$($qt.FileMinorPart).$($qt.FileBuildPart)"
    if ($version -ne $Receipt.QtVersion) {
        throw "Deployed Qt runtime $version differs from build version $($Receipt.QtVersion)."
    }
    if ((Get-DeliveryHash $exe) -ne $Receipt.BinaryHash -or
        (Get-DeliveryHash (Join-Path $Destination 'Q_MES.ico')) -ne $Receipt.IconHash) {
        throw "Executable or resources changed during deployment of $Name."
    }
    $files = Get-ChildItem -LiteralPath $Destination -File -Recurse -Force | Sort-Object FullName
    $inventory = foreach ($file in $files) {
        $relative = $file.FullName.Substring($Destination.Length + 1).Replace('\','/')
        if ($file.Extension -in '.key','.db','.dlab' -or
            ($file.Extension -eq '.exe' -and $relative -ne $Name)) {
            throw "Unexpected file in package: $relative"
        }
        [ordered]@{ path=$relative; sha256=(Get-DeliveryHash $file.FullName) }
    }
    $manifest = [ordered]@{
        releaseId=$PackageId
        executable=$Name
        configuration=$Receipt.Configuration
        qt=$Receipt.QtVersion
        analyticsOnly=($Receipt.AnalyticsOnly -eq 'ON')
        files=@($inventory)
    }
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $Destination 'manifest.json')
}

if ($Configuration -ne 'Release') { throw 'Only Release builds can be packaged.' }
$BuildDir = Resolve-DeliveryPath $BuildDir
$DistDir = Resolve-DeliveryPath $DistDir
$QtRoot = Resolve-DeliveryPath $QtRoot
$MingwBin = Resolve-DeliveryPath $MingwBin
$Deploy = Join-Path $QtRoot 'bin\windeployqt.exe'
$Catalog = Join-Path $RepoRoot 'resources\help\learning_center.sqlite'
$Icon = Join-Path $RepoRoot 'resources\icons\Q_MES.ico'
$CachePath = Join-Path $BuildDir 'CMakeCache.txt'
if (Test-Path -LiteralPath $CachePath) {
    $Cache = Get-Content -Encoding UTF8 -LiteralPath $CachePath
    Assert-ReleaseCache
}
$oldPath = $env:PATH
try {
    $env:PATH = "$QtRoot\bin;$MingwBin;$CMakeBin;$oldPath"
    if (!$SkipConfigure) {
        & cmake -S $RepoRoot -B $BuildDir -G 'MinGW Makefiles' '-DCMAKE_BUILD_TYPE=Release' "-DCMAKE_PREFIX_PATH=$QtRoot"
        if ($LASTEXITCODE -ne 0) { throw 'Release configuration failed.' }
    }
    $Cache = Get-Content -Encoding UTF8 -LiteralPath $CachePath
    Assert-ReleaseCache
    if (!$SkipBuild) {
        & cmake --build $BuildDir --target DataLab DataLabLicenseAdmin --parallel 4
        if ($LASTEXITCODE -ne 0) { throw 'Release build failed.' }
    }
    $ReleaseStage = 'verify-client-receipt'
    $app = Read-ReleaseReceipt 'DataLab.exe'
    $ReleaseStage = 'verify-administrator-receipt'
    $admin = Read-ReleaseReceipt 'DataLabLicenseAdmin.exe'
    if ($app.QtVersion -ne $admin.QtVersion -or $app.AnalyticsOnly -ne $admin.AnalyticsOnly) {
        throw 'Client and administrator kit or build profile mismatch.'
    }
    $PackageId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + $app.BinaryHash.Substring(0,12)
    $delivery = Join-Path $DistDir "releases\$PackageId"
    $adminFolder = Join-Path $RepoRoot "dist-license-admin\releases\$PackageId"
    $client = Join-Path $delivery 'DataLab'
    if ((Test-Path -LiteralPath $delivery) -or (Test-Path -LiteralPath $adminFolder)) {
        throw 'Release already exists. No existing files have been replaced.'
    }
    $ReleaseStage = 'client'
    New-PortableFolder 'DataLab.exe' $client 'dist_readme.txt' $app
    $ReleaseStage = 'administrator'
    New-PortableFolder 'DataLabLicenseAdmin.exe' $adminFolder 'dist_license_admin_readme.txt' $admin
    # Only the client folder enters the archive. Admin runtime data stays with the administrator.
    $ReleaseStage = 'archive'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $pending = Join-Path $delivery 'DataLab.partial'
    $archive = Join-Path $delivery "DataLab-$PackageId.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($client, $pending)
    # Verify the bytes that will actually be delivered, including the
    # manifest. Reject missing, duplicate, or unexpected entries.
    $ReleaseStage = 'verify-archive'
    $releaseManifest = Join-Path $client 'manifest.json'
    $expected = @{ 'manifest.json' = (Get-DeliveryHash $releaseManifest) }
    $contents = Get-Content -LiteralPath $releaseManifest -Encoding UTF8 -Raw | ConvertFrom-Json
    foreach ($item in $contents.files) {
        $expected.Add($item.path, $item.sha256)
    }
    $zip = [IO.Compression.ZipFile]::OpenRead($pending)
    try {
        foreach ($entry in $zip.Entries) {
            if (!$entry.Name) { continue }
            $relative = $entry.FullName.Replace('\', '/')
            if (!$expected.ContainsKey($relative)) { throw "Unexpected client entry: $relative" }
            $stream = $entry.Open()
            try {
                $actual = Get-DeliveryStreamHash -Stream $stream
            } finally {
                $stream.Dispose()
            }
            if ($actual -ne $expected[$relative]) { throw "Client entry changed: $relative" }
            $expected.Remove($relative)
        }
        if ($expected.Count) { throw 'Client archive is incomplete.' }
    } finally {
        $zip.Dispose()
    }
    $hash = Get-DeliveryHash $pending
    "$hash  $([IO.Path]::GetFileName($archive))" | Set-Content -LiteralPath "$archive.sha256" -Encoding ASCII
    Rename-Item -LiteralPath $pending -NewName ([IO.Path]::GetFileName($archive))
    Write-Host "Client archive: $archive"
    Write-Host "SHA256: $hash"
    Write-Host "Administrator binaries only: $adminFolder"
} finally {
    $env:PATH = $oldPath
}

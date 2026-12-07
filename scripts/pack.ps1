<#
Builds the installer (Setup.exe) and the Downloader update packages with Velopack.

  pwsh scripts/pack.ps1 -Version 0.1.0                  builds and packs into artifacts/releases
  pwsh scripts/pack.ps1 -Version 0.1.0 -BuildOnly       only builds (used before the tests in CI)
  pwsh scripts/pack.ps1 -Version 0.1.0 -SkipBuild -Upload [-Commit <sha>]
                                                        packs what was already built and publishes the
                                                        release on GitHub (needs GITHUB_TOKEN); with
                                                        -Commit the v0.1.0 tag is created on that commit

With -Upload the previous release is downloaded first, so vpk can make the delta package (small update).
#>
param(
    [Parameter(Mandatory)] [string]$Version,
    [switch]$BuildOnly,
    [switch]$SkipBuild,
    [switch]$Upload,
    [string]$Commit = '',
    [string]$Toolset = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$packId = 'DownloaderApp'  # the install goes to %LocalAppData%\DownloaderApp; the data stays in %LocalAppData%\Downloader
$repoUrl = 'https://github.com/trupper9/Downloader'
$binDir = Join-Path $root 'bin\x64\Release'
$publishDir = Join-Path $root 'artifacts\publish'
$releasesDir = Join-Path $root 'artifacts\releases'
$excluded = @('*.pdb', '*.map', '*.lib', '*.exp', '*.ilk', '*.iobj', '*.ipdb', 'com.downloader.host.json', 'tests')

function Find-MSBuild {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    if (-not $found) { throw 'MSBuild not found.' }
    return $found
}

function Find-Vpk {
    $command = Get-Command vpk -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $local = Join-Path $env:USERPROFILE '.dotnet\tools\vpk.exe'
    if (Test-Path $local) { return $local }
    throw 'vpk not found: dotnet tool install -g vpk --version 1.2.161'
}

function Invoke-Build {
    $arguments = @((Join-Path $root 'Downloader.sln'), '-restore', '-m', '-nologo', '-v:m',
        '-p:Configuration=Release', '-p:Platform=x64', "-p:AppVersion=$Version")
    if ($Toolset) { $arguments += "-p:PlatformToolset=$Toolset" }
    & (Find-MSBuild) @arguments
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }
}

function New-PublishFolder {
    Remove-Item $publishDir -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $publishDir | Out-Null
    Copy-Item (Join-Path $binDir '*') $publishDir -Recurse -Exclude $excluded
    # The extension ships too: it can be loaded "unpacked" straight from the installed folder.
    Copy-Item (Join-Path $root 'extension') (Join-Path $publishDir 'extension') -Recurse
}

function Get-ReleaseNotes {
    $notes = Join-Path $root "docs\releases\$Version.md"
    if (Test-Path $notes) { return $notes }
    $generated = Join-Path $root 'artifacts\notes.md'
    "Downloader $Version" | Set-Content $generated -Encoding utf8
    return $generated
}

function Invoke-Pack([string]$vpk) {
    New-Item -ItemType Directory -Force $releasesDir | Out-Null
    & $vpk pack --packId $packId --packVersion $Version --packDir $publishDir --mainExe 'Downloader.exe' `
        --packTitle 'Downloader' --packAuthors 'trupper9' --icon (Join-Path $root 'src\App\Assets\app.ico') `
        --releaseNotes (Get-ReleaseNotes) --outputDir $releasesDir
    if ($LASTEXITCODE -ne 0) { throw "vpk pack failed ($LASTEXITCODE)" }
}

if (-not $SkipBuild) { Invoke-Build }
if ($BuildOnly) { return }

$vpk = Find-Vpk
New-PublishFolder
if ($Upload) {
    if (-not $env:GITHUB_TOKEN) { throw 'GITHUB_TOKEN is not set.' }
    & $vpk download github --repoUrl $repoUrl --token $env:GITHUB_TOKEN --outputDir $releasesDir
}
Invoke-Pack $vpk
if (-not $Upload) {
    Write-Host "Packages in $releasesDir"
    return
}
$uploadArguments = @('upload', 'github', '--repoUrl', $repoUrl, '--token', $env:GITHUB_TOKEN, '--outputDir', $releasesDir,
    '--publish', '--tag', "v$Version", '--releaseName', "Downloader $Version")
if ($Commit) { $uploadArguments += @('--targetCommitish', $Commit) }
& $vpk @uploadArguments
if ($LASTEXITCODE -ne 0) { throw "vpk upload failed ($LASTEXITCODE)" }

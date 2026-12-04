<#
Gera o instalador (Setup.exe) e os pacotes de atualização do Downloader com o Velopack.

  pwsh scripts/pack.ps1 -Version 0.1.0                  compila e empacota em artifacts/releases
  pwsh scripts/pack.ps1 -Version 0.1.0 -BuildOnly       só compila (usado antes dos testes no CI)
  pwsh scripts/pack.ps1 -Version 0.1.0 -SkipBuild -Upload
                                                        empacota o que já foi compilado e publica a
                                                        release no GitHub (precisa de GITHUB_TOKEN)

Com -Upload a release anterior é baixada primeiro, para o vpk gerar o pacote delta (update pequeno).
#>
param(
    [Parameter(Mandatory)] [string]$Version,
    [switch]$BuildOnly,
    [switch]$SkipBuild,
    [switch]$Upload,
    [string]$Toolset = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$packId = 'DownloaderApp'  # a instalação vai para %LocalAppData%\DownloaderApp; os dados ficam em %LocalAppData%\Downloader
$repoUrl = 'https://github.com/trupper9/Downloader'
$binDir = Join-Path $root 'bin\x64\Release'
$publishDir = Join-Path $root 'artifacts\publish'
$releasesDir = Join-Path $root 'artifacts\releases'
$excluded = @('*.pdb', '*.map', '*.lib', '*.exp', '*.ilk', '*.iobj', '*.ipdb', 'com.downloader.host.json', 'tests')

function Find-MSBuild {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    if (-not $found) { throw 'MSBuild não encontrado.' }
    return $found
}

function Find-Vpk {
    $command = Get-Command vpk -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $local = Join-Path $env:USERPROFILE '.dotnet\tools\vpk.exe'
    if (Test-Path $local) { return $local }
    throw 'vpk não encontrado: dotnet tool install -g vpk --version 1.2.161'
}

function Get-BuildArguments {
    $arguments = @((Join-Path $root 'Downloader.sln'), '-nologo', '-p:Configuration=Release', '-p:Platform=x64',
        "-p:AppVersion=$Version")
    if ($Toolset) { $arguments += "-p:PlatformToolset=$Toolset" }
    return $arguments
}

# Restaura os pacotes NuGet numa etapa própria. Algumas imagens do runner do GitHub falham no
# restore sem dizer o motivo; tenta de novo sem paralelismo e com a avaliação estática, e na
# última tentativa mostra o log detalhado.
function Invoke-Restore {
    $attempts = @(
        @('-v:m'),
        @('-v:m', '-p:RestoreDisableParallel=true', '-p:RestoreForce=true'),
        @('-v:n', '-p:RestoreUseStaticGraphEvaluation=true', '-p:RestoreForce=true')
    )
    foreach ($extra in $attempts) {
        & (Find-MSBuild) @(Get-BuildArguments) '-t:restore' @extra
        if ($LASTEXITCODE -eq 0) { return }
        Write-Host "Restore falhou ($LASTEXITCODE); tentando de outro jeito..."
    }
    throw 'Restore dos pacotes NuGet falhou'
}

function Invoke-Build {
    Invoke-Restore
    & (Find-MSBuild) @(Get-BuildArguments) '-m' '-v:m'
    if ($LASTEXITCODE -ne 0) { throw "Build falhou ($LASTEXITCODE)" }
}

function New-PublishFolder {
    Remove-Item $publishDir -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $publishDir | Out-Null
    Copy-Item (Join-Path $binDir '*') $publishDir -Recurse -Exclude $excluded
    # A extensão vai junto: dá para carregar "sem compactação" direto da pasta instalada.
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
    if ($LASTEXITCODE -ne 0) { throw "vpk pack falhou ($LASTEXITCODE)" }
}

if (-not $SkipBuild) { Invoke-Build }
if ($BuildOnly) { return }

$vpk = Find-Vpk
New-PublishFolder
if ($Upload) {
    if (-not $env:GITHUB_TOKEN) { throw 'GITHUB_TOKEN não definido.' }
    & $vpk download github --repoUrl $repoUrl --token $env:GITHUB_TOKEN --outputDir $releasesDir
}
Invoke-Pack $vpk
if (-not $Upload) {
    Write-Host "Pacotes em $releasesDir"
    return
}
& $vpk upload github --repoUrl $repoUrl --token $env:GITHUB_TOKEN --outputDir $releasesDir `
    --publish --tag "v$Version" --releaseName "Downloader $Version"
if ($LASTEXITCODE -ne 0) { throw "vpk upload falhou ($LASTEXITCODE)" }

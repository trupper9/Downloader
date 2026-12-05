<#
Verificação de memória do Core (o CI roda este script em todo push e antes de cada versão).

  pwsh scripts/memory-check.ps1 [-Toolset v145]

  1. Unitários em Debug: cada teste roda duas vezes e a segunda não pode deixar memória do heap
     nem handles para trás (heap de depuração do CRT).
  2. Unitários com AddressSanitizer: uso depois de liberar, escrita fora do limite, liberar duas vezes.
  3. Motor de ponta a ponta (dl.exe com AddressSanitizer contra o servidor local): HTTP, threads,
     retomada, conexões caindo e redirecionamentos rodando com cada acesso à memória vigiado.

Os builds ficam em bin\x64\Debug e bin\x64\Asan; não mexem no build Release.
#>
param(
    [string]$Toolset = 'v145'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$asanBin = Join-Path $root 'bin\x64\Asan'
$env:PYTHONIOENCODING = 'utf-8'
$failed = @()

function Find-VisualStudio {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'

    return & $vswhere -latest -requires Microsoft.Component.MSBuild -property installationPath
}

$visualStudio = Find-VisualStudio
$msbuild = Join-Path $visualStudio 'MSBuild\Current\Bin\MSBuild.exe'

# A DLL do AddressSanitizer vem com o compilador: os executáveis precisam dela no PATH.
$compiler = Get-ChildItem (Join-Path $visualStudio 'VC\Tools\MSVC') | Sort-Object Name | Select-Object -Last 1
$env:PATH = "$(Join-Path $compiler.FullName 'bin\Hostx64\x64');$env:PATH"

function Invoke-Build([string]$Project, [string[]]$Extra) {
    $arguments = @((Join-Path $root $Project), '-restore', '-m', '-v:m', '-nologo', '-p:Platform=x64',
        '-p:Configuration=Debug', "-p:PlatformToolset=$Toolset") + $Extra
    & $msbuild @arguments

    if ($LASTEXITCODE -ne 0) {
        throw "falhou ao compilar $Project"
    }
}

# Cada projeto compila em uma pasta intermediária própria: Tests e Cli têm, os dois, um main.obj.
function Invoke-AsanBuild([string]$Project, [string]$Name) {
    Invoke-Build $Project @('-p:EnableASAN=true', "-p:OutDir=$asanBin\", "-p:IntDir=$(Join-Path $root "obj\asan\$Name")\")
}

function Invoke-Suite([string]$Name, [scriptblock]$Command) {
    Write-Host "`n=== $Name ===" -ForegroundColor Cyan
    & $Command

    if ($LASTEXITCODE -ne 0) {
        $script:failed += $Name
    }
}

Invoke-Build 'src\Tests\Tests.vcxproj' @()
Invoke-AsanBuild 'src\Tests\Tests.vcxproj' 'tests'
Invoke-AsanBuild 'src\Cli\Cli.vcxproj' 'cli'

Invoke-Suite 'Unitários sem vazamentos (Debug)' { & (Join-Path $root 'bin\x64\Debug\tests\UnitTests.exe') }
Invoke-Suite 'Unitários com AddressSanitizer' { & (Join-Path $asanBin 'UnitTests.exe') }
Invoke-Suite 'Motor com AddressSanitizer' { python -I (Join-Path $root 'tests\engine_tests.py') (Join-Path $asanBin 'dl.exe') }

if ($failed.Count -gt 0) {
    Write-Host "`nFalharam: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}

Write-Host "`nMemória ok." -ForegroundColor Green
